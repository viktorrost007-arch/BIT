#include "server_headers.h"
#include <sys/wait.h>

string executeCommand(const string& cmd) {
    FILE* p = popen((cmd + " 2>&1").c_str(), "r");
    if (!p) return "[popen failed]";
    string out; char buf[4096];
    while (fgets(buf, sizeof(buf), p)) out += buf;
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

string runTool(const string& name, const json& args) {
    if (name == "run_shell_on_laptop") {
        return call_laptop(args["command"]);
    }
    if (name == "run_shell") {
        return executeCommand(args["command"]);
    }
    return "unknown tool: " + name;
}