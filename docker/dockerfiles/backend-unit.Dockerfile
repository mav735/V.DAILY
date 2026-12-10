# Backend unit tests. Build context: repository root.
#   docker build -f docker/dockerfiles/backend-unit.Dockerfile -t vdaily-backend-unit . && docker run --rm vdaily-backend-unit
# The toolchain stage is kept byte-identical to backend.Dockerfile so both
# images share its cached layers.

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

# ---- Build and run tests ----
FROM drogon-base AS test
WORKDIR /src
COPY backend/CMakeLists.txt ./
COPY backend/src ./src
COPY backend/resources ./resources
COPY backend/cmake ./cmake
COPY backend/tests ./tests
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
    && cmake --build build -j"$(nproc)" --target backend_unit_tests
CMD ["ctest", "--test-dir", "/src/build", "--output-on-failure"]
