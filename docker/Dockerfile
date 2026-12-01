FROM debian:bookworm-slim AS build
RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ cmake make libpcap-dev && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY . .
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSIPRTP_BUILD_TESTS=OFF \
    && cmake --build build -j

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends \
    libpcap0.8 && rm -rf /var/lib/apt/lists/*
COPY --from=build /src/build/siprtp-probe /usr/local/bin/siprtp-probe
EXPOSE 9101
ENTRYPOINT ["siprtp-probe"]
