# Telegram bot. Build context: repository root.

# ---- Drogon toolchain ----
FROM debian:bookworm-slim AS drogon-base
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential cmake git ca-certificates pkg-config \
        libjsoncpp-dev uuid-dev zlib1g-dev openssl libssl-dev \
        libpq-dev libsqlite3-dev libbrotli-dev \
    && rm -rf /var/lib/apt/lists/*

ARG DROGON_VERSION=v1.9.13
RUN git clone --depth 1 --branch ${DROGON_VERSION} --recurse-submodules \
        https://github.com/drogonframework/drogon.git /tmp/drogon \
    && cmake -S /tmp/drogon -B /tmp/drogon/build \
        -DCMAKE_BUILD_TYPE=Release -DBUILD_EXAMPLES=OFF -DBUILD_CTL=OFF \
    && cmake --build /tmp/drogon/build -j"$(nproc)" \
    && cmake --install /tmp/drogon/build \
    && rm -rf /tmp/drogon

# ---- Build ----
FROM drogon-base AS build
WORKDIR /src
COPY tgbot/ ./
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build -j"$(nproc)" --target vdaily_tgbot

# ---- Runtime ----
FROM debian:bookworm-slim
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        libjsoncpp25 libssl3 libpq5 libsqlite3-0 libbrotli1 zlib1g libuuid1 \
        ca-certificates tini \
    && rm -rf /var/lib/apt/lists/* \
    && groupadd --system vdaily \
    && useradd --system --gid vdaily --home /app --shell /usr/sbin/nologin vdaily

WORKDIR /app
COPY --from=build /src/build/vdaily_tgbot /app/vdaily_tgbot
COPY tgbot/config.json /app/config.json
RUN chown -R vdaily:vdaily /app

USER vdaily
ENTRYPOINT ["/usr/bin/tini", "--", "/app/vdaily_tgbot", "/app/config.json"]
