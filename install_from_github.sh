#!/bin/bash
set -euo pipefail

REPO="viktorrost007-arch/BIT"
SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf -- "$WORK_DIR"; rm -f -- "$SCRIPT_DIR/ollamatest.new"' EXIT
echo "=== BIT INSTALLER (LATEST RELEASE) ==="

# 1. Установка зависимостей
echo "[1/6] Installing system dependencies..."
sudo apt-get update -y
sudo apt-get install -y g++ curl alsa-utils espeak-ng libssl-dev

# 2. Узнаем последний релиз и качаем его
echo "[2/6] Getting latest release version..."
curl -fsSL "https://api.github.com/repos/$REPO/releases/latest" -o "$WORK_DIR/release.json"
TAG=$(grep -m1 '"tag_name"' "$WORK_DIR/release.json" | sed -E 's/.*"([^"]+)".*/\1/' || true)

if [ -z "$TAG" ]; then
    echo "Error: Could not find latest release."
    exit 1
fi

echo "Latest release: $TAG"
curl -fsSL "https://github.com/$REPO/archive/refs/tags/$TAG.tar.gz" -o "$WORK_DIR/repo.tar.gz"
tar -xzf "$WORK_DIR/repo.tar.gz" -C "$WORK_DIR"

FOLDER="$WORK_DIR/BIT-${TAG#v}"
if [ ! -d "$FOLDER" ]; then
    echo "Error: Release archive folder was not found."
    exit 1
fi
cp "$FOLDER"/*.cpp .
cp "$FOLDER"/*.h .
cp "$FOLDER"/*.json .
if [ ! -f "settings.txt" ] && [ -f "$FOLDER/settings.txt" ]; then cp "$FOLDER/settings.txt" .; fi
if [ ! -f "prompt.txt" ] && [ -f "$FOLDER/prompt.txt" ]; then cp "$FOLDER/prompt.txt" .; fi

# 3. Библиотеки C++
echo "[3/6] Downloading C++ libraries..."
if [ ! -f "json.hpp" ]; then curl -fsSL -o json.hpp https://github.com/nlohmann/json/releases/download/v3.11.3/json.hpp; fi
if [ ! -f "httplib.h" ]; then curl -fsSL -o httplib.h https://raw.githubusercontent.com/yhirose/cpp-httplib/master/httplib.h; fi

# 4. Piper TTS
echo "[4/6] Setting up Piper TTS..."
mkdir -p piper
if [ ! -f "piper/piper" ]; then
    curl -fL -o "$WORK_DIR/piper.tar.gz" https://github.com/rhasspy/piper/releases/latest/download/piper_linux_x86_64.tar.gz
    tar -xzf "$WORK_DIR/piper.tar.gz" -C "$WORK_DIR"
    cp -a "$WORK_DIR/piper/." piper/
    chmod +x piper/piper
fi

# 5. Голосовые модели (RU, EN, DE)
echo "[5/6] Downloading voice models..."
# Русский (Руслан)
if [ ! -f "piper/ru.onnx" ]; then
    curl -fL -o piper/ru.onnx https://huggingface.co/rhasspy/piper-voices/resolve/main/ru/ru_RU/ruslan/medium/ru_RU-ruslan-medium.onnx
    curl -fL -o piper/ru.onnx.json https://huggingface.co/rhasspy/piper-voices/resolve/main/ru/ru_RU/ruslan/medium/ru_RU-ruslan-medium.onnx.json
fi
# Английский (Lessac)
if [ ! -f "piper/en.onnx" ]; then
    curl -fL -o piper/en.onnx https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/lessac/medium/en_US-lessac-medium.onnx
    curl -fL -o piper/en.onnx.json https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/lessac/medium/en_US-lessac-medium.onnx.json
fi
# Немецкий (Thorsten)
if [ ! -f "piper/de.onnx" ]; then
    curl -fL -o piper/de.onnx https://huggingface.co/rhasspy/piper-voices/resolve/main/de/de_DE/thorsten/medium/de_DE-thorsten-medium.onnx
    curl -fL -o piper/de.onnx.json https://huggingface.co/rhasspy/piper-voices/resolve/main/de/de_DE/thorsten/medium/de_DE-thorsten-medium.onnx.json
fi

# 6. Компиляция
echo "[6/6] Compiling BIT..."
g++ -std=c++17 -DCPPHTTPLIB_OPENSSL_SUPPORT -O2 -pthread *.cpp -lssl -lcrypto -o ollamatest.new
chmod +x ollamatest.new
mv -f ollamatest.new ollamatest

echo "=== INSTALLATION COMPLETE ($TAG) ==="
echo "Run: ./ollamatest"