#!/usr/bin/env python3
"""The built engine, asked from outside: python3 check.py ENGINE [RUNNER...]

    python3 check.py target/debug/sonix-spotify
    python3 check.py .../release/sonix-spotify qemu-mipsel

Starts, answers, offers to sign in, is found on the local network, is gone from it
afterwards, exits. No account and no request to Spotify."""
import json, os, socket, struct, subprocess, sys, tempfile, time, urllib.request

GROUP = "224.0.0.251"


def address():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.connect((GROUP, 5353))
    return s.getsockname()[0]


def listener(ip):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
    s.bind(("", 5353))
    s.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, socket.inet_aton(GROUP) + socket.inet_aton(ip))
    s.settimeout(3)
    return s


def heard(s):
    """The next answer about the service on the network: True for a goodbye, None for silence."""
    end = time.time() + 3
    while time.time() < end:
        try:
            data = s.recv(9000)
        except socket.timeout:
            break
        name = b"\x05local\x00"
        if data[2] & 0x80 and b"\x10_spotify-connect" in data and b"Sonix R1" in data:
            at = data.index(name, 12) + len(name) + 4  # past type and class of the first answer
            return struct.unpack(">I", data[at:at + 4])[0] == 0
    return None


def main():
    engine = sys.argv[2:] + [os.path.abspath(sys.argv[1])]
    print(subprocess.check_output(engine + ["--version"], text=True).strip())
    assert json.loads(subprocess.check_output(engine + ["--self-test"]))["os_random_ready"]
    with tempfile.TemporaryDirectory() as folder:  # 0700
        path, account = folder + "/s", folder + "/account"
        os.mkdir(account, 0o700)
        started = time.time()
        process = subprocess.Popen(engine + ["--socket", path, "--credentials-dir", account])

        def ask(**request):
            s = socket.socket(socket.AF_UNIX)
            s.settimeout(10)
            s.connect(path)
            s.sendall(json.dumps(request).encode() + b"\n")
            lines = s.makefile("rb")
            return s, lines, json.loads(lines.readline())

        while not os.path.exists(path) and time.time() < started + 10:
            time.sleep(0.01)
        print("ready in %d ms" % ((time.time() - started) * 1000))
        assert ask(op="probe")[2]["ok"]
        assert ask(op="liked")[2]["error"] == "auth_required"
        ip = address()
        network = listener(ip)
        s, lines, step = ask(op="signin", query="Sonix R1")
        assert step["step"] == "waiting", step
        assert heard(network) is False, "not announced"
        question = struct.pack(">6H", 0, 0, 1, 0, 0, 0) + b"\x10_spotify-connect\x04_tcp\x05local\x00" + struct.pack(">2H", 12, 1)
        out = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        out.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(ip))
        out.sendto(question, (GROUP, 5353))
        assert heard(network) is False, "does not answer"
        url = "http://%s:%d/?action=getInfo" % (ip, step["port"])
        info = json.load(urllib.request.urlopen(url, timeout=5))
        assert (info["remoteName"], len(info["deviceID"])) == ("Sonix R1", 40)
        lines.close()
        s.close()
        assert heard(network) is True, "no goodbye"
        try:
            urllib.request.urlopen(url, timeout=2)
            raise SystemExit("still there")
        except OSError:
            pass
        assert ask(op="quit")[2]["ok"]
        assert process.wait(5) == 0
    print("ok")


main()
