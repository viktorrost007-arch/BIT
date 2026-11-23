#pragma once

#include <iostream>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include "httplib.h"
#include "json.hpp"
#include <cstdio>
#include <map> 

using namespace std;
using json = nlohmann::json;

extern map <string,string> settings;
extern bool sound_enabled;
extern bool recording;
extern string greeting;
extern string textgreeting;
extern vector<json> history;
extern json tools;
extern string uinput;
extern string uianswer;
extern string syspromptfile;
extern string sysprompt;
extern string filepath;
extern string greeting2;
extern string greeting3;
extern bool allowcommand;
extern bool is_thinking;
extern map <string, string> colors;
extern bool textgreeting2_enabled;
extern string piper_command;


void reset();
void checkfirst_time();
void checkProperties();
void initialise();
void setup();
void setup_RU();
void setup_DE();
void myexit();
void update();

void handleInput();
bool checkUserInput();
bool startRec();
void stopRec();
void say(const string& soutnput);

string readSysPrompt(const string& syspromptfile);
void readSettings();

bool SendToOllama();
void trimHistory();
string SendToWhisper();

string runTool(const string& name, const json& args);
string executeCommand(const string& cmd);