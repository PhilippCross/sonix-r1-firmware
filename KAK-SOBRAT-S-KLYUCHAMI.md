# Как собрать прошивку с ключами стримингов

В архиве ключей нет намеренно. Всё, что нужно, — положить два файла рядом с
`Makefile` и собрать заново.

## Что есть что

    streaming-keys.ini   ключи в открытом виде. В git и в образ не попадает
    streaming-keys.key   32 байта в шестнадцатеричном виде, запечатывает .ini
        |
        v
    build_gen/streamkeys_key.h   пишет сам Makefile, компилируется в плеер
    streaming-keys.bin           лежит в ассетах каждого образа:
                                 sonix-packer/assets/R1/usr/resource/sonix/components/

Образца нет в дереве зря — он на месте: `streaming-keys.ini.example`. В нём
разделы `[qobuz]`, `[tidal]`, `[podcast]`, `[lastfm]`, `[yandex]`. Для Яндекса
нужны четыре значения: `client_id`, `client_secret`, `sign_key` и
`client_header` (строка заголовка целиком, вида
`X-Yandex-Music-Client: Имя: версия`).

## Порядок действий

1. Собрать `streaming-keys.ini` по образцу.
2. Запечатать:

       python3 tools/seal_streamkeys.py seal streaming-keys.ini

   Файл `streaming-keys.key` создаётся при первом запуске и дальше
   используется тот же — менять его значит сделать прежние образы нечитаемыми.
   Без `-o` результат расходится по всем деревым ассетов `sonix-packer`, то
   есть и по R1, и по R3 Pro II. Ключ кладётся в каталог `sonix-packer/`, а
   `.bin` — в `assets/R1/usr/resource/sonix/components/`.
3. Пересобрать плеер: `make target -j4`. В начале сборки должно сказать
   `streamkeys: key from streaming-keys.key`; если вместо этого
   `no streaming-keys.key, this build reads only a plain streaming-keys.ini` —
   ключ не подхвачен, и в образе сервисы будут выключены.
4. Проверить, что запечатано:

       python3 tools/seal_streamkeys.py open sonix-packer/assets/R1/usr/resource/sonix/components/streaming-keys.bin

5. Скопировать свежие `sonix_player` и `sonix_launch` в `sonix-packer/` и
   собрать образ: `./sonix_firmware_packer.sh` — на выходе `r1.upt`.

После смены ключа плеер обязательно пересобирать: ключ зашит в бинарник, а не
читается из образа.

## Если ключей нет

Сборка работает и так — это обычный путь для открытой ветки. Плеер тогда
ищет только открытый `streaming-keys.ini` рядом с остальными ресурсами
(`/usr/resource/sonix/components/`), а без него каждый сервис с отсутствующим
разделом сам себя отключает и в меню говорит об этом вместо падения на середине
входа. Пункт меню «Информация» показывает, откуда ключи были прочитаны.

Путь к файлу можно перенести на карту — `[streaming] keys_file` в
`device_config.ini`. Это же самый простой способ подменить ключи, когда
сервис поменяет их, не пересобирая прошивку.

## Что это даёт и чего не даёт

Открытый `.ini` в распакованном образе читается любым. Запечатанный — нет, но
ключ расшифровки сидит в бинарнике, так что тот, кто разберёт бинарник, получит
и ключи. Ровно так их и достали из `hiby_player`, где tidal-ключ собирается по
байтикам в памяти.
