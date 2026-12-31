# Как собрать Sonix Player rekkod-mod для HiBy R1

Разработка идёт в отдельном рабочем дереве, сюда выкладывается код каждой версии. Номер коммита из того
дерева записан в `SOURCE_COMMIT`, он же указан в самой прошивке (`sonix_git` в `system-info.json`).
Лицензия — GPLv3, полный текст в `LICENSE`.

## Чего здесь нет

- **Ключей стриминговых сервисов.** В `sonix-player/streaming-keys.ini.example` все значения
  пустые. Без ключей прошивка собирается и работает, но Tidal, Qobuz, каталог подкастов,
  Last.fm и Яндекс Музыка будут выключены. Как вписать свои ключи — в
  [KAK-SOBRAT-S-KLYUCHAMI.md](KAK-SOBRAT-S-KLYUCHAMI.md).
- **LVGL.** Его скачивает `make lvgl` — нужную версию, с проверкой и правками плеера.
- **Стоковой прошивки HiBy.** `r1_original.upt` нужно скачать у HiBy и положить в
  `sonix-packer/`. База этой версии — HiBy OS 1.6, SHA-256 файла
  `9aada81995d8d2b2ed80d6cf292c62bc5f0f705e51e4f69c7e766ee67536ba60`. Ядро и модули в
  дереве подобраны под неё.
- **Блока `r1-recovery-ro.bin`.** Это часть закрытого recovery от HiBy, поэтому в исходники он
  не входит. Возьмите его из готовой прошивки — команды ниже.

Исходники FreeType, libogg, Opus, opusfile и WavPack уже лежат в `sonix-player/`: WavPack 5.9.0 по
прежнему адресу больше не скачивается. Сборка возьмёт эти файлы и сверит их SHA-256.

## Сборка для ПК

```bash
cd sonix-player
make lvgl
make host -j$(nproc)
make test
SONIX_SD_ROOT=/путь/к/музыке ./sonix_player_host
```

Пакеты для Ubuntu, Fedora и Arch перечислены в [DEVELOPMENT.md](DEVELOPMENT.md).

До первой сборки прошивки `make test` сообщит об одной ошибке, `lto_abi_test`: этому тесту нужен
компилятор MIPS. Строки `KNOWN-FAIL` — старые тесты, которые не успели за кодом, на итог они не
влияют. Сценарии интерфейса запускает `make test-ui`.

## Сборка прошивки

```bash
# 1. программа; при первом запуске собирается и компилятор MIPS, это долго
cd sonix-player
make lvgl
make target -j$(nproc)
cp sonix_player sonix_launch sonix_recovery_r1 ../sonix-packer/

# 2. блок recovery из готовой прошивки (r1.upt из раздела Releases)
mkdir /tmp/r1 && 7z x -o/tmp/r1 /путь/к/готовой/r1.upt
cat $(ls /tmp/r1/ota_v0/rootfs.squashfs.* | sort) > /tmp/r1/rootfs.sqfs
unsquashfs -d /tmp/r1/root /tmp/r1/rootfs.sqfs usr/resource/sonix/components/r1-recovery-ro.bin
cp /tmp/r1/root/usr/resource/sonix/components/r1-recovery-ro.bin ../sonix-packer/

# 3. образ; r1_original.upt уже лежит в sonix-packer/
cd ../sonix-packer
./sonix_firmware_packer.sh
```

На выходе — `r1.upt`. Если вы выпускаете свою прошивку, впишите свой репозиторий в `ota-repo`
(`system-info.json` в `sonix-player/` и в `sonix-packer/assets/R1/`) или уберите эту строку: по этому
адресу плеер ищет обновления. Подробности о составе образа и проверках — в
[DEVELOPMENT.md](DEVELOPMENT.md) и [RELEASING.md](RELEASING.md).

## Сборка плагинов

```bash
cd sonix-player
# часть ffmpeg для видеоплеера, один раз; без неё соберутся остальные плагины
sh plugins/video/ffmpeg.sh /путь/к/ffmpeg-7.1.5.tar.xz
make plugins-device
# пакеты и список к ним, подписанные своим ключом
python3 tools/plugin_pack.py pack /путь/к/ключу.pem /путь/к/пакетам $(dirname build_plugins/device/*/plugin.json)
```

Плеер ставит только плагины, подписанные ключом, половина которого лежит в
`src/system/plugins/plugin_key.h`. Для своих плагинов заведите свой ключ и соберите с ним
прошивку: [docs/guides/PLUGINS.md](docs/guides/PLUGINS.md).

## Движок Spotify

В прошивку он не входит и собирается отдельно, вместе с пакетом для магазина плагинов: [docs/guides/SPOTIFY.md](docs/guides/SPOTIFY.md).
