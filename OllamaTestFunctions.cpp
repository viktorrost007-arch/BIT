#include "OllamaTestHeaders.h"
#include <cerrno>
#include <csignal>
#include <sys/wait.h>

using namespace std;
using json = nlohmann::json;

string uinput;
string uianswer;
string piper_command ="";


bool sound_enabled = true;
bool recording = false;
bool is_thinking = false;
bool textgreeting2_enabled = false;
bool allowcommand = false;


string greeting = R"(
██████╗ ██╗████████╗
██╔══██╗██║╚══██╔══╝
██████╔╝██║   ██║
██╔══██╗██║   ██║
██████╔╝██║   ██║  v.1.beta
╚═════╝ ╚═╝   ╚═╝

)";

string greeting2 =
    "\n* WELCOME TO THE BETA VERSION OF BIT, PLEASE FOLLOW INSTRUCTIONS BELOW.\n\n"
    "* FOR EXIT PLEASE USE \033[33m/exit\033[0m COMMAND INSTEAD OF Ctrl+C, THIS WILL HELP KEEP YOUR BIT STABLE\n"
    "* FOR SETUP PLEASE USE \033[33m/setup\033[0m COMMAND.\n"
    "* FOR RESETING LOCAL SETTINGS PLEASE USE \033[33m/reset\033[0m COMMAND, THIS WILL START SETUP AGAIN.\n"
    "* UPDATE WITH \033[33m/update\033[0m . THIS WILL RUN update.sh .\n"
    "* UPDATE FROM LAST COMMIT WITH \033[33m/update-from-repo\033[0m . THIS WILL RUN update-from-repo.sh . This version is not production ready, I dont recommend to do this.\n"
    "* ALLOW EXECUTING COMMANDS WITHOUT ASKING WITH \033[33m/allow\033[0m, DISALLOW WITH \033[33m/disallow\033[0m.\n"
    "* PRESS ENTER TO START RECORDING, PRESS ENTER AGAIN TO STOP RECORDING AND SEND AUDIO TO BIT.\n"
    "* TO TOGGLE THE SOUND PLEASE USE \033[33m/sound-on OR /sound-off\033[0m.\n"
    "* FOR HELP PLEASE USE \033[33m/help\033[0m COMMAND.\n";

string greeting3 = "* FOR HELP PLEASE USE \033[33m/help\033[0m COMMAND.\n";

map<string, string> colors = {
    {"RED", "\033[31m"},
    {"GREEN", "\033[32m"},
    {"YELLOW", "\033[33m"},
    {"BLUE", "\033[34m"},
    {"RESET", "\033[0m"}};

// colors.insert({"RED", "\033[31m"}); или emplace НО ТОЛЬКО ВНУТРИ ФУНКЦИЙ!

string textgreeting;


vector<json> history;
// request headers
json tools;

// string source = "192.168.20.4:11434";

string syspromptfile = "prompt.txt";
string sysprompt = readSysPrompt(syspromptfile);
string filepath = "test.wav";

map<string, string> settings;



// bool updateAvailable() {
//     httplib::Client cli("https://raw.githubusercontent.com");
//     cli.set_read_timeout(10, 0);
//     auto res = cli.Get("/bit-llm/bit/main/VERSION.txt");
//     if (!res || res->status != 200) {
//         cerr << "Failed to check for updates\n";
//         return false;
//     }
//     string latestVersion = res->body;
//     return latestVersion != VERSION;
// }

void update()
{
    cout << "Start updating." << endl;
    system("clear");
    cout << "Updating..." << endl;
    int result = system("bash ./update.sh");
    if (result != 0) {
        cerr << "Update failed. BIT was not restarted." << endl;
        return;
    }
    myexit();
}

void myexit()
{
    stopRec();
    recording = false;
    uinput = "";
    cout << colors["RED"] << "Exiting." << colors["RESET"] << endl;
    remove(filepath.c_str());
    cout << ".";
    cout << "Done." << endl;
    cout << "Goodbye!" << endl;
    say("Meet you later");
    remove("/tmp/say.txt");
    remove("/tmp/answer.wav");
    system("clear");
    std::exit(0);
}

void reset()
{   
    uinput = "";
    cout << colors["RED"] << "DO YOU REALLY WANT TO DELTE ALL YOUR PERSONAL SETTINGS?" << colors["YELLOW"] << " (y/n) " << colors["RESET"] << endl;
    string tmp;
    cin >> tmp;
    if (tmp == "y" || tmp == "Y")
    {
        cout << endl
             << "Reseting local settings";
        system("clear");
        remove("settings.txt");
        cout << ".";
        remove("prompt.txt");
        remove("log.txt");
        cout << "." << endl;
        setup();
        cout<< "Setup finished!"<< endl;
        myexit();
        return;
    }
    else
    {
        cout << "Reset canceled." << endl;
    }
}


void checkfirst_time()
{
    ifstream file("settings.txt");
    if (!file.is_open()){
        setup();
    }
}

void initialise() {
    if (settings["server_in_use"] == "true") {
        sound_enabled = false;
    }
}

//писать было немного лень вручную. нейронке пример показал и она дописала (просто в 3 часа ночи голова занята не этим)

void checkProperties() {
    cout << colors["YELLOW"] << "Checking system properties..." << colors["RESET"] << endl;
    bool critical_error = false;

    // 1. Проверка утилит (используем command -v, он надежнее which)
    if (system("command -v curl >/dev/null 2>&1") != 0) {
        cerr << colors["RED"] << "[-] curl is missing. API requests will fail. (sudo apt install curl)" << colors["RESET"] << endl;
        critical_error = true;
    }
    if (system("command -v arecord >/dev/null 2>&1") != 0) {
        cerr << colors["RED"] << "[-] arecord is missing. Voice input disabled. (sudo apt install alsa-utils)" << colors["RESET"] << endl;
    }
    if (system("command -v aplay >/dev/null 2>&1") != 0) {
        cerr << colors["RED"] << "[-] aplay is missing. Audio playback disabled. (sudo apt install alsa-utils)" << colors["RESET"] << endl;
    }

    // 2. Проверка Piper (локальный)
    ifstream piper_check("./piper/piper");
    if (!piper_check.is_open()) {
        cout << colors["YELLOW"] << "[!] Piper TTS not found in ./piper/. Will use espeak-ng instead." << colors["RESET"] << endl;
        if (system("command -v espeak-ng >/dev/null 2>&1") != 0) {
            cerr << colors["RED"] << "[-] espeak-ng is missing too. BIT will be silent!" << colors["RESET"] << endl;
        }
    }

    // 3. Проверка критических файлов
    ifstream file1("tools.json");
    if (!file1.is_open()) {
        cerr << colors["RED"] << "[-] CRITICAL: tools.json is missing! BIT cannot run without it." << colors["RESET"] << endl;
        critical_error = true;
    } else {
        try {
            file1 >> tools;
            if (!tools.is_array()) {
                cerr << colors["RED"] << "[-] CRITICAL: tools.json must contain a JSON array." << colors["RESET"] << endl;
                critical_error = true;
            }
        } catch (const json::parse_error& e) {
            cerr << colors["RED"] << "[-] CRITICAL: tools.json is invalid: "
                 << e.what() << colors["RESET"] << endl;
            critical_error = true;
        }
    }

    ifstream file2("prompt.txt");
    if (!file2.is_open()) {
        cout << colors["YELLOW"] << "[!] prompt.txt is missing. BIT will work without a system prompt." << colors["RESET"] << endl;
    }

    // Если не хватает критических файлов — выходим
    if (critical_error) {
        cout << colors["RED"] << "Please restore the missing files or download them from GitHub." << colors["RESET"] << endl;
        exit(1);
    }
}





void setup()
{   
    uinput = "";
    map<string, string> first_time_settings;

    textgreeting = "Hi, I am BIT, nice to meet you here! Please fill the settings and we can start! ";

    cout << colors["GREEN"] << "Hi, I am BIT, nice to meet you here! Please fill out the settings and we can start! " << colors["RESET"] << endl;
    cout << "You can change them every time you want in settings.txt" << endl;
    cout << "Please write your system-prompt in prompt.txt" << endl
         << endl;

    // ofstream("/tmp/say.txt") << textgreeting;
    // system("espeak-ng -v en -f /tmp/say.txt");

    cout << "Please choose your language" << colors["YELLOW"] << "(EN,RU,DE)" << colors["RESET"] << endl;
    cin >> first_time_settings["language"];
    if(first_time_settings["language"] == "RU") {
        setup_RU();
        return;
    }
    if(first_time_settings["language"] == "DE") {
        setup_DE(); 
        return;
    }
     cout << "Are you using our server? (" << colors["YELLOW"] << "(true/false)" << colors["RESET"] << endl;
     cin >> first_time_settings["server_in_use"];
    if (first_time_settings["server_in_use"]== "true"){
        cout << "Please type the server WebSocket address"
             << colors["YELLOW"] << " (for example ws://192.168.20.4:8080/laptop)"
             << colors["RESET"] << endl;
        cin >> first_time_settings["server_address"];
    }

    while (true) {
        cout << "Which LLM do you use? (" << colors["YELLOW"] << "ollama"
             << colors["RESET"] << " or " << colors["YELLOW"] << "openai"
             << colors["RESET"] << ")" << endl;
        cin >> first_time_settings["llm_type"];
        if (first_time_settings["llm_type"] == "ollama" ||
            first_time_settings["llm_type"] == "openai") break;
        cout << "Please enter ollama or openai." << endl;
    }

    if (first_time_settings["llm_type"] == "openai")
    {
        cout << endl
             << "Where do I have to search your OpenAI? (for example https://api.openai.com  (WITHOUT /v1/chat/completions !))" << endl;
        cin >> first_time_settings["openai_address"];

        cout << endl
             << "Which LLM model do you use in OpenAI? (for example gpt-4o, gpt-4o-mini, gpt-4, gpt-3.5-turbo)" << endl;
        cin >> first_time_settings["openai_model"];

        cout << endl
             << "Please enter your OpenAI API key (for example sk-xxxxxxxxxxxxxxxxxxxxxx)" << endl;
        cin >> first_time_settings["llm_key"];
    }

    if (first_time_settings["llm_type"] == "ollama")
    {
        cout << endl
             << "Where is your Ollama server? (for example http://192.168.20.4:11434)" << endl;
        cin >> first_time_settings["ollama_address"];
        cout << endl
             << "Which LLM model do you use in Ollama? (for example qwen2.5:7b)" << endl;
        cin >> first_time_settings["ollama_model"];
    }

    cout << endl
         << "Where do I have to search your Whisper server? (for example http://192.168.20.4:10300/v1/audio/transcriptions)" << endl;
    cin >> first_time_settings["whisper_address"];

    cout << "Is this your first time using BIT? (y/n)" << endl;
    string answer;
    cin >> answer;
    if (answer == "y" || answer == "Y")
        textgreeting2_enabled = true;
    else
        textgreeting2_enabled = false;

    cin.ignore(); // сбросил остающийся \n
    cout << endl
         << "Which greeeting do you want to set for me? (I will say it every time you will start me)" << endl;
    getline(cin, first_time_settings["greeting"]);

    ofstream file("settings.txt");
    file << "*WELCOME IN THE BETA VERSION OF THE SETTINGS-FILE, PLEASE FOLLOW INSTRUCTIONS BELOW.\n";
    file << "*please dont use any whitespaces as the first or last symbol of the line,\n";
    file << "*please also don't change the values after hashtags.\n";
    file << "*comments are marked with * at the beginning of the line, you can add there whatever you want\n\n";


    
    file << "#piper_model_path_ru\n./piper/ru.onnx\n\n";
    file << "#piper_model_path_de\n./piper/de.onnx\n\n";
    file << "#piper_model_path_en\n./piper/en.onnx\n\n";
    
    for (auto &[key, value] : first_time_settings)
    {
        file << "#" << key << "\n"
             << value << "\n\n";
    }
    // if(first_time_settings["language"]== "RU")
    // file << "#piper_model \n " << first_time_settings["piper_model_path_ru"] << "\n\n";

    // if(first_time_settings["language"]== "DE")
    // file << "#piper_model \n " << first_time_settings["piper_model_path_de"] << "\n\n";

    // if(first_time_settings["language"]== "EN")
    // file << "#piper_model \n " << first_time_settings["piper_model_path_en"] << "\n\n";
    
}

pid_t recorder_pid = -1;

bool startRec()
{
    recorder_pid = fork();
    if (recorder_pid == 0) {
        execlp("arecord", "arecord", "-q", "-f", "S16_LE", "-r", "16000",
               "-c", "1", "-t", "wav", filepath.c_str(), static_cast<char*>(nullptr));
        perror("arecord");
        _exit(127);
    }
    if (recorder_pid == -1) {
        perror("fork");
        return false;
    }
    return true;
}

void stopRec()
{
    if (recorder_pid == -1) return;
    if (kill(recorder_pid, SIGINT) == -1 && errno != ESRCH) perror("kill arecord");
    int status;
    while (waitpid(recorder_pid, &status, 0) == -1 && errno == EINTR) {}
    recorder_pid = -1;
}
string getSay(const string& input) {
    size_t a = input.find("<say>");
    size_t b = input.find("</say>");
    if (a == string::npos || b == string::npos || b < a + 5) return input;
    return input.substr(a + 5, b - a - 5);

 }

// helper: split text into sentences by . ! ? and newlines
vector<string> splitSentences(const string& text) {
    vector<string> result;
    string current;
    for (size_t i = 0; i < text.size(); i++) {
        char c = text[i];
        current += c;
        // end of sentence: . or ! or ? followed by space/end, or newline
        bool is_end = (c == '.' || c == '!' || c == '?' || c == '\n');
        bool next_space = (i + 1 >= text.size() || text[i+1] == ' ' || text[i+1] == '\n');
        if (is_end && next_space && current.size() > 1) {
            // trim leading spaces
            size_t start = current.find_first_not_of(" \n");
            if (start != string::npos) {
                string trimmed = current.substr(start);
                if (!trimmed.empty()) result.push_back(trimmed);
            }
            current.clear();
        }
    }
    // leftover
    if (!current.empty()) {
        size_t start = current.find_first_not_of(" \n");
        if (start != string::npos) result.push_back(current.substr(start));
    }
    return result;
}

void say(const string& soutput){

    if(sound_enabled){

    string text_to_say = getSay(soutput);
    if (piper_command.empty()) return;

    // split into sentences and speak each one as ready
    vector<string> sentences = splitSentences(text_to_say);
    for (const string& sent : sentences) {
        if (sent.empty()) continue;
        ofstream("/tmp/say.txt") << sent;
        if (system(piper_command.c_str()) != 0) {
            cerr << "Text-to-speech failed" << endl;
        }
    }
    } 
    
}



void handleInput()
{
    while (getline(cin, uinput))
    {

       
 
        if (uinput == "/exit")
            myexit();
        if (uinput == "/setup"){
            setup();
            readSettings();
            initialise();
        }
        if (uinput == "/reset"){
            reset();
            uinput = "";
            continue;
        }
        if (uinput == "/update")
            update();
        if (uinput == "/allow")
        {
            allowcommand = true;
            cout << colors["YELLOW"] << "All commands are allowed now" << colors["RESET"] << endl;
            uinput = "";
            continue;
            // uinput = "go on you are allowed to do all commands without asking, dont forget to explain what you did when you are done and be carefull with users system. ";
        }
        if (uinput == "/disallow")
        {
            allowcommand = false;
            cout << colors["GREEN"] << "All commands are disallowed now, BIT will ask you to execute them" << colors["RESET"] << endl;
            uinput = "";
            continue;
            // uinput = "executing commands without asking is not allowed now, please ask the user for allowing it, explain why you need it";
        }
        if (uinput == "/update-from-repo")
        {
            uinput = "";
            int result = system("bash ./update-from-repo.sh");
            if (result != 0) {
                cerr << "Update failed. BIT was not restarted." << endl;
                continue;
            }
            myexit();
            continue;
        }
        if (uinput == "/help")
        {
            cout << colors["YELLOW"] << "Available commands:\n"
                 << colors["YELLOW"] << "/exit" << colors["RESET"] << " - exit the program\n"
                 << colors["YELLOW"] << "/setup" << colors["RESET"] << " - run setup again\n"
                 << colors["YELLOW"] << "/reset" << colors["RESET"] << " - reset local settings and run setup again\n"
                 << colors["YELLOW"] << "/update" << colors["RESET"] << " - update the program from the release\n"
                 << colors["YELLOW"] << "/update-from-repo" << colors["RESET"] << " - update from the last commit (I don't recommend this for non developer\n"
                 << colors["YELLOW"] << "/allow" << colors["RESET"] << " - allow executing commands without asking\n"
                 << colors["YELLOW"] << "/disallow" << colors["RESET"] << " - disallow executing commands without asking\n"
                 << colors["YELLOW"] << "/help" << colors["RESET"] << " - show this help message\n" << colors["RESET"] << endl;
            cout << colors["YELLOW"] << "/sound-on (/sound-off)" << colors["RESET"] << " - toggle sound" << colors["RESET"] << endl;
            uinput = "";
            continue;
        }
        if (uinput == "/sound-on"){
            sound_enabled = true;
            uinput = "";
            continue;
        }

         if (uinput == "/sound-off"){
            sound_enabled = false;
            uinput = "";
            continue;
        }

        if (uinput.empty())
        {
            if (!recording)
            {
                if (!startRec()) continue;
                recording = true;
                cout << "rec...\n";
                continue; // ← выходим, ничего больше не делаем
            }





            else
            {
                stopRec();
                // cout << "\r               " << flush << endl << endl;
                recording = false;

                string recognized_text = SendToWhisper();
                cout << "you> " << recognized_text << "\n";
                if (recognized_text.empty())
                    continue;

                history.push_back({{"role", "user"}, {"content", recognized_text}});
                tcflush(STDIN_FILENO, TCIFLUSH);
                is_thinking = true;
                while (SendToOllama() && !checkUserInput())
                {
                }
                is_thinking = false;
            }
        }
        else
        {
            history.push_back({{"role", "user"}, {"content", uinput}});
            tcflush(STDIN_FILENO, TCIFLUSH);
            is_thinking = true;
            while (SendToOllama())
            {

                if (checkUserInput())
                {
                    cout << colors["RED"] << "[Interrupted by User]" << colors["RESET"] << "\n";
                    // uianswer = "";
                    break;
                }
            }
            is_thinking = false;
        }

        // cout << "BIT> \"" <<uianswer << """" << "\"\n";
        cout << colors["BLUE"] << "BIT>  " << colors["RESET"] << uianswer << endl;

        // speak sentence by sentence, each one starts as soon as it is ready
        if (sound_enabled)
        {
            string text_to_say = getSay(uianswer);
            vector<string> sentences = splitSentences(text_to_say);
            is_thinking = true; // allow interrupting while speaking
            for (size_t i = 0; i < sentences.size(); i++)
            {
                // check if user pressed a key -> interrupt speaking
                if (i > 0 && checkUserInput())
                {
                    cout << colors["RED"] << "[Interrupted by User]" << colors["RESET"] << "\n";
                    break;
                }
                if (piper_command.empty()) break;
                ofstream("/tmp/say.txt") << sentences[i];
                if (system(piper_command.c_str()) != 0)
                {
                    cerr << "Text-to-speech failed" << endl;
                }
            }
            is_thinking = false;
        }
    }
}

bool checkUserInput()
{
    if (!is_thinking)
        return false;
    fd_set readfds;
    struct timeval timeout;

    FD_ZERO(&readfds);
    FD_SET(STDIN_FILENO, &readfds); // Следим за клавиатурой (дескриптор 0)

    // Ставим таймаут 0 секунд 0 микросекунд (проверить прямо сейчас, не ждать)
    timeout.tv_sec = 0;
    timeout.tv_usec = 0;

    // select возвращает > 0, если в буфере есть данные
    int result = select(STDIN_FILENO + 1, &readfds, NULL, NULL, &timeout);

    if (result > 0)
    {
        tcflush(STDIN_FILENO, TCIFLUSH);
        return true; // Пользователь что-то нажал!
    }
    return false; // Ввод пуст
}

//////sysprompt

string readSysPrompt(const string &syspromptfile)
{
    ifstream file(syspromptfile);

    if (!file.is_open())
    {
        std::cerr << colors["RED"] << "CAN'T OPEN" << syspromptfile << colors["RESET"] << endl;
    }

    stringstream buffer;
    buffer << file.rdbuf();
    return buffer.str();
}










//Created using an LLM

void trimHistory() {
    const int MAX_MESSAGES = 15; // Максимум сообщений (без учета системного)

    // Пока история больше лимита (учитывая, что history[0] - это system)
    while (history.size() > MAX_MESSAGES + 1) {
        // Нам нужно найти первое сообщение с ролью "user" после system
        // и удалить его вместе со всеми ответами ассистента и вызовами инструментов, 
        // которые идут ДО следующего "user".
        
        int user_index = -1;
        for (size_t i = 1; i < history.size(); i++) {
            if (history[i]["role"] == "user") {
                user_index = i;
                break;
            }
        }

        // Если нашли user (а он должен быть), удаляем его и всё, что идет за ним, 
        // до следующего user
        if (user_index != -1) {
            int next_user_index = -1;
            for (size_t i = user_index + 1; i < history.size(); i++) {
                if (history[i]["role"] == "user") {
                    next_user_index = i;
                    break;
                }
            }

            // Если следующий user найден, удаляем блок от текущего user до следующего user
            if (next_user_index != -1) {
                history.erase(history.begin() + user_index, history.begin() + next_user_index);
            } else {
                // Если следующего user нет (мы в конце диалога), 
                // оставляем последний блок, чтобы не убить текущий контекст
                break; 
            }
        } else {
            break; // Если user'ов нет, что-то пошло не так, выходим
        }
    }
}











////send function

bool SendToOllama(){

    trimHistory();
    uianswer = "[BIT error] The LLM request did not complete.";

    bool isOllama = (settings["llm_type"] == "ollama");
    if (!isOllama && settings["llm_type"] != "openai") {
        cerr << "Unknown llm_type in settings.txt" << endl;
        return false;
    }

    httplib::Result res;

    string host = isOllama ? settings["ollama_address"] : settings["openai_address"];
    string path = isOllama ? "/api/chat" : "/v1/chat/completions";
    string model = isOllama ? settings["ollama_model"] : settings["openai_model"];

    string toolout = "";

    json request = {
        {"model", model},
        {"stream", false},
        {"tools", tools},
        {"messages", history}};


    try {
        httplib::Client cli(host);
        cli.set_read_timeout(60, 0);
        if (!isOllama) cli.set_bearer_token_auth(settings["llm_key"]);
        res = cli.Post(path, request.dump(), "application/json");
    } catch (const std::exception& e) {
        cerr << "LLM connection error: " << e.what() << endl;
        return false;
    }

    cout << " \r               " << flush;

    if (!res)
    {
        cerr << "LLM HTTP request failed\n";
        return false;
    }

    if (res->status != 200)
    {
        cerr << colors["RED"] << "LLM error " << res->status << ": " << res->body << "\n"
             << colors["RESET"];
        return false;
    }

    if (res->body.empty())
    {
        cerr << "empty body\n";
        return false;
    }



    json msg;
   

    try {
        json response = json::parse(res->body);
        if (isOllama) {
            msg = response.at("message");
        } else {
            msg = response.at("choices").at(0).at("message");
        }
        if (!msg.is_object()) {
            cerr << "LLM response message is not an object" << endl;
            return false;
        }
    } catch (const json::exception& e) {
        cerr << colors["RED"] << "JSON Parse Error: " << e.what() << "\n" << colors["RESET"];
        return false;
    }
    
    
    history.push_back(msg);

    if (msg.contains("tool_calls") && !msg["tool_calls"].empty()){

       

        for (auto &call : msg["tool_calls"])
        {
            string call_id = call.value("id", "");
            if (!call.is_object() || !call.contains("function") ||
                !call["function"].is_object() ||
                !call["function"].contains("name") ||
                !call["function"]["name"].is_string() ||
                !call["function"].contains("arguments")) {
                cerr << "Invalid tool call from LLM" << endl;
                continue;
            }

            string name = call["function"]["name"];
            json args = call["function"]["arguments"];
            if (args.is_string()) {
                try {
                    args = json::parse(args.get<string>());
                } catch (const json::exception& e) {
                    cerr << "Invalid tool arguments: " << e.what() << endl;
                    continue;
                }
            }
            if (!args.is_object()) {
                cerr << "Tool arguments must be a JSON object" << endl;
                continue;
            }

            cout << colors["BLUE"] << "> TOOL" << " " << name << colors["RESET"] << endl;
            cout << "> " << args << endl;

            if (!allowcommand)
            {
                cout << endl
                     << colors["YELLOW"] << "ALLOW THIS COMMAND? (y/n) " << colors["RESET"] << endl;
                string answer;
                getline(cin, answer);
                if (answer != "y" && answer != "Y")
                {
                    cout << "Command not allowed, skipping..." << endl;
                    toolout = "This command is not allowed by user, please ask him to accept or first try another solution and give feedback.";
                    history.push_back({ {"role", "tool"},
                                        {"tool_name", name},
                                        {"tool_call_id", call_id},
                                        {"content", toolout + "\n\n[SYSTEM REMINDER: You MUST wrap your verbal response to the user in <say>...</say> tags. DO NOT read the command output aloud!]"}
                                    });


                    continue;
                }
            }

            toolout = runTool(name, args);
            // cout<< name << ">> "<< args;
            history.push_back({{"role", "tool"},
                               {"tool_name", name},
                               {"tool_call_id", call_id},
                               {"content", toolout + "\n\n[SYSTEM REMINDER: You MUST wrap your verbal response to the user in <say>...</say> tags. DO NOT read the command output aloud!]"}});
            cout << "> TOOL" << " " << name << endl;
            cout << "> " << args << endl;

            ofstream log("log.txt", ios::app);
            time_t now = time(0);
            log << "TIME: " << ctime(&now);
            log << "TOOL: " << name << "\n";
            log << "ARGS: " << args.dump(2) << "\n";
            log << "OUT:  " << toolout << "\n\n";

            // log.close();

        } // for
        return true;

    } // message contains

    if (!msg.contains("content") || !msg["content"].is_string()) {
        cerr << "LLM response has no text content" << endl;
        return false;
    }
    uianswer = msg["content"];

    return false;
}

string SendToWhisper()
{
    string address = settings["whisper_address"];
    size_t scheme_end = address.find("://");
    if (scheme_end == string::npos) {
        cerr << colors["RED"] << "Whisper address must start with http:// or https://"
             << colors["RESET"] << endl;
        return "";
    }

    size_t path_start = address.find('/', scheme_end + 3);
    string host = path_start == string::npos ? address : address.substr(0, path_start);
    string path = path_start == string::npos
                      ? "/v1/audio/transcriptions"
                      : address.substr(path_start);

    ifstream audio_file(filepath, ios::binary);
    if (!audio_file.is_open()) {
        cerr << colors["RED"] << "Can't open recording: " << filepath
             << colors["RESET"] << endl;
        return "";
    }

    try {
        stringstream audio;
        audio << audio_file.rdbuf();
        httplib::Client cli(host);
        cli.set_read_timeout(120, 0);
        httplib::UploadFormDataItems form = {
            {"file", audio.str(), "audio.wav", "audio/wav"}
        };
        auto response = cli.Post(path, form);
        if (!response || response->status != 200) {
            cerr << colors["RED"] << "Whisper request failed";
            if (response) cerr << " (" << response->status << "): " << response->body;
            cerr << colors["RESET"] << endl;
            return "";
        }

        json result = json::parse(response->body);
        if (result.is_object() && result.contains("text") &&
            result["text"].is_string()) {
            return result["text"];
        }
        cerr << "Whisper response has no text field" << endl;
    } catch (const json::exception& e) {
        cerr << colors["RED"] << "Invalid Whisper response: " << e.what()
             << colors["RESET"] << endl;
    } catch (const std::exception& e) {
        cerr << colors["RED"] << "Whisper request failed: " << e.what()
             << colors["RESET"] << endl;
    }
    return "";
}





void readSettings()
{

    string line, key;
    settings.clear();
    piper_command.clear();
    ifstream file("settings.txt");
    if (!file.is_open())
    {
        std::cerr << "CAN'T OPEN settings.txt" << endl;
        cout << "There are some sources missing. Start auto-healing?" << endl;
        cout << "Sorry, auto-healing not suppoorted in this version, please enter setup or create file settings.txt at yourself" << endl;
        cout << "Enter setup? y for yes, n for no" << endl;
        string i;
        cin >> i;
        if (i == "y" || i == "Y")
            setup();
        else
        {
            cout << "You can create settings.txt at yourself, please follow the instructions in the file." << endl;
            cout << "Please also create prompt.txt for your system-prompt." << endl;
            cout << "Exiting..." << endl;
            system("clear");
            exit(1);
        }

        return;
    }
    while (getline(file, line)){
        if (line.empty() || line[0] == '*')
            continue; // skip empty lines
        if (line[0] == '#')
        {
            key = line.substr(1);
            continue;
        }
        settings[key] = line;
    }
    string model_path;
    string speech_language;
    if (settings["language"] == "RU") {
        model_path = settings["piper_model_path_ru"];
        speech_language = "ru";
    } else if (settings["language"] == "DE") {
        model_path = settings["piper_model_path_de"];
        speech_language = "de";
    } else if (settings["language"] == "EN") {
        model_path = settings["piper_model_path_en"];
        speech_language = "en";
    }

    if (speech_language.empty()) {
        cerr << "Unknown language in settings.txt" << endl;
        return;
    }

    ifstream piper("./piper/piper");
    ifstream model(model_path);
    if (piper.is_open() && model.is_open() &&
        system("command -v aplay >/dev/null 2>&1") == 0) {
        piper_command = "./piper/piper -m " + model_path +
                        " -f /tmp/answer.wav < /tmp/say.txt 2>/dev/null && "
                        "aplay -q /tmp/answer.wav 2>/dev/null && rm /tmp/answer.wav";
    } else {
        cerr << "Piper or voice model is missing. Using espeak-ng." << endl;
        piper_command = "espeak-ng -v " + speech_language + " -f /tmp/say.txt";
    }
}