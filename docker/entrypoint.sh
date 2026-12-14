#!/bin/sh
set -eu

mode="${1:-test}"

case "$mode" in
    test)
        cd /src/build
        export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-offscreen}"
        exec ctest --output-on-failure
        ;;
    app|gui)
        if ! mountpoint -q /data; then
            echo "Ошибка: /data не смонтирован." >&2
            echo "Смонтируйте каталог с данными: -v \"\$PWD/runtime-data:/data\"" >&2
            exit 1
        fi
        if [ ! -w /data ]; then
            echo "Ошибка: каталог /data недоступен для записи." >&2
            exit 1
        fi
        if [ -z "${DISPLAY:-}" ] && [ "${QT_QPA_PLATFORM:-xcb}" = "xcb" ]; then
            echo "Ошибка: DISPLAY не задан. Для GUI нужен X11/XWayland." >&2
            echo "Для проверки без экрана используйте QT_QPA_PLATFORM=offscreen." >&2
            exit 1
        fi
        cd /data
        export QT_QPA_PLATFORM="${QT_QPA_PLATFORM:-xcb}"
        exec /usr/local/bin/game
        ;;
    shell|bash)
        exec /bin/bash
        ;;
    *)
        exec "$@"
        ;;
esac
