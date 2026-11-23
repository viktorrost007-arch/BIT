#pragma once

// Copy this file to config.h and fill in your own values.
const char* WIFI_NAME = "your-wifi-name";
const char* WIFI_PASSWORD = "your-wifi-password";

const char* SERVER_ADDRESS = "192.168.1.10";
const uint16_t SERVER_PORT = 8080;
const char* BIT_WS_TOKEN = "replace-with-the-server-token";

// These GPIO numbers are a starting point, not yet checked against your board.
constexpr int PIN_I2S_BCLK = 4;
constexpr int PIN_I2S_WS = 5;
constexpr int PIN_MIC_DATA = 6;
constexpr int PIN_SPEAKER_DATA = 7;
constexpr int PIN_RING_DATA = 8;
constexpr int PIN_POWER_BUTTON = 9;
constexpr uint32_t POWER_BUTTON_DEBOUNCE_MS = 40;

constexpr int RING_LED_COUNT = 16;
constexpr int RING_BRIGHTNESS = 32;

constexpr int AUDIO_SAMPLE_RATE = 16000;
constexpr int AUDIO_FRAME_SAMPLES = 320;   // 20 ms of mono audio
constexpr int AUDIO_PREROLL_FRAMES = 5;    // keep the start of the phrase
constexpr int SPEECH_LEVEL = 500;          // tune this after testing the mic
constexpr int SPEECH_START_FRAMES = 2;
constexpr int SILENCE_END_FRAMES = 25;     // 500 ms of silence ends a phrase
constexpr int MAX_RECORDING_SECONDS = 12;
constexpr uint32_t SERVER_RESPONSE_TIMEOUT_MS = 90000;

const char* SOUND_POWER_ON = "/power_on.wav";
const char* SOUND_POWER_OFF = "/power_off.wav";
const char* SOUND_LISTENING = "/listening.wav";
const char* SOUND_THINKING = "/thinking.wav";
const char* SOUND_ERROR = "/error.wav";
