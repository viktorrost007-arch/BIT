FROM gcc:latest AS builder
WORKDIR /app
COPY server/*.cpp server/*.h ./
COPY json.hpp httplib.h ./
RUN g++ -std=c++17 -pthread *.cpp -o bit-server

FROM debian:stable-slim
WORKDIR /app
RUN apt-get update && apt-get install -y curl libespeak-ng1 libstdc++6 && rm -rf /var/lib/apt/lists/*

# Скачиваем Piper и модели ПРЯМО В ОБРАЗ при сборке
RUN mkdir -p /app/piper && cd /app/piper && \
    curl -fL -o piper.tar.gz https://github.com/rhasspy/piper/releases/latest/download/piper_linux_x86_64.tar.gz && \
    tar -xzf piper.tar.gz && \
    rm piper.tar.gz && \
    chmod +x piper && \
    curl -fL -o ru.onnx https://huggingface.co/rhasspy/piper-voices/resolve/main/ru/ru_RU/ruslan/medium/ru_RU-ruslan-medium.onnx && \
    curl -fL -o ru.onnx.json https://huggingface.co/rhasspy/piper-voices/resolve/main/ru/ru_RU/ruslan/medium/ru_RU-ruslan-medium.onnx.json && \
    curl -fL -o en.onnx https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/lessac/medium/en_US-lessac-medium.onnx && \
    curl -fL -o en.onnx.json https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/lessac/medium/en_US-lessac-medium.onnx.json

COPY --from=builder /app/bit-server ./
COPY server/tools.json ./tools.json
CMD ["./bit-server"]