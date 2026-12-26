// 4D CASE CFD - small helpers (UTF-8 <-> UTF-16, strings, files, paths)
#pragma once
#include <string>
#include <vector>
#include <cstdint>

namespace util {
std::wstring widen(const std::string& s);
std::string narrow(const std::wstring& s);
std::string lower(std::string s);
bool endsWith(const std::string& s, const std::string& suffix);
bool startsWith(const std::string& s, const std::string& prefix);
std::string trim(const std::string& s);
std::vector<std::string> split(const std::string& s, char sep);
std::string replaceAll(std::string s, const std::string& from, const std::string& to);
std::string fmt(const char* f, ...);
std::string fmtDuration(double seconds);

bool fileExists(const std::string& p);
bool dirExists(const std::string& p);
bool makeDirs(const std::string& p);
bool removeTree(const std::string& p);
bool copyFile(const std::string& from, const std::string& to);
bool copyTree(const std::string& from, const std::string& to);
std::string readText(const std::string& p, bool* ok = nullptr);
bool writeText(const std::string& p, const std::string& text);
std::vector<std::string> listDir(const std::string& p, bool dirs, bool files);
uint64_t fileSize(const std::string& p);
int64_t fileTime(const std::string& p);  // last write, unix seconds (0 if missing)

std::string join(const std::string& a, const std::string& b);
std::string parent(const std::string& p);
std::string filename(const std::string& p);
std::string stem(const std::string& p);
std::string exeDir();
std::string appDataDir();      // the per-user settings folder under %APPDATA% (Util.cpp)
std::string documentsDir();    // Documents\4DCASE_CFD
std::string publicDir();       // %PUBLIC%, else %SystemDrive%\Users\Public: shared by all users, no spaces
std::string toWslPath(const std::string& winPath);  // D:\a\b -> /mnt/d/a/b
std::string nowStamp();         // 2026-11-27_12-30-05
std::string clockTime();        // 12:30:05
double secondsSinceStart();
}  // namespace util
