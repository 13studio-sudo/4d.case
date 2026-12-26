#pragma once
#include <functional>
#include <set>
#include <utility>
#include <string>
#include <vector>
#include "core/Json.h"
namespace c4d { class App; bool asmGlob(const std::string& pattern, const std::string& s);
namespace api {
json asmCheckStep(App& a, const json& p, const std::string& study, double t, std::set<std::pair<int, int>>& seen);   // one pose of asm.check, for the window
json wallCheck(App& a, const json& p); json screwCheck(App& a, const json& p);
 void asmCommands(const std::function<void(const std::string&, const std::string&, std::vector<std::string>, std::function<json(App&, const json&)>)>& add); } }
