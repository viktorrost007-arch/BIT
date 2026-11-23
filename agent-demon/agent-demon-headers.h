#pragma once

#include <iostream>
#include <string>
#include <cstdio>
#include <fstream>
#include <map>
#include "httplib.h"
#include "json.hpp"

using namespace std;
using json = nlohmann::json;



extern map<string, string> settings;

bool readSettings();
string executeCommand(const string& cmd);