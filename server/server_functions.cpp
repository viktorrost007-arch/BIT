#include "server_headers.h"
#include <algorithm>
#include <unistd.h>

void writeWavHeader(fstream& file, uint32_t audio_size);

// Внутренние данные и вспомогательные функции используются только в этом файле.
namespace {
httplib::ws::WebSocket* laptop_ws = nullptr;
mutex laptop_mutex;
condition_variable laptop_reply_ready;
uint64_t next_command_id = 0;
uint64_t pending_command_id = 0;
uint64_t reply_command_id = 0;
bool command_pending = false;
string laptop_reply;
mutex history_mutex;

bool isAuthorized(const httplib::Request& req) {
    return req.get_header_value("Authorization") == "Bearer " + BIT_WS_TOKEN;
}

bool sendSpeakerStatus(httplib::ws::WebSocket& ws, const string& type) {
    if (!ws.send(json{{"type", type}}.dump())) {
        cerr << "Can't send speaker status: " << type << endl;
        return false;
    }
    return true;
}

bool sendSpeakerAudio(httplib::ws::WebSocket& ws, const string& audio) {
    constexpr size_t chunk_size = 4096;
    if (!sendSpeakerStatus(ws, "audio_start")) return false;

    for (size_t offset = 0; offset < audio.size(); offset += chunk_size) {
        size_t size = min(chunk_size, audio.size() - offset);
        if (!ws.send(audio.data() + offset, size)) {
            cerr << "Can't send speaker audio" << endl;
            return false;
        }
    }

    return sendSpeakerStatus(ws, "audio_end");
}

bool containsWakeWord(string text) {
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == ',' || text[i] == '.' || text[i] == '!' ||
            text[i] == '?' || text[i] == ':' || text[i] == ';' ||
            text[i] == '-' || text[i] == '\n') {
            text[i] = ' ';
        }
    }

    istringstream words(text);
    string word;
    while (words >> word) {
        if (word == "БИТ" || word == "Бит" || word == "бит" ||
            word == "BIT" || word == "Bit" || word == "bit") {
            return true;
        }
    }
    return false;
}

void removeAudioFile(fstream& audio_file, string& audio_filepath,
                     uint64_t& audio_size) {
    if (audio_file.is_open()) audio_file.close();
    audio_file.clear();
    if (!audio_filepath.empty()) remove(audio_filepath.c_str());
    audio_filepath.clear();
    audio_size = 0;
}

bool openAudioFile(fstream& audio_file, string& audio_filepath,
                   uint64_t& audio_size) {
    char temp_path[] = "/tmp/bit-audio-XXXXXX";
    int temp_file = mkstemp(temp_path);
    if (temp_file == -1) {
        cerr << "Can't create temporary audio file" << endl;
        return false;
    }

    close(temp_file);
    audio_filepath = temp_path;
    audio_file.open(audio_filepath, ios::binary | ios::in | ios::out);
    if (!audio_file.is_open()) {
        cerr << "Can't open temporary audio file" << endl;
        remove(audio_filepath.c_str());
        audio_filepath.clear();
        audio_file.clear();
        return false;
    }

    writeWavHeader(audio_file, 0);
    audio_file.seekp(44);
    if (!audio_file) {
        cerr << "Can't prepare temporary WAV file" << endl;
        removeAudioFile(audio_file, audio_filepath, audio_size);
        return false;
    }
    return true;
}

bool saveAudioChunk(fstream& audio_file, string& audio_filepath,
                    uint64_t& audio_size, const string& chunk) {
    if (!audio_file.is_open() &&
        !openAudioFile(audio_file, audio_filepath, audio_size)) {
        return false;
    }

    if (chunk.size() > UINT32_MAX - 36 - audio_size) {
        cerr << "Audio recording is too large for a WAV file" << endl;
        removeAudioFile(audio_file, audio_filepath, audio_size);
        return false;
    }

    audio_file.write(chunk.data(), chunk.size());
    if (!audio_file) {
        cerr << "Can't write audio data" << endl;
        removeAudioFile(audio_file, audio_filepath, audio_size);
        return false;
    }

    audio_size += chunk.size();
    return true;
}

bool finishAudioFile(fstream& audio_file, string& audio_filepath,
                     uint64_t& audio_size) {
    if (!audio_file.is_open() || audio_size == 0) {
        cerr << "Received audio_end without audio data" << endl;
        removeAudioFile(audio_file, audio_filepath, audio_size);
        return false;
    }

    if (audio_size % 2 != 0) {
        cerr << "Audio data must contain complete 16-bit samples" << endl;
        removeAudioFile(audio_file, audio_filepath, audio_size);
        return false;
    }

    writeWavHeader(audio_file, static_cast<uint32_t>(audio_size));
    audio_file.close();
    if (!audio_file) {
        cerr << "Can't finish WAV file" << endl;
        removeAudioFile(audio_file, audio_filepath, audio_size);
        return false;
    }

    audio_size = 0;
    return true;
}

bool isAudioEndMessage(const string& message) {
    try {
        json control = json::parse(message);
        return control.is_object() &&
               control.contains("type") &&
               control["type"].is_string() &&
               control["type"] == "audio_end";
    } catch (const json::parse_error& e) {
        cerr << "Invalid speaker message: " << e.what() << endl;
        return false;
    }
}

void handleSpeakerTranscription(httplib::ws::WebSocket& ws,
                                const string& text,
                                bool& awaiting_command) {
    if (text.empty()) {
        sendSpeakerStatus(ws, "error");
        return;
    }

    if (!awaiting_command) {
        if (containsWakeWord(text)) {
            awaiting_command = true;
            sendSpeakerStatus(ws, "listening");
        } else {
            sendSpeakerStatus(ws, "wake_not_detected");
        }
        return;
    }

    awaiting_command = false;
    sendSpeakerStatus(ws, "thinking");

    lock_guard<mutex> lock(history_mutex);
    history.push_back({ {"role", "user"}, {"content", text} });
    while (SendToOllama()) { }

    if (history.empty() || !history.back().contains("role") ||
        !history.back()["role"].is_string() ||
        history.back()["role"] != "assistant" ||
        !history.back().contains("content") ||
        !history.back()["content"].is_string()) {
        sendSpeakerStatus(ws, "error");
        return;
    }

    string answer = history.back()["content"];
    string audio_bytes = generateAudio(answer);
    if (audio_bytes.empty()) {
        sendSpeakerStatus(ws, "error");
    } else {
        sendSpeakerAudio(ws, audio_bytes);
    }
}
}

void writeWavHeader(fstream& file, uint32_t audio_size) {
    uint32_t file_size = audio_size + 36;
    uint32_t sample_rate = 16000;
    uint16_t channels = 1;
    uint16_t bits_per_sample = 16;
    uint32_t byte_rate = sample_rate * channels * bits_per_sample / 8;
    uint16_t block_align = channels * bits_per_sample / 8;

    file.seekp(0);
    file.write("RIFF", 4);
    file.write(reinterpret_cast<const char*>(&file_size), 4);
    file.write("WAVEfmt ", 8);

    uint32_t format_size = 16;
    uint16_t audio_format = 1;
    file.write(reinterpret_cast<const char*>(&format_size), 4);
    file.write(reinterpret_cast<const char*>(&audio_format), 2);
    file.write(reinterpret_cast<const char*>(&channels), 2);
    file.write(reinterpret_cast<const char*>(&sample_rate), 4);
    file.write(reinterpret_cast<const char*>(&byte_rate), 4);
    file.write(reinterpret_cast<const char*>(&block_align), 2);
    file.write(reinterpret_cast<const char*>(&bits_per_sample), 2);
    file.write("data", 4);
    file.write(reinterpret_cast<const char*>(&audio_size), 4);
}

bool start_websocket_server() {
    httplib::Server svr;

    svr.WebSocket("/laptop", [](const httplib::Request& req, httplib::ws::WebSocket& ws) {
        if (!isAuthorized(req)) {
            ws.close(httplib::ws::CloseStatus::PolicyViolation, "Unauthorized");
            return;
        }

        {
            lock_guard<mutex> lock(laptop_mutex);
            laptop_ws = &ws;
        }

        string msg;
        int message_type;
        while ((message_type = ws.read(msg)) != httplib::ws::Fail) {
            if (message_type != httplib::ws::Text) continue;

            try {
                json response = json::parse(msg);
                if (!response.is_object() || !response.contains("id") ||
                    !response["id"].is_number_integer() ||
                    !response.contains("output") ||
                    !response["output"].is_string()) {
                    cerr << "Invalid laptop response" << endl;
                    continue;
                }

                lock_guard<mutex> lock(laptop_mutex);
                uint64_t response_id = response["id"].get<uint64_t>();
                if (command_pending && response_id == pending_command_id) {
                    laptop_reply = response["output"];
                    reply_command_id = response_id;
                    command_pending = false;
                    laptop_reply_ready.notify_one();
                }
            } catch (const json::exception& e) {
                cerr << "Invalid laptop response: " << e.what() << endl;
            }
        }

        {
            lock_guard<mutex> lock(laptop_mutex);
            if (laptop_ws == &ws) {
                laptop_ws = nullptr;
                if (command_pending) {
                    laptop_reply = "[Error] Laptop disconnected";
                    reply_command_id = pending_command_id;
                    command_pending = false;
                }
            }
        }
        laptop_reply_ready.notify_one();
    });

    svr.WebSocket("/speaker", [](const httplib::Request& req, httplib::ws::WebSocket& ws) {
        if (!isAuthorized(req)) {
            ws.close(httplib::ws::CloseStatus::PolicyViolation, "Unauthorized");
            return;
        }

        bool awaiting_command = false;
        fstream audio_file;
        string audio_filepath;
        uint64_t audio_size = 0;
        string msg;
        int message_type;
        while ((message_type = ws.read(msg)) != httplib::ws::Fail) {
            if (message_type == httplib::ws::Binary) {
                saveAudioChunk(audio_file, audio_filepath, audio_size, msg);
                continue;
            }

            if (message_type != httplib::ws::Text) continue;
            if (!isAudioEndMessage(msg)) continue;
            if (!finishAudioFile(audio_file, audio_filepath, audio_size)) continue;

            string text = sendToWhisper(audio_filepath);
            removeAudioFile(audio_file, audio_filepath, audio_size);
            handleSpeakerTranscription(ws, text, awaiting_command);
        }

        removeAudioFile(audio_file, audio_filepath, audio_size);
    });

    if (!svr.listen("0.0.0.0", SERVER_PORT)) {
        cerr << "Can't start WebSocket server on port " << SERVER_PORT << endl;
        return false;
    }
    return true;
}

string call_laptop(const string& command) {
    unique_lock<mutex> lock(laptop_mutex);
    if (!laptop_ws) return "[Error] Laptop offline";

    pending_command_id = ++next_command_id;
    command_pending = true;
    laptop_reply.clear();

    json request = {
        {"id", pending_command_id},
        {"command", command}
    };
    if (!laptop_ws->send(request.dump())) {
        command_pending = false;
        return "[Error] Could not send command to laptop";
    }

    bool received = laptop_reply_ready.wait_for(
        lock, chrono::seconds(60), [] { return !command_pending; });
    if (!received) {
        command_pending = false;
        return "[Error] Laptop command timed out";
    }
    if (reply_command_id != pending_command_id) {
        return "[Error] Laptop reply did not match the command";
    }
    return laptop_reply;
}

bool SendToOllama() {
    json req = {
        {"model", OLLAMA_MODEL},
        {"stream", false},
        {"tools", tools},
        {"messages", history}
    };

    httplib::Client cli(OLLAMA_HOST);
    httplib::Result res = cli.Post("/api/chat", req.dump(), "application/json");
    if (!res || res->status != 200) {
        cerr << "Ollama request failed" << endl;
        if (res) cerr << res->body << endl;
        return false;
    }

    json msg;
    try {
        msg = json::parse(res->body)["message"];
    } catch (const json::exception& e) {
        cerr << "Invalid Ollama response: " << e.what() << endl;
        return false;
    }
    if (!msg.is_object()) {
        cerr << "Invalid Ollama message" << endl;
        return false;
    }

    vector<pair<string, json>> tool_calls;
    if (msg.contains("tool_calls") && !msg["tool_calls"].empty()) {
        if (!msg["tool_calls"].is_array()) {
            cerr << "Invalid tool calls from Ollama" << endl;
            return false;
        }

        for (size_t i = 0; i < msg["tool_calls"].size(); i++) {
            const json& call = msg["tool_calls"][i];
            if (!call.contains("function") || !call["function"].is_object() ||
                !call["function"].contains("name") ||
                !call["function"]["name"].is_string() ||
                !call["function"].contains("arguments")) {
                cerr << "Invalid tool call from Ollama" << endl;
                return false;
            }

            string name = call["function"]["name"];
            json args = call["function"]["arguments"];
            if (args.is_string()) {
                try {
                    args = json::parse(args.get<string>());
                } catch (const json::exception& e) {
                    cerr << "Invalid tool arguments: " << e.what() << endl;
                    return false;
                }
            }
            if (!args.is_object()) {
                cerr << "Tool arguments must be a JSON object" << endl;
                return false;
            }

            tool_calls.emplace_back(name, move(args));
        }

        history.push_back(msg);
        for (size_t i = 0; i < tool_calls.size(); i++) {
            const string& name = tool_calls[i].first;
            const json& args = tool_calls[i].second;
            string out = runTool(name, args);
            history.push_back({
                {"role", "tool"},
                {"tool_name", name},
                {"content", out}
            });
        }
        return true;
    }

    history.push_back(msg);
    return false;
}


// Отправка файла в Whisper
string sendToWhisper(const string& filepath) {
    ifstream file(filepath, ios::binary);
    if (!file.is_open()) {
        cerr << "Can't open audio file for Whisper" << endl;
        return "";
    }

    stringstream audio;
    audio << file.rdbuf();
    httplib::Client cli(WHISPER_HOST);
    cli.set_read_timeout(120, 0);
    httplib::UploadFormDataItems form = {
        {"file", audio.str(), "audio.wav", "audio/wav"}
    };
    httplib::Result res = cli.Post("/v1/audio/transcriptions", form);
    if (!res || res->status != 200) {
        cerr << "Whisper request failed";
        if (res) cerr << " (" << res->status << "): " << res->body;
        cerr << endl;
        return "";
    }

    try {
        json response = json::parse(res->body);
        if (response.is_object() && response.contains("text") &&
            response["text"].is_string()) {
            return response["text"];
        }
    } catch (const json::exception& e) {
        cerr << "Invalid Whisper response: " << e.what() << endl;
    }
    return "";
}

// Генерация аудио через Piper (возвращает сырые байты WAV)
string generateAudio(const string& text) {
    ofstream("/tmp/say.txt") << text;
    int result = system("./piper/piper -m ./piper/ru.onnx -f /tmp/answer.wav < /tmp/say.txt 2>/dev/null");
    if (result != 0) {
        cerr << "Piper failed to generate audio" << endl;
        return "";
    }
    
    ifstream f("/tmp/answer.wav", ios::binary);
    stringstream ss; ss << f.rdbuf();
    return ss.str();
}