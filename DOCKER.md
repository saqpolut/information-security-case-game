# Запуск в Docker

Образ собирает приложение и все CTest-тесты на Ubuntu 24.04 с Qt 6. Тесты
запускаются при сборке образа и могут быть повторно запущены в готовом
контейнере.

## Сборка

```bash
cd /path/to/game
docker build -t game-ib:latest .
```

## Тесты

```bash
docker run --rm game-ib:latest test
```

В контейнере выполняется `ctest --output-on-failure` для всех
зарегистрированных тестов. Для тестов используется
`QT_QPA_PLATFORM=offscreen`, поэтому графический сервер не нужен.

## GUI

Нужны Linux, X11 или XWayland и доступ к X-сокету. Проще всего использовать
скрипт:

```bash
cd /path/to/game
./docker/run-gui.sh
```

Скрипт создаёт каталог `runtime-data`, подключает его к `/data`, передаёт
`DISPLAY`, X11-сокет и `XAUTHORITY`, а также временно разрешает локальному
пользователю доступ к X-серверу через `xhost`.

Эквивалентная команда вручную:

```bash
mkdir -p runtime-data
xhost +si:localuser:"$(id -un)"
docker run --rm -it \
  --user "$(id -u):$(id -g)" \
  -e HOME=/tmp \
  -e DISPLAY \
  -e QT_QPA_PLATFORM=xcb \
  -e XAUTHORITY=/tmp/.Xauthority \
  -v /tmp/.X11-unix:/tmp/.X11-unix:ro \
  -v "$HOME/.Xauthority:/tmp/.Xauthority:ro" \
  -v "$PWD/runtime-data:/data" \
  game-ib:latest app
xhost -si:localuser:"$(id -un)"
```

Если `~/.Xauthority` отсутствует, строку с `XAUTHORITY` и монтированием
`$HOME/.Xauthority` нужно убрать. На Wayland используется XWayland через
`DISPLAY`; отдельная нативная Wayland-сессия в этом варианте не настраивается.

## Рабочие файлы

Приложение читает и записывает файлы относительно текущего рабочего каталога
(см. `Credentials::defaultPath()` / `CaseStore::defaultPath()` в исходниках). В
контейнере рабочий каталог — `/data` (`WORKDIR /data`, entrypoint делает `cd /data`
для режима `app/gui`), поэтому каталог `runtime-data` на хосте монтируется в `/data`.
В этом каталоге могут появляться:

- `credentials.bin` — учётные данные для входа;
- `cases.bin` — основная база кейсов;
- `selected_cases.bin` — выборка кейсов (рядом с основной базой);
- `case_attempts.json` — история прохождений (рядом с базой кейсов).

Эти файлы остаются в смонтированном каталоге на хосте и не попадают во временный
слой контейнера.

Каталог `manual-test/` и все `*.bin` исключены из Docker-контекста (`.dockerignore`/контекст сборки),
поэтому реальные учётные данные не должны попадать в образ. При первом запуске приложение
само предложит создать пароль и сохранит его в подключённом каталоге.

## Ограничения

- Нужен установленный Docker с доступом к демону.
- Для GUI нужен работающий X11/XWayland; в headless-среде запускайте тесты,
  а не `app`.
- Проверка GUI возможна только там, где контейнеру доступен X-сокет.
