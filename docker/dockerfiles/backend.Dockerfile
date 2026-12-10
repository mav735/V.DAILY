# Multi-stage build for the Drogon backend. Build context: repository root.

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
COPY backend/CMakeLists.txt ./
COPY backend/src ./src
COPY backend/resources ./resources
COPY backend/cmake ./cmake
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build -j"$(nproc)"

# ---- Runtime ----
FROM debian:bookworm-slim
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        libjsoncpp25 libssl3 libpq5 libsqlite3-0 libbrotli1 zlib1g libuuid1 \
        ca-certificates tini curl \
    && rm -rf /var/lib/apt/lists/* \
    && groupadd --system vdaily \
    && useradd --system --gid vdaily --home /app --shell /usr/sbin/nologin vdaily

WORKDIR /app
COPY --from=build /src/build/vdaily_backend /app/vdaily_backend
COPY backend/config.json /app/config.json
RUN chown -R vdaily:vdaily /app

EXPOSE 8080
HEALTHCHECK --interval=30s --timeout=5s --start-period=10s --retries=3 \
    CMD curl --fail --silent http://127.0.0.1:8080/v1/health || exit 1

USER vdaily
ENTRYPOINT ["/usr/bin/tini", "--", "/app/vdaily_backend", "/app/config.json"]
