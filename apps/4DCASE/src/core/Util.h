// 4D CASE — small shared helpers (strings, time, files). Header-only, no deps.
#pragma once
#include "ui/suite/C4dFolder.h"
#include <string>
#include <vector>
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <chrono>
#include <ctime>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <functional>
#include <cmath>
#include <memory>

namespace c4d {

namespace fs = std::filesystem;
// UTF-8 string -> filesystem path (Windows needs the wide conversion)
inline fs::path P(const std::string& utf8) { return fs::u8path(utf8); }
inline std::string U8(const fs::path& p) { return p.u8string(); }

inline std::string strf(const char* fmt, ...) {
    char buf[2048];
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < (int)sizeof(buf)) return std::string(buf, n < 0 ? 0 : n);
    std::string s(n + 1, '\0');
    va_start(ap, fmt); vsnprintf(&s[0], n + 1, fmt, ap); va_end(ap);
    s.resize(n);
    return s;
}

inline double nowSec() {
    using namespace std::chrono;
    static const auto t0 = steady_clock::now();
    return duration<double>(steady_clock::now() - t0).count();
}

inline std::string timeStamp(bool forFile = false) {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    char b[64];
    std::strftime(b, sizeof b, forFile ? "%Y%m%d_%H%M%S" : "%Y-%m-%d %H:%M:%S", &tm);
    return b;
}

inline std::string lower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }
inline std::string upper(std::string s) { for (auto& c : s) c = (char)toupper((unsigned char)c); return s; }
inline std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
inline bool startsWith(const std::string& s, const std::string& p) { return s.size() >= p.size() && s.compare(0, p.size(), p) == 0; }
inline bool endsWith(const std::string& s, const std::string& p) { return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0; }
inline std::vector<std::string> split(const std::string& s, char d) {
    std::vector<std::string> out; std::string cur;
    for (char c : s) { if (c == d) { out.push_back(cur); cur.clear(); } else cur += c; }
    out.push_back(cur);
    return out;
}
inline std::string fileExt(const std::string& path) {
    size_t p = path.find_last_of('.');
    size_t s = path.find_last_of("/\\");
    if (p == std::string::npos || (s != std::string::npos && p < s)) return "";
    return lower(path.substr(p + 1));
}
inline std::string fileName(const std::string& path) {
    size_t s = path.find_last_of("/\\");
    return s == std::string::npos ? path : path.substr(s + 1);
}
inline std::string fileStem(const std::string& path) {
    std::string n = fileName(path); size_t p = n.find_last_of('.');
    return p == std::string::npos ? n : n.substr(0, p);
}
inline bool readFile(const std::string& path, std::string& out) {
    std::ifstream f(P(path), std::ios::binary); if (!f) return false;
    std::ostringstream ss; ss << f.rdbuf(); out = ss.str(); return true;
}
inline bool writeFile(const std::string& path, const std::string& data) {
    if (!c4dfolder::mayStore(path)) return false;      // with MCP: the work folder and the own settings and logs only
    std::ofstream f(P(path), std::ios::binary); if (!f) return false;
    f.write(data.data(), (std::streamsize)data.size()); return (bool)f;
}

} // namespace c4d
