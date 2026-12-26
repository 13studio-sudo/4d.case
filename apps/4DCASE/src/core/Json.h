#pragma once
#include <nlohmann/json.hpp>
using json = nlohmann::json;

namespace c4d {
template <class T> inline T jget(const json& j, const char* k, T def) {
    auto it = j.find(k);
    if (it == j.end() || it->is_null()) return def;
    try { return it->get<T>(); } catch (...) { return def; }
}
}
