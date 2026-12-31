#!/usr/bin/env python3
"""Spotify's engine for the tests: the same socket, the same words, nobody's account.

The player starts it in place of the real one (SONIX_SPOTIFY_ENGINE). Needs libsndfile,
which makes the Ogg Vorbis a track is played from.

  SPOTIFY_MOCK_COVERS   the beginning of a cover's address
  SPOTIFY_MOCK_SIGNIN   a file that says how signing in goes, read all the time:
                        hold    the phone has not chosen yet
                        check   it has; the account is being connected to
                        ok      signed in
                        premium, failed, network, timeout   what went wrong
                        die     the engine ends without a word
"""
import argparse, ctypes, ctypes.util, json, os, random, select, socket, struct, sys, tempfile, threading, time

ERRORS = {"premium": "premium_required", "failed": "signin_failed", "network": "signin_network", "timeout": "signin_timeout"}
SECONDS = 40


def audio():
    path = os.path.join(tempfile.gettempdir(), "sonix-spotify-mock.ogg")
    if not os.path.exists(path):
        class Info(ctypes.Structure):
            _fields_ = [("frames", ctypes.c_int64), ("samplerate", ctypes.c_int), ("channels", ctypes.c_int),
                        ("format", ctypes.c_int), ("sections", ctypes.c_int), ("seekable", ctypes.c_int)]
        lib = ctypes.CDLL(ctypes.util.find_library("sndfile"))
        lib.sf_open.restype = ctypes.c_void_p
        lib.sf_writef_short.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_int64]
        lib.sf_close.argtypes = [ctypes.c_void_p]
        info = Info(0, 44100, 2, 0x200000 | 0x60, 0, 0)
        temporary = path + ".%d" % os.getpid()
        file = lib.sf_open(temporary.encode(), 0x20, ctypes.byref(info))
        assert file, "libsndfile does not write Ogg Vorbis"
        noise = struct.pack("<88200h", *(random.randint(-3000, 3000) for _ in range(88200)))
        for _ in range(SECONDS):
            assert lib.sf_writef_short(file, noise, 44100) == 44100
        lib.sf_close(file)
        os.rename(temporary, path)
    with open(path, "rb") as f:
        return f.read()


def identity(kind, n):
    return ("%s%02d" % (kind, n)).ljust(22, "0")


def track(n):
    base = os.environ.get("SPOTIFY_MOCK_COVERS", "")
    return {"kind": "track", "id": identity("track", n), "title": "Трек %02d" % n, "artist": "Исполнитель", "album": "Альбом",
            "album_id": identity("album", 1), "cover": base + "/%d" % n if base else "", "duration_ms": SECONDS * 1000}


class Engine:
    def __init__(self, args):
        self.args = args
        self.signing = threading.Lock()
        self.listener = socket.socket(socket.AF_UNIX)
        if os.path.exists(args.socket):
            os.unlink(args.socket)
        self.listener.bind(args.socket)
        os.chmod(args.socket, 0o600)
        self.listener.listen(8)

    def signed_in(self):
        return os.path.exists(self.args.credentials_dir + "/credentials.json")

    def say(self, client, **words):
        client.sendall((json.dumps({"ok": True, "protocol": 1, **words}, ensure_ascii=False) + "\n").encode())

    def refuse(self, client, error):
        client.sendall((json.dumps({"ok": False, "protocol": 1, "error": error}) + "\n").encode())

    def sign_in(self, client, name):
        if not self.signing.acquire(blocking=False):
            return self.refuse(client, "busy")
        try:
            said = None
            print("spotify-mock: offered as %r" % name, flush=True)
            while True:
                with open(os.environ["SPOTIFY_MOCK_SIGNIN"]) as f:
                    mode = f.read().strip()
                step = "waiting" if mode == "hold" else "checking"
                if step != said:
                    self.say(client, step=step)
                    said = step
                if select.select([client], [], [], 0.05)[0] and not client.recv(16):
                    print("spotify-mock: hung up", flush=True)
                    return
                if mode in ERRORS:
                    return self.refuse(client, ERRORS[mode])
                if mode == "die":
                    os._exit(1)
                if mode == "ok":
                    path = self.args.credentials_dir + "/credentials.json"
                    with os.fdopen(os.open(path + ".new", os.O_WRONLY | os.O_CREAT, 0o600), "w") as f:
                        f.write('{"username":"fixture","auth_type":1,"auth_data":"AA=="}')
                    os.rename(path + ".new", path)
                    return self.say(client, step="done")
        finally:
            self.signing.release()

    def serve(self, client):
        with client:
            try:
                line = client.makefile("rb").readline()
                if not line:
                    return
                request = json.loads(line)
                op, offset = request["op"], request.get("offset", 0)
                if op == "quit":
                    self.say(client)
                    os._exit(0)
                if op in ("probe", "keepalive"):
                    return self.say(client, version="mock")
                if op == "signin":
                    return self.sign_in(client, request["query"])
                if not self.signed_in():
                    return self.refuse(client, "auth_required")
                time.sleep(float(os.environ.get("SONIX_SPOTIFY_CATALOG_DELAY", "0.2")))
                if op == "authenticate":
                    return self.say(client)
                if op == "track":
                    return self.say(client, item=track(int(request["id"][5:7])))
                if op == "playlists":
                    items = [{"kind": "playlist", "id": identity("list", n), "title": "Плейлист %02d" % n} for n in range(1, 6)]
                    return self.say(client, items=items, next_offset=5, more=False)
                if op in ("liked", "playlist", "album", "search"):
                    return self.say(client, items=[track(n) for n in range(1, 21)], next_offset=20, more=False)
                if op == "stream":
                    data = audio()
                    self.say(client, total=len(data), offset=offset, bitrate=160, track_gain_db=-3.5, track_peak=0.9)
                    return client.sendall(data[offset:])
                self.refuse(client, "invalid_request")
            except OSError:
                pass  # the player hung up

    def run(self):
        if self.args.parent_fd is not None:  # ends with the player
            def watch():
                while select.select([self.args.parent_fd], [], [])[0] and os.read(self.args.parent_fd, 1):
                    pass
                os._exit(0)
            threading.Thread(target=watch, daemon=True).start()
        while True:
            client, _ = self.listener.accept()
            threading.Thread(target=self.serve, args=(client,), daemon=True).start()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--socket", required=True)
    parser.add_argument("--credentials-dir", required=True)
    parser.add_argument("--parent-fd", type=int)
    args = parser.parse_args()
    if os.environ.get("SPOTIFY_MOCK_LOG"):
        sys.stdout = sys.stderr = open(os.environ["SPOTIFY_MOCK_LOG"], "a", buffering=1)
    Engine(args).run()


main()
