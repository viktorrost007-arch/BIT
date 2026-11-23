#include "server_headers.h"

string OLLAMA_HOST = "http://localhost:11434";
string OLLAMA_MODEL = "qwen2.5:7b";
string WHISPER_HOST = "http://localhost:9000";
string BIT_WS_TOKEN;
int SERVER_PORT = 8080;
vector<json> history;
json tools;

int main() {
    if (getenv("OLLAMA_HOST")) OLLAMA_HOST = getenv("OLLAMA_HOST");
    if (getenv("OLLAMA_MODEL")) OLLAMA_MODEL = getenv("OLLAMA_MODEL");
    if (getenv("WHISPER_HOST")) WHISPER_HOST = getenv("WHISPER_HOST");
    if (getenv("BIT_WS_TOKEN")) BIT_WS_TOKEN = getenv("BIT_WS_TOKEN");

    if (getenv("SERVER_PORT")) {
        try {
            string portValue = getenv("SERVER_PORT");
            size_t parsedLength = 0;
            int port = stoi(portValue, &parsedLength);
            if (parsedLength != portValue.size() || port < 1 || port > 65535) {
                cerr << "SERVER_PORT must be a number from 1 to 65535" << endl;
                return 1;
            }
            SERVER_PORT = port;
        } catch (const exception& e) {
            cerr << "Invalid SERVER_PORT: " << e.what() << endl;
            return 1;
        }
    }

    if (BIT_WS_TOKEN.size() < 32) {
        cerr << "BIT_WS_TOKEN must contain at least 32 characters" << endl;
        return 1;
    }

    ifstream f("tools.json");
    if (!f.is_open()) {
        cerr << "Can't open tools.json" << endl;
        return 1;
    }

    try {
        f >> tools;
    } catch (const json::exception& e) {
        cerr << "Can't read tools.json: " << e.what() << endl;
        return 1;
    }
    if (!tools.is_array()) {
        cerr << "tools.json must contain a JSON array" << endl;
        return 1;
    }

    return start_websocket_server() ? 0 : 1;
}