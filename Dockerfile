# Сборка и тестирование игры в Ubuntu 24.04 с Qt 6.
# Образ не содержит реальных учётных данных: рабочие файлы подключаются в /data.

FROM ubuntu:24.04 AS build

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        build-essential \
        cmake \
        libssl-dev \
        qt6-base-dev \
        qt6-base-dev-tools \
    && rm -rf /var/lib/apt/lists/* \
    && useradd --create-home --shell /usr/sbin/nologin appuser

WORKDIR /src
COPY . .
RUN chown -R appuser:appuser /src

USER appuser
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build --parallel \
    && cd build \
    && QT_QPA_PLATFORM=offscreen ctest --output-on-failure


FROM ubuntu:24.04 AS runtime

ENV DEBIAN_FRONTEND=noninteractive
ENV HOME=/tmp
ENV QT_QPA_PLATFORM=offscreen

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        ca-certificates \
        cmake \
        libqt6core6t64 \
        libqt6gui6t64 \
        libqt6widgets6t64 \
        libqt6network6t64 \
        libqt6test6t64 \
        libssl3t64 \
        qt6-qpa-plugins \
        libgl1 \
        libxkbcommon-x11-0 \
        libxcb-cursor0 \
        util-linux \
    && rm -rf /var/lib/apt/lists/* \
    && useradd --create-home --shell /usr/sbin/nologin appuser

COPY --from=build /src/build/game /usr/local/bin/game
COPY --from=build /src/build/*_tests /src/build/
COPY --from=build /src/build/CTestTestfile.cmake /src/build/CTestTestfile.cmake
COPY --from=build /src/cases_source.md /src/cases_source.md

COPY docker/entrypoint.sh /usr/local/bin/entrypoint.sh
RUN chmod 0755 /usr/local/bin/entrypoint.sh \
    && chmod -R a+rX /src/build /src/cases_source.md \
    && chmod a+rx /usr/local/bin/game \
    && chown -R appuser:appuser /src/build \
    && mkdir -p /data \
    && chmod 0777 /data

WORKDIR /data
USER appuser
ENTRYPOINT ["/usr/local/bin/entrypoint.sh"]
CMD ["test"]
