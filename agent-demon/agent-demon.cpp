#include <iostream>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <sys/wait.h>
#include "httplib.h"
#include "json.hpp"

using namespace std;
using json = nlohmann::json;
map <string,string> settings;

bool readSettings() {
    string line, key;
    ifstream file("../settings.txt");
    if (!file.is_open()) file.open("settings.txt");
    if (!file.is_open()) return false;

    while (getline(file, line)) {
        if (line.empty() || line[0] == '*')
            continue;
        if (line[0] == '#') {
            key = line.substr(1);
            continue;
        }
        settings[key] = line;
    }
    return true;
}

string executeCommand(const string& cmd) {
    FILE* p = popen((cmd + " 2>&1").c_str(), "r");
    if (!p) return "[Error] Could not start command";

    string out;
    char buf[4096];
    size_t count;
    while ((count = fread(buf, 1, sizeof(buf), p)) > 0) {
        out.append(buf, count);
    }
    int status = pclose(p);
    if (out.empty()) out = "[no output]";
    if (status == -1) {
        out += "\n[Error] Could not read command exit status";
    } else if (WIFEXITED(status) && WEXITSTATUS(status) != 0) {
        out += "\n[exit code: " + to_string(WEXITSTATUS(status)) + "]";
    } else if (WIFSIGNALED(status)) {
        out += "\n[terminated by signal: " + to_string(WTERMSIG(status)) + "]";
    }
    if (out.size() > 4000) out = out.substr(0, 4000) + "\n...(truncated)";
    return out;
}

int main() {
    if (!readSettings()) {
        cerr << "Can't read settings.txt" << endl;
        return 1;
    }

    string token = getenv("BIT_WS_TOKEN") ? getenv("BIT_WS_TOKEN") : "";
    if (token.empty()) {
        cerr << "Set BIT_WS_TOKEN before starting the agent" << endl;
        return 1;
    }
    if (settings["server_address"].empty()) {
        cerr << "Set server_address in settings.txt" << endl;
        return 1;
    }

    httplib::Headers headers = {
        {"Authorization", "Bearer " + token}
    };
    httplib::ws::WebSocketClient ws(settings["server_address"], headers);
    auto connected = ws.connect();
    if (!connected) {
        cerr << "Can't connect to the server: " << httplib::to_string(connected.error()) << endl;
        return 1;
    }

    string msg;
    int message_type;
    while ((message_type = ws.read(msg)) != httplib::ws::Fail) {
        if (message_type != httplib::ws::Text) continue;

        try {
            json request = json::parse(msg);
            if (!request.is_object() || !request.contains("id") ||
                !request["id"].is_number_integer() ||
                !request.contains("command") ||
                !request["command"].is_string()) {
                cerr << "Invalid command from server" << endl;
                continue;
            }

            string output = executeCommand(request["command"]);
            json response = {
                {"id", request["id"]},
                {"output", output}
            };
            if (!ws.send(response.dump())) {
                cerr << "Can't send command result to server" << endl;
                return 1;
            }
        } catch (const json::exception& e) {
            cerr << "Invalid server message: " << e.what() << endl;
        }
    }
    cerr << "Disconnected from the server" << endl;
    return 1;
}