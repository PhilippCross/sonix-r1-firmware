#!/bin/bash
# Run after make host UI_TEST=1. Requires root for private mount namespaces.
# Usage: bash tests/run_graphite_ui.sh /absolute/output-directory
set -euo pipefail
player_root=$(cd "$(dirname "$0")/.." && pwd)
repo_root=$(dirname "$player_root")
output=$(realpath -m "${1:?Supply a disposable output directory}")
test_root=$(mktemp -d /tmp/sonix-graphite-test.XXXXXX)
if [ -n "${SONIX_UI_TEST_SAVE_LIST:-}${SONIX_UI_TEST_SAVE_LAYOUT:-}" ]; then # the same stand-in, with covers and MP3s to give
    export SONIX_UI_TEST_YANDEX_COVERS=1
fi
mkdir -p "$output" /tmp/.local /tmp/sonix /mnt/sd_0
python3 "${SONIX_UI_TEST_FIXTURES:-$player_root/tests/graphite_fixtures.py}" "$test_root"
if [ -n "${SONIX_UI_TEST_SERVICES:-}${SONIX_UI_TEST_SEARCH_TITLES:-}" ]; then # every service signed in, and answering at once
    export SONIX_UI_TEST_SEARCH_SOURCES=1
fi
mock_port=${SONIX_UI_TEST_PORT:-18766}
[[ "$mock_port" =~ ^[0-9]+$ ]] && (( mock_port >= 1024 && mock_port <= 65535 ))
export ZVUK_MOCK_MODE="$test_root/mock-mode"
export SONIX_UI_TEST_MOCK_MODE="$ZVUK_MOCK_MODE"
printf 'ok\n' > "$ZVUK_MOCK_MODE"
python3 "$player_root/tools/zvuk_mock.py" "$test_root" "$mock_port" > "$output/zvuk-mock.log" 2>&1 &
mock_pid=$!
yandex_pid=
search_sources_pid=
releases_pid=
radio_pid=
plugins_pid=
covers_pid=
trap 'kill "$mock_pid" 2>/dev/null || true; if [ -n "$yandex_pid" ]; then kill "$yandex_pid" 2>/dev/null || true; fi; if [ -n "$search_sources_pid" ]; then kill "$search_sources_pid" 2>/dev/null || true; fi; if [ -n "$releases_pid" ]; then kill "$releases_pid" 2>/dev/null || true; fi; if [ -n "$radio_pid" ]; then kill "$radio_pid" 2>/dev/null || true; fi; if [ -n "$plugins_pid" ]; then kill "$plugins_pid" 2>/dev/null || true; fi; if [ -n "$covers_pid" ]; then kill "$covers_pid" 2>/dev/null || true; fi' EXIT
sleep 1
kill -0 "$mock_pid" # A conflicting port must fail, never reuse someone else's service.
if [ "${SONIX_UI_TEST_SEARCH_NETWORK:-}" = 1 ] || [ "${SONIX_UI_TEST_SEARCH_SOURCES:-}" = 1 ] || [ -n "${SONIX_UI_TEST_YANDEX_COVERS:-}" ]; then
    yandex_port=$((mock_port + 1))
    (( yandex_port <= 65535 ))
    export YANDEX_MOCK_SEARCH_DELAY_FILE="$test_root/yandex-delay"
    export SONIX_UI_TEST_YANDEX_DELAY="$YANDEX_MOCK_SEARCH_DELAY_FILE"
    printf '5\n' > "$YANDEX_MOCK_SEARCH_DELAY_FILE"
    if [ -n "${SONIX_UI_TEST_YANDEX_COVERS:-}" ]; then # how the covers go out: the scenario writes it
        export YANDEX_MOCK_COVERS="$test_root/yandex-covers"
        export SONIX_UI_TEST_COVERS_CONTROL="$YANDEX_MOCK_COVERS"
        printf '0\n' > "$YANDEX_MOCK_COVERS"
        export YANDEX_MOCK_SIGN_KEY=fixture-sign-key # the one in mock-keys.ini below
    fi
    python3 "$player_root/tools/yandex_mock.py" "$test_root" "$yandex_port" > "$output/yandex-mock.log" 2>&1 &
    yandex_pid=$!
    sleep 1
    kill -0 "$yandex_pid"
fi

if [ "${SONIX_UI_TEST_SEARCH_SOURCES:-}" = 1 ]; then
    sources_port=$((mock_port + 2)); (( sources_port <= 65535 ))
    python3 "$player_root/tools/search_sources_mock.py" "$sources_port" > "$output/search-sources-mock.log" 2>&1 &
    search_sources_pid=$!
    sleep 1
    kill -0 "$search_sources_pid"
fi

if [ -n "${SONIX_UI_TEST_UPDATE:-}" ]; then # a GitHub with releases to offer
    releases_port=$((mock_port + 3)); (( releases_port <= 65535 ))
    export SONIX_UI_TEST_UPDATE_CONTROL="$test_root/releases-mode" SONIX_OTA_API="http://127.0.0.1:$releases_port"
    printf 'ok\n' > "$SONIX_UI_TEST_UPDATE_CONTROL"
    python3 "$player_root/tools/releases_mock.py" "$releases_port" "$SONIX_UI_TEST_UPDATE_CONTROL" > "$output/releases-mock.log" 2>&1 &
    releases_pid=$!
    sleep 1
    kill -0 "$releases_pid"
fi

if [ -n "${SONIX_UI_TEST_RADIO:-}" ]; then # a directory of stations with a server that says nothing
    export SONIX_UI_TEST_RADIO_PORT=$((mock_port + 4)); (( SONIX_UI_TEST_RADIO_PORT < 65535 ))
    python3 "$player_root/tools/radio_mock.py" "$SONIX_UI_TEST_RADIO_PORT" > "$output/radio-mock.log" 2>&1 &
    radio_pid=$!
    sleep 1
    kill -0 "$radio_pid"
fi

if [ -n "${SONIX_UI_TEST_PLUGINS:-}" ]; then # the project's release of plugins, signed with a key of the test's own
    plugins_port=$((mock_port + 5)); (( plugins_port <= 65535 ))
    export SONIX_UI_TEST_PLUGINS_CONTROL="$test_root/plugins-mode" SONIX_PLUGIN_STORE="http://127.0.0.1:$plugins_port"
    mkdir "$test_root/plugins"
    printf 'ok\n' > "$SONIX_UI_TEST_PLUGINS_CONTROL"
    python3 "$player_root/tools/plugins_mock.py" "$plugins_port" "$SONIX_UI_TEST_PLUGINS_CONTROL" "$test_root/plugins" > "$output/plugins-mock.log" 2>&1 &
    plugins_pid=$!
    for _ in $(seq 50); do [ -s "$test_root/plugins/key" ] && break; sleep 0.2; done
    kill -0 "$plugins_pid"
    SONIX_PLUGIN_KEY=$(cat "$test_root/plugins/key"); export SONIX_PLUGIN_KEY
fi

if [ -n "${SONIX_UI_TEST_PLUGINS_OWN:-}" ]; then # the project's plugins as "make plugins" left them, signed with a key of the test's own
    mkdir "$test_root/plugins"
    python3 "$player_root/tools/plugin_pack.py" keygen "$test_root/plugins/test.pem" > /dev/null
    python3 "$player_root/tools/plugin_pack.py" pack "$test_root/plugins/test.pem" "$test_root/plugins/out" $(dirname "${SONIX_UI_TEST_PLUGINS_BUILT:-$player_root/build_plugins/host}"/*/plugin.json) > "$output/plugins-own.log"
    SONIX_PLUGIN_KEY=$(cd "$player_root/tools" && python3 -c "import plugin_pack, sys; print(plugin_pack.public_key(sys.argv[1]).hex())" "$test_root/plugins/test.pem"); export SONIX_PLUGIN_KEY
    export SONIX_UI_TEST_PLUGINS_OUT="$test_root/plugins/out"
    mkdir -p "$test_root/card/Games/GB" "$test_root/card/Games/GBC/More" "$test_root/card/Games/NES" "$test_root/card/Games/MD" "$test_root/card/Games/SNES" "$test_root/card/Video"
    python3 "$player_root/tests/gb_rom.py" "$test_root/card/Games/GB/sonix_ball (World).gb"
    python3 "$player_root/tests/gb_rom.py" "$test_root/card/Games/GBC/More/Sonix_Color.gbc" color
    python3 "$player_root/tests/console_roms.py" nes "$test_root/card/Games/NES/Sonix Ball (USA, Europe) (Rev 1).nes"
    python3 "$player_root/tests/console_roms.py" md "$test_root/Sonix Ball.md"
    python3 -m zipfile -c "$test_root/card/Games/MD/Sonix Ball (World).zip" "$test_root/Sonix Ball.md"
    python3 "$player_root/tests/console_roms.py" snes "$test_root/card/Games/SNES/Sonix Ball.sfc"
    printf 'not a cartridge' > "$test_root/card/Games/GB/broken.gb"
    head -c 40000 /dev/urandom > "$test_root/card/Games/GB/Noise.gb"
    python3 "$player_root/tests/listens.py" "$test_root/card" 800 # what somebody heard in two years; the scenario puts it in place
    mv "$test_root/card/.local/listens" "$test_root/card/.local/listens-made"
    if [ "$SONIX_UI_TEST_PLUGINS_OWN" = video ] || [ "$SONIX_UI_TEST_PLUGINS_OWN" = 1 ]; then # films, with the same libraries the plugin has here
        export SONIX_PLUGIN_NO_LIMIT=1 # a system's ffmpeg brings a hundred libraries, more than a plugin may take
        cc -O2 -o "$test_root/film_make" "$player_root/tests/film_make.c" $(pkg-config --cflags --libs libavformat libavcodec libavutil) -lm
        mkdir -p "$test_root/card/Video/Сериал" "$test_root/card/MP_ROOT/100MNV01" "$test_root/card/Movies"
        "$test_root/film_make" "$test_root/card/Video/Короткий_фильм.mp4" seconds=40
        python3 - "$test_root/card/Video/Короткий_фильм.srt" <<'SRT'
import sys
out = "".join(f"{i + 1}\r\n00:00:{2 * i:02d},000 --> 00:00:{2 * i + 1:02d},900\r\n<i>Строка {i + 1} субтитров,</i>\r\nи под ней ещё одна\r\n\r\n" for i in range(20))
open(sys.argv[1], "wb").write(out.encode("cp1251"))
SRT
        "$test_root/film_make" "$test_root/card/Video/Сериал/Серия 10.avi" seconds=10 codec=mpeg4 sound=libmp3lame b=0
        "$test_root/film_make" "$test_root/card/Video/Сериал/Серия 2.mkv" seconds=20 sounds=2 subs=1 rate=48000
        for one in 01 "02 Встреча" 03; do # a series in no folder of its own
            "$test_root/film_make" "$test_root/card/Video/Космос - $one.mp4" seconds=5
        done
        "$test_root/film_make" "$test_root/card/MP_ROOT/100MNV01/M4V00001.MP4" seconds=10 format=psp fps=30 title="Дорога на край света"
        "$test_root/film_make" "$test_root/card/Movies/Большой.mp4" seconds=1 w=1600 h=900 sounds=0
        head -c 100000 "$test_root/card/Video/Короткий_фильм.mp4" > "$test_root/card/Movies/Обрывок.mp4"
    fi
    if [ "$SONIX_UI_TEST_PLUGINS_OWN" = tags ] || [ "$SONIX_UI_TEST_PLUGINS_OWN" = 1 ]; then # music without covers, and the catalogues that know it
        python3 "$player_root/tests/untagged.py" "$test_root/card"
        covers_port=$((mock_port + 6)); (( covers_port <= 65535 ))
        python3 "$player_root/tools/covers_mock.py" "$covers_port" > "$output/covers-mock.log" 2>&1 &
        covers_pid=$!
        sleep 1
        kill -0 "$covers_pid"
        export SONIX_HTTP_INSTEAD="$covers_port api.deezer.com itunes.apple.com cdn.covers.test lrclib.net"
    fi
    [ "$SONIX_UI_TEST_PLUGINS_OWN" = gamepad ] && export SONIX_BT_FAKE=1 # a Bluetooth page with devices on it
    # SONIX_UI_TEST_PLUGINS_BUILT: another folder of them, like the player's own programs through qemu.
    # A sound card that takes its time: these programs go by it.
    cc -shared -fPIC -O2 -o "$test_root/paced_alsa.so" "$player_root/tests/paced_alsa.c" -ldl -lpthread
    export SONIX_UI_TEST_PACED="$test_root/paced_alsa.so"
fi

if [ -n "${SONIX_UI_TEST_PLUGINS_OUT:-}" ]; then # packages as they are to be published, with the firmware's own key
    plugins_port=$((mock_port + 5)); (( plugins_port <= 65535 ))
    export SONIX_PLUGIN_STORE="${SONIX_UI_TEST_PLUGINS_FROM:-http://127.0.0.1:$plugins_port}" # or from where they are published
    python3 -m http.server --bind 127.0.0.1 --directory "$SONIX_UI_TEST_PLUGINS_OUT" "$plugins_port" > "$output/plugins-out.log" 2>&1 &
    plugins_pid=$!
fi

if [ -n "${SONIX_UI_TEST_SPOTIFY:-}${SONIX_UI_TEST_SPOTIFY_SIGNIN:-}" ]; then # an engine that needs no account
    export SONIX_SPOTIFY_ENGINE="${SONIX_SPOTIFY_ENGINE:-$player_root/tools/spotify_mock.py}" SPOTIFY_MOCK_COVERS="http://127.0.0.1:$mock_port/cover"
    export SPOTIFY_MOCK_SIGNIN="$test_root/spotify-signin" SPOTIFY_MOCK_LOG="$output/spotify-mock.log"
    printf 'hold\n' > "$SPOTIFY_MOCK_SIGNIN"
fi

for height in 800 720; do
    printf 'ok\n' > "$ZVUK_MOCK_MODE"
    if [ -n "${SPOTIFY_MOCK_SIGNIN:-}" ]; then printf 'hold\n' > "$SPOTIFY_MOCK_SIGNIN"; fi
    if [ -n "${SONIX_UI_TEST_PLUGINS:-}" ]; then printf 'ok\n' > "$SONIX_UI_TEST_PLUGINS_CONTROL"; fi
    if [ -n "${SONIX_UI_TEST_YANDEX_COVERS:-}" ]; then printf '0\n' > "$YANDEX_MOCK_COVERS"; fi
    run_root="$test_root/$height"
    mkdir -p "$run_root/runtime/usr" "$run_root/local" "$run_root/tmp" "$output/$height"
    cp -a "$test_root/card" "$run_root/card"
    cp "${SONIX_UI_TEST_BINARY:-$player_root/sonix_player_host_ui_test}" "$run_root/runtime/sonix_ui_test"
    model=R1
    if [ "$height" = 720 ]; then model=R3PII; fi
    cp -a "$repo_root/sonix-packer/assets/$model/usr/resource" "$run_root/runtime/usr/"
    if [ -n "${SONIX_UI_TEST_UPDATE:-}${SONIX_UI_TEST_SETTINGS:-}${SONIX_UI_TEST_PLUGINS:-}${SONIX_UI_TEST_PLUGINS_OUT:-}" ]; then # a firmware that says where its releases are
        info="$run_root/runtime/usr/resource/sonix/components/system-info.json"
        sed -i '/"ota-repo"/d; s|^\( *\)"OS_version"|\1"ota-repo": "owner/firmware",\n&|' "$info"
        grep -q '"ota-repo": "owner/firmware"' "$info"
    elif [ -n "${SONIX_UI_TEST_UPSTREAM:-}" ]; then # and one that does not: from the card straight away
        sed -i '/"ota-repo"/d' "$run_root/runtime/usr/resource/sonix/components/system-info.json"
    fi
    if [ -n "${SONIX_UI_FONTS_DIR:-}" ]; then
        for face in ui-regular.ttf ui-semibold.ttf; do
            cp "$SONIX_UI_FONTS_DIR/$face" "$run_root/runtime/usr/resource/sonix/fonts/$face"
        done
    fi
    cat > "$run_root/config.ini" <<'EOF'
[ui]
language = Russian
[clock]
configured = true
[screen]
statusbar_always = 1
[power]
screen_off_seconds = 0
[zvuk]
base_url = http://127.0.0.1:18766
EOF
    sed -i "s/127.0.0.1:18766/127.0.0.1:$mock_port/" "$run_root/config.ini"
    if [ "${SONIX_UI_TEST_SEARCH_NETWORK:-}" = 1 ] || [ "${SONIX_UI_TEST_SEARCH_SOURCES:-}" = 1 ] || [ -n "${SONIX_UI_TEST_YANDEX_COVERS:-}" ]; then
        printf '5\n' > "$YANDEX_MOCK_SEARCH_DELAY_FILE"
        cat >> "$run_root/config.ini" <<EOF
[yandex]
base_url = http://127.0.0.1:$yandex_port
auth_url = http://127.0.0.1:$yandex_port
[streaming]
keys_file = $run_root/mock-keys.ini
EOF
        cat > "$run_root/mock-keys.ini" <<'EOF'
[yandex]
client_id = fixture-client
client_secret = fixture-secret
sign_key = fixture-sign-key
client_header = X-Yandex-Music-Client: YandexMusicFixture/1
EOF
        cat > "$run_root/yandex_session.ini" <<'EOF'
access_token=mock-access-token
refresh_token=mock-refresh-token
expires_at=4102444800
uid=12345
user=Test User
EOF
    fi
    if [ "${SONIX_UI_TEST_SEARCH_SOURCES:-}" = 1 ]; then
        printf '0\n' > "$YANDEX_MOCK_SEARCH_DELAY_FILE"
        cat >> "$run_root/config.ini" <<EOF
[tidal]
base_url = http://127.0.0.1:$sources_port/tidal
[qobuz]
base_url = http://127.0.0.1:$sources_port/qobuz
token = fixture-token
[subsonic]
server = http://127.0.0.1:$sources_port/subsonic
user = fixture-user
salt = fixture-salt
token = fixture-token
[podcast]
api_base = http://127.0.0.1:$sources_port/podcast
EOF
        cat >> "$run_root/mock-keys.ini" <<'EOF'
[tidal]
client_id = fixture-client
client_secret = fixture-secret
[qobuz]
app_id = fixture-app
app_secret = fixture-secret
[podcast]
api_key = fixture-key
api_secret = fixture-secret
EOF
        cat > "$run_root/tidal_session.ini" <<'EOF'
access_token=fixture-access
refresh_token=fixture-refresh
expires_at=2000000000
country=US
user_id=fixture-user
user=Fixture User
EOF
    fi
    if [ -n "${SONIX_UI_TEST_LANGUAGE:-}" ]; then # a file of usr/resource/sonix/language, without .ini
        sed -i "s/^language = Russian$/language = $SONIX_UI_TEST_LANGUAGE/" "$run_root/config.ini"
    fi
    if [ -n "${SONIX_UI_TEST_TEXT_SIZE:-}" ]; then # 1 large, 2 very large, for any of the scenarios
        sed -i "/^\[ui\]$/a text_size = $SONIX_UI_TEST_TEXT_SIZE" "$run_root/config.ini"
    fi
    if [ -n "${SONIX_UI_TEST_PLAYER_LOOK:-}" ]; then # 1: the extended page, for any of the scenarios
        printf '\n[player]\nnp_look = %s\n' "$SONIX_UI_TEST_PLAYER_LOOK" >> "$run_root/config.ini"
    fi
    if [ "${SONIX_UI_TEST_LIST_ART:-}" = 1 ]; then
        printf '\n[streaming]\nlist_art = 1\n' >> "$run_root/config.ini"
    fi
    unset SONIX_UI_TEST_LEGACY
    if [ -n "${SONIX_UI_TEST_GRAY:-}" ]; then
        sed -i '/^language = Russian$/a accent = 6' "$run_root/config.ini"
    elif [ "$height" = 720 ]; then
        sed -i '/^language = Russian$/a accent = 0\ndynamic_tint = 1' "$run_root/config.ini"
        export SONIX_UI_TEST_LEGACY=1
    fi
    printf 'pcm.!default { type null }\n' > "$run_root/alsa.conf"
    export SONIX_TEST_ROOT="$run_root" SONIX_TEST_OUTPUT="$output/$height" SONIX_TEST_HEIGHT="$height"
    unshare -m --propagation private /bin/bash <<'SH'
set -eu
mount --bind "$SONIX_TEST_ROOT/local" /tmp/.local
mount --bind "$SONIX_TEST_ROOT/card" /mnt/sd_0
mount --bind "$SONIX_TEST_ROOT/tmp" /tmp/sonix
cd "$SONIX_TEST_ROOT/runtime"
export SDL_VIDEODRIVER=dummy SDL_RENDER_DRIVER=software SDL_AUDIODRIVER=dummy
export ALSA_CONFIG_PATH="$SONIX_TEST_ROOT/alsa.conf"
export SONIX_PANEL="480x$SONIX_TEST_HEIGHT" SONIX_NO_MOUNT=1 SONIX_NO_SYSSERVER=1
export SONIX_SD_ROOT="$SONIX_TEST_ROOT/card" SONIX_CONFIG="$SONIX_TEST_ROOT/config.ini"
export SONIX_UI_TEST_DIR="$SONIX_TEST_OUTPUT" SONIX_UI_TEST_ZVUK=1
export SONIX_UI_TEST_TRACK="$SONIX_TEST_ROOT/card/Graphite/Time.flac"
export SONIX_UI_TEST_STREAM_TRACK="$(dirname "$SONIX_TEST_ROOT")/Dogs.flac"
export SONIX_UI_TEST_BOOK=$(find "$SONIX_TEST_ROOT/card/Audiobooks" -name "Home resume.flac" -print -quit)
export SONIX_UI_TEST_NEXT="$SONIX_TEST_ROOT/card/Graphite/Echoes.flac"
if [ -n "${SONIX_UI_TEST_SETTINGS:-}${SONIX_UI_TEST_TEXT:-}${SONIX_UI_TEST_LANGUAGE_CHANGE:-}${SONIX_UI_TEST_SERVICES:-}${SONIX_UI_TEST_RADIO:-}" ]; then # radios that answer, for their pages to show something
    export SONIX_BT_FAKE=1 SONIX_WIFI_FAKE=1
fi
if [ -n "${SONIX_UI_TEST_PACED:-}" ]; then
    SONIX_PACED_OUT="$SONIX_TEST_ROOT/sound" LD_PRELOAD="$SONIX_UI_TEST_PACED" timeout -k 5s "$([[ ${SONIX_UI_TEST_PLUGINS_OWN:-} == 1 ]] && echo 900s || echo 240s)" ./sonix_ui_test > "$SONIX_TEST_OUTPUT/run.log" 2>&1
else
    timeout -k 5s 240s ./sonix_ui_test > "$SONIX_TEST_OUTPUT/run.log" 2>&1
fi
if [ -n "${SONIX_UI_TEST_SHUFFLE:-}" ]; then # and what the next two starts bring back
    for start in restarted walk; do
        SONIX_UI_TEST_SHUFFLE=$start timeout -k 5s 60s ./sonix_ui_test > "$SONIX_TEST_OUTPUT/$start.log" 2>&1
        grep UI_TEST_PASS "$SONIX_TEST_OUTPUT/$start.log"
    done
fi
SH
    grep -E 'UI_(TEST|UPSTREAM)_PASS' "$output/$height/run.log"
done
printf 'Native UI evidence: %s\nDisposable fixtures retained: %s\n' "$output" "$test_root"
