#!/usr/bin/env bash
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
project_dir="$(cd "$script_dir/.." && pwd)"
image="${IMAGE:-game-ib:latest}"
data_dir="${DATA_DIR:-$project_dir/runtime-data}"

if [ -z "${DISPLAY:-}" ]; then
    echo "Ошибка: DISPLAY не задан. Нужен X11 или XWayland." >&2
    exit 1
fi

mkdir -p "$data_dir"

xhost_added=0
if command -v xhost >/dev/null 2>&1; then
    if xhost +si:localuser:"$(id -un)" >/dev/null 2>&1; then
        xhost_added=1
    fi
fi

cleanup() {
    if [ "$xhost_added" -eq 1 ]; then
        xhost -si:localuser:"$(id -un)" >/dev/null 2>&1 || true
    fi
}
trap cleanup EXIT

args=(
    --rm
    -it
    --user "$(id -u):$(id -g)"
    -e HOME=/tmp
    -e DISPLAY
    -e QT_QPA_PLATFORM=xcb
    -v /tmp/.X11-unix:/tmp/.X11-unix:ro
    -v "$data_dir:/data"
)

xauthority="${XAUTHORITY:-$HOME/.Xauthority}"
if [ -f "$xauthority" ]; then
    args+=(-e XAUTHORITY=/tmp/.Xauthority -v "$xauthority:/tmp/.Xauthority:ro")
fi

sudo docker run "${args[@]}" "$image" app
