#!/bin/bash
set -euo pipefail

REPO="viktorrost007-arch/BIT"
SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"
WORK_DIR="$(mktemp -d)"
trap 'rm -rf -- "$WORK_DIR"; rm -f -- "$SCRIPT_DIR/ollamatest.new"' EXIT
echo "=== BIT UPDATER (MAIN COMMIT) ==="

# 1. Зависимости и WSL-фикс
echo "[1/6] Checking system dependencies..."
MISSING_PACKAGES=()
for package in g++ curl espeak-ng; do
    if ! command -v "$package" >/dev/null 2>&1; then
        MISSING_PACKAGES+=("$package")
    fi
done
if ! command -v arecord >/dev/null 2>&1 || ! command -v aplay >/dev/null 2>&1; then
    MISSING_PACKAGES+=(alsa-utils)
fi
if [ ! -f /usr/include/openssl/ssl.h ]; then
    MISSING_PACKAGES+=(libssl-dev)
fi
if [ "${#MISSING_PACKAGES[@]}" -gt 0 ]; then
    sudo apt-get update -y
    sudo apt-get install -y "${MISSING_PACKAGES[@]}"
fi

if grep -qi microsoft /proc/version; then
    if ! command -v pulseaudio >/dev/null 2>&1; then
        echo "WSL detected. Installing PulseAudio..."
        sudo apt-get install -y pulseaudio pulseaudio-utils libasound2-plugins
    fi
    if [ ! -f "$HOME/.asoundrc" ]; then
        echo "pcm.!default { type pulse } ctl.!default { type pulse }" > "$HOME/.asoundrc"
    fi
fi

# 2. Скачивание исходников из main
echo "[2/6] Downloading latest source from main..."
curl -fsSL "https://github.com/$REPO/archive/refs/heads/main.tar.gz" -o "$WORK_DIR/repo.tar.gz"
tar -xzf "$WORK_DIR/repo.tar.gz" -C "$WORK_DIR"

SOURCE_DIR="$WORK_DIR/BIT-main"
if [ ! -d "$SOURCE_DIR" ]; then
    echo "Error: Source archive folder was not found."
    exit 1
fi
cp "$SOURCE_DIR"/*.cpp .
cp "$SOURCE_DIR"/*.h .
cp "$SOURCE_DIR"/*.json .
if [ ! -f "settings.txt" ] && [ -f "$SOURCE_DIR/settings.txt" ]; then cp "$SOURCE_DIR/settings.txt" .; fi
if [ ! -f "prompt.txt" ] && [ -f "$SOURCE_DIR/prompt.txt" ]; then cp "$SOURCE_DIR/prompt.txt" .; fi

# 3. Библиотеки C++
echo "[3/6] Checking C++ libraries..."
if [ ! -f "json.hpp" ]; then curl -fsSL -o json.hpp https://github.com/nlohmann/json/releases/download/v3.11.3/json.hpp; fi
if [ ! -f "httplib.h" ]; then curl -fsSL -o httplib.h https://raw.githubusercontent.com/yhirose/cpp-httplib/master/httplib.h; fi

# 4. Piper TTS
echo "[4/6] Checking Piper TTS..."
mkdir -p piper
if [ ! -f "piper/piper" ]; then
    curl -fL -o "$WORK_DIR/piper.tar.gz" https://github.com/rhasspy/piper/releases/latest/download/piper_linux_x86_64.tar.gz
    tar -xzf "$WORK_DIR/piper.tar.gz" -C "$WORK_DIR"
    cp -a "$WORK_DIR/piper/." piper/
    chmod +x piper/piper
fi

# 5. Голосовые модели (RU, EN, DE)
echo "[5/6] Checking voice models..."
# Русский
if [ ! -f "piper/ru.onnx" ]; then
    curl -fL -o piper/ru.onnx https://huggingface.co/rhasspy/piper-voices/resolve/main/ru/ru_RU/ruslan/medium/ru_RU-ruslan-medium.onnx
    curl -fL -o piper/ru.onnx.json https://huggingface.co/rhasspy/piper-voices/resolve/main/ru/ru_RU/ruslan/medium/ru_RU-ruslan-medium.onnx.json
fi
# Английский
if [ ! -f "piper/en.onnx" ]; then
    curl -fL -o piper/en.onnx https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/lessac/medium/en_US-lessac-medium.onnx
    curl -fL -o piper/en.onnx.json https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/lessac/medium/en_US-lessac-medium.onnx.json
fi
# Немецкий
if [ ! -f "piper/de.onnx" ]; then
    curl -fL -o piper/de.onnx https://huggingface.co/rhasspy/piper-voices/resolve/main/de/de_DE/thorsten/medium/de_DE-thorsten-medium.onnx
    curl -fL -o piper/de.onnx.json https://huggingface.co/rhasspy/piper-voices/resolve/main/de/de_DE/thorsten/medium/de_DE-thorsten-medium.onnx.json
fi

# 6. Компиляция
echo "[6/6] Compiling BIT..."
g++ -std=c++17 -DCPPHTTPLIB_OPENSSL_SUPPORT -O2 -pthread *.cpp -lssl -lcrypto -o ollamatest.new
if [ -f "ollamatest" ]; then cp -p ollamatest ollamatest.bak; fi
chmod +x ollamatest.new
mv -f ollamatest.new ollamatest

echo "=== UPDATE COMPLETE ==="