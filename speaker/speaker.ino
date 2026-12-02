#include <WiFi.h>
#include <WebSocketsClient.h>
#include <ESP_I2S.h>
#include <Adafruit_NeoPixel.h>
#include <LittleFS.h>
#include <math.h>
#include <string.h>

#if __has_include("config.h")
#include "config.h"
#else
#include "config.example.h"
#endif

I2SClass I2S;
WebSocketsClient webSocket;
Adafruit_NeoPixel ring(RING_LED_COUNT, PIN_RING_DATA, NEO_GRB + NEO_KHZ800);

enum SpeakerState {
    STATE_OFF,
    STATE_OFFLINE,
    STATE_WAKE_WORD,
    STATE_COMMAND,
    STATE_RECORDING_WAKE,
    STATE_RECORDING_COMMAND,
    STATE_WAITING_FOR_SERVER,
    STATE_PLAYING,
    STATE_ERROR
};

struct WavInfo {
    uint16_t format;
    uint16_t channels;
    uint16_t bitsPerSample;
    uint32_t sampleRate;
    uint32_t dataSize;
    size_t dataOffset;
};

struct AudioFrame {
    int16_t samples[AUDIO_FRAME_SAMPLES];
};

SpeakerState state = STATE_OFFLINE;
AudioFrame preRoll[AUDIO_PREROLL_FRAMES];
int preRollCount = 0;
int preRollPosition = 0;
int loudFrames = 0;
int quietFrames = 0;
bool speakerEnabled = false;
bool i2sStarted = false;
bool serverAudioStarted = false;
bool serverAudioPlaying = false;
bool LittleFSReady = false;
uint32_t recordingStarted = 0;
uint32_t serverWaitStarted = 0;
uint32_t errorStarted = 0;
uint32_t lastLightUpdate = 0;
uint32_t buttonChangedAt = 0;
int lightPosition = 0;
bool buttonLastReading = HIGH;
bool buttonStableState = HIGH;

uint8_t serverWavHeader[4096];
size_t serverWavHeaderSize = 0;
WavInfo serverWavInfo = {};
uint32_t serverAudioRemaining = 0;

void setState(SpeakerState newState) {
    state = newState;
    lightPosition = 0;
}

uint16_t read16(const uint8_t* data) {
    return static_cast<uint16_t>(data[0]) |
           (static_cast<uint16_t>(data[1]) << 8);
}

uint32_t read32(const uint8_t* data) {
    return static_cast<uint32_t>(data[0]) |
           (static_cast<uint32_t>(data[1]) << 8) |
           (static_cast<uint32_t>(data[2]) << 16) |
           (static_cast<uint32_t>(data[3]) << 24);
}

bool parseWavHeader(const uint8_t* data, size_t length, WavInfo& info) {
    if (length < 12 || memcmp(data, "RIFF", 4) != 0 ||
        memcmp(data + 8, "WAVE", 4) != 0) {
        return false;
    }

    bool foundFormat = false;
    size_t position = 12;

    while (position + 8 <= length) {
        uint32_t chunkSize = read32(data + position + 4);
        size_t chunkData = position + 8;

        if (memcmp(data + position, "fmt ", 4) == 0 && chunkSize >= 16) {
            if (chunkData + 16 > length) return false;
            info.format = read16(data + chunkData);
            info.channels = read16(data + chunkData + 2);
            info.sampleRate = read32(data + chunkData + 4);
            info.bitsPerSample = read16(data + chunkData + 14);
            foundFormat = true;
        }

        if (memcmp(data + position, "data", 4) == 0) {
            if (!foundFormat) return false;
            info.dataOffset = chunkData;
            info.dataSize = chunkSize;
            return info.format == 1 &&
                   (info.channels == 1 || info.channels == 2) &&
                   info.bitsPerSample == 16 &&
                   info.sampleRate > 0;
        }

        if (chunkData > length || chunkSize > length - chunkData) return false;
        size_t nextChunk = chunkData + chunkSize;
        if (chunkSize & 1) {
            if (nextChunk >= length) return false;
            nextChunk++;
        }
        position = nextChunk;
    }

    return false;
}

bool beginMicrophone() {
    if (i2sStarted) I2S.end();
    I2S.setPins(PIN_I2S_BCLK, PIN_I2S_WS, PIN_SPEAKER_DATA, PIN_MIC_DATA);

    if (!I2S.begin(I2S_MODE_STD, AUDIO_SAMPLE_RATE,
                   I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO)) {
        Serial.println("Could not start I2S microphone");
        i2sStarted = false;
        setState(STATE_ERROR);
        errorStarted = millis();
        return false;
    }

    I2S.setTimeout(30);
    i2sStarted = true;
    return true;
}

bool beginSpeaker(uint32_t sampleRate, uint16_t channels) {
    if (i2sStarted) I2S.end();
    I2S.setPins(PIN_I2S_BCLK, PIN_I2S_WS, PIN_SPEAKER_DATA);

    i2s_slot_mode_t slotMode = I2S_SLOT_MODE_STEREO;
    if (channels == 1) {
        slotMode = I2S_SLOT_MODE_MONO;
    }

    if (!I2S.begin(I2S_MODE_STD, sampleRate,
                   I2S_DATA_BIT_WIDTH_16BIT, slotMode)) {
        Serial.println("Could not start I2S speaker");
        i2sStarted = false;
        return false;
    }

    i2sStarted = true;
    return true;
}

bool writeSpeakerAudio(const uint8_t* audio, size_t length) {
    while (length > 0) {
        size_t bytesWritten = I2S.write(audio, length);
        if (bytesWritten == 0) {
            Serial.println("Could not write audio to I2S");
            return false;
        }

        audio += bytesWritten;
        length -= bytesWritten;
    }

    return true;
}

bool readWavInfo(File& file, WavInfo& info) {
    uint8_t header[12];
    if (file.read(header, sizeof(header)) != sizeof(header) ||
        memcmp(header, "RIFF", 4) != 0 ||
        memcmp(header + 8, "WAVE", 4) != 0) {
        return false;
    }

    bool foundFormat = false;
    while (file.available()) {
        uint8_t chunkHeader[8];
        if (file.read(chunkHeader, sizeof(chunkHeader)) != sizeof(chunkHeader)) {
            return false;
        }

        uint32_t chunkSize = read32(chunkHeader + 4);
        size_t chunkData = file.position();
        size_t fileSize = file.size();
        if (chunkData > fileSize || chunkSize > fileSize - chunkData) {
            return false;
        }

        if (memcmp(chunkHeader, "fmt ", 4) == 0 && chunkSize >= 16) {
            uint8_t format[16];
            if (file.read(format, sizeof(format)) != sizeof(format)) return false;
            info.format = read16(format);
            info.channels = read16(format + 2);
            info.sampleRate = read32(format + 4);
            info.bitsPerSample = read16(format + 14);
            foundFormat = true;
        }

        if (memcmp(chunkHeader, "data", 4) == 0) {
            if (!foundFormat) return false;
            info.dataOffset = chunkData;
            info.dataSize = chunkSize;
            return info.format == 1 &&
                   (info.channels == 1 || info.channels == 2) &&
                   info.bitsPerSample == 16 &&
                   info.sampleRate > 0;
        }

        size_t nextChunk = chunkData + chunkSize + (chunkSize & 1);
        if (!file.seek(nextChunk)) return false;
    }

    return false;
}

void updateLights();

void playWav(File& file) {
    WavInfo info = {};
    if (!readWavInfo(file, info)) {
        Serial.println("Unsupported WAV file; use PCM 16-bit mono or stereo");
        return;
    }

    size_t fileSize = file.size();
    if (info.dataOffset > fileSize ||
        info.dataSize > fileSize - info.dataOffset) {
        Serial.println("WAV data is shorter than its header says");
        return;
    }

    if (!beginSpeaker(info.sampleRate, info.channels)) {
        beginMicrophone();
        return;
    }
    if (!file.seek(info.dataOffset)) {
        Serial.println("Could not seek to WAV audio");
        beginMicrophone();
        return;
    }

    uint8_t audio[2048];
    uint32_t remaining = info.dataSize;
    while (remaining > 0) {
        size_t bytesToRead = sizeof(audio);
        if (remaining < bytesToRead) {
            bytesToRead = remaining;
        }
        size_t bytesRead = file.read(audio, bytesToRead);
        if (bytesRead == 0) {
            Serial.println("Could not read WAV audio");
            break;
        }

        if (!writeSpeakerAudio(audio, bytesRead)) break;
        remaining -= bytesRead;
        updateLights();
    }

    beginMicrophone();
}

void playSound(const char* path) {
    if (!LittleFSReady) {
        Serial.println("LittleFS is unavailable; sound was skipped");
        return;
    }

    File file = LittleFS.open(path, "r");
    if (!file) {
        Serial.print("Sound file not found: ");
        Serial.println(path);
        return;
    }

    playWav(file);
    file.close();
}

void clearPreRoll() {
    preRollCount = 0;
    preRollPosition = 0;
    loudFrames = 0;
    quietFrames = 0;
}

void showError(const char* message) {
    Serial.println(message);
    setState(STATE_ERROR);
    errorStarted = millis();
    clearPreRoll();
    playSound(SOUND_ERROR);
}

bool sendAudioFrame(const AudioFrame& frame) {
    return webSocket.sendBIN(
        reinterpret_cast<const uint8_t*>(frame.samples),
        sizeof(frame.samples));
}

void startRecording(bool command) {
    if (command) {
        setState(STATE_RECORDING_COMMAND);
    } else {
        setState(STATE_RECORDING_WAKE);
    }
    recordingStarted = millis();
    quietFrames = 0;

}

void finishRecording() {
    if (webSocket.isConnected()) {
        if (webSocket.sendTXT("{\"type\":\"audio_end\"}")) {
            serverWaitStarted = millis();
            setState(STATE_WAITING_FOR_SERVER);
        } else {
            showError("Could not finish sending microphone audio");
        }
    } else {
        setState(STATE_OFFLINE);
    }
    clearPreRoll();
}

void savePreRoll(const AudioFrame& frame) {
    preRoll[preRollPosition] = frame;
    preRollPosition = (preRollPosition + 1) % AUDIO_PREROLL_FRAMES;
    if (preRollCount < AUDIO_PREROLL_FRAMES) preRollCount++;
}

void sendPreRoll() {
    int firstFrame = (preRollPosition - preRollCount + AUDIO_PREROLL_FRAMES)
                     % AUDIO_PREROLL_FRAMES;
    for (int i = 0; i < preRollCount; i++) {
        int frameIndex = (firstFrame + i) % AUDIO_PREROLL_FRAMES;
        if (!sendAudioFrame(preRoll[frameIndex])) {
            Serial.println("Could not send microphone audio");
            finishRecording();
            return;
        }
    }
}

void handleMicrophone() {
    if (!i2sStarted) return;

    int32_t raw[AUDIO_FRAME_SAMPLES * 2];
    size_t bytesRead = I2S.readBytes(
        reinterpret_cast<char*>(raw), sizeof(raw));
    if (bytesRead != sizeof(raw)) return;

    AudioFrame frame;
    uint32_t level = 0;

    for (int i = 0; i < AUDIO_FRAME_SAMPLES; i++) {
        frame.samples[i] = static_cast<int16_t>(raw[i * 2] >> 16);
        level += abs(static_cast<int>(frame.samples[i]));
    }
    level /= AUDIO_FRAME_SAMPLES;

    if (!webSocket.isConnected()) return;

    if (state == STATE_WAKE_WORD || state == STATE_COMMAND) {
        savePreRoll(frame);
        if (level >= SPEECH_LEVEL) loudFrames++;
        else loudFrames = 0;

        if (loudFrames >= SPEECH_START_FRAMES) {
            startRecording(state == STATE_COMMAND);
            sendPreRoll();
        }
        return;
    }

    if (state != STATE_RECORDING_WAKE &&
        state != STATE_RECORDING_COMMAND) return;

    if (!sendAudioFrame(frame)) {
        Serial.println("Could not send microphone audio");
        finishRecording();
        return;
    }

    if (level < SPEECH_LEVEL) quietFrames++;
    else quietFrames = 0;

    uint32_t recordingLimit = MAX_RECORDING_SECONDS * 1000UL;
    if (quietFrames >= SILENCE_END_FRAMES ||
        millis() - recordingStarted >= recordingLimit) {
        finishRecording();
    }
}

void beginServerAudio() {
    serverAudioStarted = true;
    serverAudioPlaying = false;
    serverWavHeaderSize = 0;
    serverAudioRemaining = 0;
    setState(STATE_PLAYING);
}

void failServerAudio(const char* message) {
    serverAudioStarted = false;
    serverAudioPlaying = false;
    beginMicrophone();
    showError(message);
}

void handleServerAudio(const uint8_t* data, size_t length) {
    if (!serverAudioStarted || length == 0) return;

    if (!serverAudioPlaying) {
        if (length > sizeof(serverWavHeader) - serverWavHeaderSize) {
            failServerAudio("WAV header is too large");
            return;
        }

        memcpy(serverWavHeader + serverWavHeaderSize, data, length);
        serverWavHeaderSize += length;

        if (serverWavHeaderSize < 12) return;
        if (memcmp(serverWavHeader, "RIFF", 4) != 0 ||
            memcmp(serverWavHeader + 8, "WAVE", 4) != 0) {
            failServerAudio("Server sent invalid WAV audio");
            return;
        }

        if (!parseWavHeader(serverWavHeader, serverWavHeaderSize, serverWavInfo)) {
            if (serverWavHeaderSize < sizeof(serverWavHeader)) return;
            failServerAudio("Unsupported server WAV format");
            return;
        }

        if (!beginSpeaker(serverWavInfo.sampleRate, serverWavInfo.channels)) {
            failServerAudio("Could not start speaker I2S");
            return;
        }

        serverAudioPlaying = true;
        size_t audioStart = serverWavInfo.dataOffset;
        size_t audioBytes = serverWavHeaderSize - audioStart;
        if (audioBytes > serverWavInfo.dataSize) {
            audioBytes = serverWavInfo.dataSize;
        }
        if (audioBytes > 0) {
            if (!writeSpeakerAudio(serverWavHeader + audioStart, audioBytes)) {
                failServerAudio("Could not play server audio");
                return;
            }
            serverAudioRemaining = serverWavInfo.dataSize - audioBytes;
        } else {
            serverAudioRemaining = serverWavInfo.dataSize;
        }
        updateLights();
        return;
    }

    size_t audioBytes = length;
    if (serverAudioRemaining < audioBytes) {
        audioBytes = serverAudioRemaining;
    }
    if (audioBytes > 0) {
        if (!writeSpeakerAudio(data, audioBytes)) {
            failServerAudio("Could not play server audio");
            return;
        }
        serverAudioRemaining -= audioBytes;
        updateLights();
    }
}

void finishServerAudio() {
    if (!serverAudioStarted) return;

    bool audioFinished = serverAudioPlaying && serverAudioRemaining == 0;
    serverAudioStarted = false;
    serverAudioPlaying = false;
    bool microphoneStarted = beginMicrophone();
    clearPreRoll();
    if (!microphoneStarted) return;
    if (audioFinished) {
        setState(STATE_WAKE_WORD);
    } else {
        showError("Server audio ended before playback was complete");
    }
}

void handleWebSocketEvent(WStype_t type, uint8_t* payload, size_t length) {
    if (type == WStype_CONNECTED) {
        if (!speakerEnabled) return;
        Serial.println("Connected to BIT server");
        clearPreRoll();
        setState(STATE_WAKE_WORD);
        return;
    }

    if (type == WStype_DISCONNECTED) {
        Serial.println("Disconnected from BIT server");
        serverAudioStarted = false;
        serverAudioPlaying = false;
        if (!speakerEnabled) {
            setState(STATE_OFF);
            return;
        }
        setState(STATE_OFFLINE);
        beginMicrophone();
        return;
    }

    if (!speakerEnabled) return;

    if (type == WStype_TEXT) {
        String message;
        message.reserve(length);
        for (size_t i = 0; i < length; i++) message += static_cast<char>(payload[i]);

        if (message.indexOf("\"listening\"") >= 0) {
            setState(STATE_COMMAND);
            playSound(SOUND_LISTENING);
        } else if (message.indexOf("\"thinking\"") >= 0) {
            serverWaitStarted = millis();
            setState(STATE_WAITING_FOR_SERVER);
            playSound(SOUND_THINKING);
        } else if (message.indexOf("\"wake_not_detected\"") >= 0) {
            clearPreRoll();
            setState(STATE_WAKE_WORD);
        } else if (message.indexOf("\"audio_start\"") >= 0) {
            beginServerAudio();
        } else if (message.indexOf("\"audio_end\"") >= 0) {
            finishServerAudio();
        } else if (message.indexOf("\"error\"") >= 0) {
            serverAudioStarted = false;
            serverAudioPlaying = false;
            beginMicrophone();
            showError("BIT server reported an error");
        }
        return;
    }

    if (type == WStype_BIN) {
        handleServerAudio(payload, length);
    }
}

void turnSpeakerOn() {
    if (speakerEnabled) return;

    speakerEnabled = true;
    clearPreRoll();
    setState(STATE_WAKE_WORD);
    bool microphoneStarted = beginMicrophone();
    playSound(SOUND_POWER_ON);
    if (!microphoneStarted) {
        showError("Could not start I2S microphone");
    }

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(WIFI_NAME, WIFI_PASSWORD);
    webSocket.begin(SERVER_ADDRESS, SERVER_PORT, "/speaker");
}

void turnSpeakerOff() {
    if (!speakerEnabled) return;

    playSound(SOUND_POWER_OFF);
    speakerEnabled = false;
    serverAudioStarted = false;
    serverAudioPlaying = false;
    clearPreRoll();

    webSocket.disconnect();
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);

    if (i2sStarted) {
        I2S.end();
        i2sStarted = false;
    }

    ring.clear();
    ring.show();
    setState(STATE_OFF);
}

void handlePowerButton() {
    bool reading = digitalRead(PIN_POWER_BUTTON);
    if (reading != buttonLastReading) {
        buttonLastReading = reading;
        buttonChangedAt = millis();
    }

    if (millis() - buttonChangedAt < POWER_BUTTON_DEBOUNCE_MS) return;
    if (buttonStableState == buttonLastReading) return;

    buttonStableState = buttonLastReading;
    if (buttonStableState == LOW) {
        if (speakerEnabled) turnSpeakerOff();
        else turnSpeakerOn();
    }
}

void drawDot(uint32_t color) {
    ring.clear();
    ring.setPixelColor(lightPosition, color);
    ring.show();
    lightPosition = (lightPosition + 1) % RING_LED_COUNT;
}

void drawSnake(uint32_t color, int length) {
    ring.clear();
    length = constrain(length, 1, RING_LED_COUNT);

    for (int i = 0; i < length; i++) {
        int pixel = (lightPosition - i + RING_LED_COUNT) % RING_LED_COUNT;
        ring.setPixelColor(pixel, color);
    }

    ring.show();
    lightPosition = (lightPosition + 1) % RING_LED_COUNT;
}

void drawRingPattern() {
    const uint32_t colors[] = {
        ring.Color(50, 0, 0),
        ring.Color(0, 0, 50),
        0,
        ring.Color(0, 30, 0)
    };

    for (int i = 0; i < RING_LED_COUNT; i++) {
        int pixel = (i + lightPosition) % RING_LED_COUNT;
        ring.setPixelColor(pixel, colors[i % 4]);
    }

    ring.show();
    lightPosition = (lightPosition + 1) % RING_LED_COUNT;
}

void drawPulse(uint32_t color) {
    float phase = static_cast<float>(millis() % 1600) / 1600.0f;
    uint8_t brightness = static_cast<uint8_t>(
        (sinf(phase * 2.0f * PI) + 1.0f) * 0.5f * RING_BRIGHTNESS);
    ring.setBrightness(brightness);
    ring.fill(color);
    ring.show();
}

void drawRainbow() {
    for (int i = 0; i < RING_LED_COUNT; i++) {
        uint16_t hue = static_cast<uint16_t>(
            (millis() * 12 + i * (65535 / RING_LED_COUNT)) & 0xFFFF);
        ring.setPixelColor(i, ring.gamma32(ring.ColorHSV(hue, 255, 70)));
    }
    ring.show();
}

void updateLights() {
    if (millis() - lastLightUpdate < 50) return;
    lastLightUpdate = millis();
    ring.setBrightness(RING_BRIGHTNESS);

    switch (state) {
        case STATE_OFF:
            break;
        case STATE_OFFLINE:
            drawPulse(ring.Color(30, 0, 0));
            break;
        case STATE_WAKE_WORD:
            drawPulse(ring.Color(0, 0, 50));
            break;
        case STATE_COMMAND:
            drawPulse(ring.Color(40, 0, 50));
            break;
        case STATE_RECORDING_WAKE:
        case STATE_RECORDING_COMMAND:
            ring.fill(ring.Color(50, 0, 0));
            ring.show();
            break;
        case STATE_WAITING_FOR_SERVER:
            drawDot(ring.Color(50, 25, 0));
            break;
        case STATE_PLAYING:
            drawRainbow();
            break;
        case STATE_ERROR:
            ring.fill(ring.Color(60, 0, 0));
            ring.show();
            break;
    }
}

void setup() {
    Serial.begin(115200);
    pinMode(PIN_POWER_BUTTON, INPUT_PULLUP);
    buttonLastReading = digitalRead(PIN_POWER_BUTTON);
    buttonStableState = buttonLastReading;
    buttonChangedAt = millis();

    ring.begin();
    ring.setBrightness(RING_BRIGHTNESS);
    ring.clear();
    ring.show();

    if (!LittleFS.begin(false)) {
        Serial.println("LittleFS is not available; custom sounds will be skipped");
    } else {
        LittleFSReady = true;
    }

    webSocket.setExtraHeaders(
        (String("Authorization: Bearer ") + BIT_WS_TOKEN + "\r\n").c_str());
    webSocket.setReconnectInterval(3000);
    webSocket.enableHeartbeat(15000, 3000, 2);
    webSocket.onEvent(handleWebSocketEvent);

    turnSpeakerOn();
}

void loop() {
    handlePowerButton();
    if (speakerEnabled) {
        webSocket.loop();

        if (state != STATE_PLAYING && i2sStarted) {
            handleMicrophone();
        }

        if (state == STATE_ERROR && millis() - errorStarted >= 1500) {
            bool microphoneReady = i2sStarted;
            if (!microphoneReady) {
                microphoneReady = beginMicrophone();
            }

            if (microphoneReady) {
                if (webSocket.isConnected()) {
                    setState(STATE_WAKE_WORD);
                } else {
                    setState(STATE_OFFLINE);
                }
            }
        }

        if (state == STATE_WAITING_FOR_SERVER &&
            millis() - serverWaitStarted >= SERVER_RESPONSE_TIMEOUT_MS) {
            showError("BIT server response timed out");
        }
    }

    updateLights();
}
