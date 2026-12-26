#include "Util.h"
#include "../ui3d/C4dFolder.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#include <cstdarg>
#include <cstdio>
#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace util {
std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}
std::string lower(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}
bool endsWith(const std::string& s, const std::string& x) { return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0; }
bool startsWith(const std::string& s, const std::string& x) { return s.compare(0, x.size(), x) == 0; }
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> r;
    size_t p = 0;
    while (true) {
        size_t q = s.find(sep, p);
        r.push_back(s.substr(p, q == std::string::npos ? std::string::npos : q - p));
        if (q == std::string::npos) break;
        p = q + 1;
    }
    return r;
}
std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
    if (from.empty()) return s;
    size_t p = 0;
    while ((p = s.find(from, p)) != std::string::npos) { s.replace(p, from.size(), to); p += to.size(); }
    return s;
}
std::string fmt(const char* f, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, f);
    int n = vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    if (n < (int)sizeof buf) return std::string(buf, n < 0 ? 0 : n);
    std::string s(n + 1, 0);
    va_start(ap, f);
    vsnprintf(&s[0], s.size(), f, ap);
    va_end(ap);
    s.resize(n);
    return s;
}
std::string fmtDuration(double s) {
    if (s < 0) s = 0;
    long t = (long)(s + 0.5);
    if (t < 60) return fmt("%lds", t);
    if (t < 3600) return fmt("%ldm %02lds", t / 60, t % 60);
    if (t < 86400) return fmt("%ldh %02ldm", t / 3600, (t / 60) % 60);
    return fmt("%ldd %02ldh", t / 86400, (t / 3600) % 24);
}

bool fileExists(const std::string& p) { std::error_code e; return fs::is_regular_file(fs::path(widen(p)), e); }
bool dirExists(const std::string& p) { std::error_code e; return fs::is_directory(fs::path(widen(p)), e); }
// with MCP these write only into the work folder and into the settings folder of the app (C4dFolder)
bool makeDirs(const std::string& p) { if (!c4dfolder::mayStore(p)) return dirExists(p); std::error_code e; fs::create_directories(fs::path(widen(p)), e); return dirExists(p); }
bool removeTree(const std::string& p) { if (!c4dfolder::mayStore(p)) return false; std::error_code e; fs::remove_all(fs::path(widen(p)), e); return !e; }
bool copyFile(const std::string& a, const std::string& b) {
    if (!c4dfolder::mayStore(b)) return false;
    std::error_code e;
    fs::copy_file(fs::path(widen(a)), fs::path(widen(b)), fs::copy_options::overwrite_existing, e);
    return !e;
}
bool copyTree(const std::string& a, const std::string& b) {
    if (!c4dfolder::mayStore(b)) return false;
    std::error_code e;
    fs::create_directories(fs::path(widen(b)), e);
    fs::copy(fs::path(widen(a)), fs::path(widen(b)), fs::copy_options::recursive | fs::copy_options::overwrite_existing, e);
    return !e;
}
std::string readText(const std::string& p, bool* ok) {
    std::ifstream f(fs::path(widen(p)), std::ios::binary);
    if (ok) *ok = (bool)f;
    if (!f) return {};
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
bool writeText(const std::string& p, const std::string& t) {
    if (!c4dfolder::mayStore(p)) return false;
    makeDirs(parent(p));
    std::ofstream f(fs::path(widen(p)), std::ios::binary);
    if (!f) return false;
    f.write(t.data(), (std::streamsize)t.size());
    return (bool)f;
}
std::vector<std::string> listDir(const std::string& p, bool dirs, bool files) {
    std::vector<std::string> r;
    std::error_code e;
    for (fs::directory_iterator it(fs::path(widen(p)), e), end; !e && it != end; it.increment(e)) {
        bool d = it->is_directory(e);
        if ((d && dirs) || (!d && files)) r.push_back(narrow(it->path().filename().wstring()));
    }
    std::sort(r.begin(), r.end());
    return r;
}
uint64_t fileSize(const std::string& p) { std::error_code e; auto s = fs::file_size(fs::path(widen(p)), e); return e ? 0 : (uint64_t)s; }
int64_t fileTime(const std::string& p) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(widen(p).c_str(), GetFileExInfoStandard, &a)) return 0;
    ULARGE_INTEGER u; u.LowPart = a.ftLastWriteTime.dwLowDateTime; u.HighPart = a.ftLastWriteTime.dwHighDateTime;
    return (int64_t)(u.QuadPart / 10000000ULL) - 11644473600LL;
}

std::string join(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    char c = a.back();
    return (c == '\\' || c == '/') ? a + b : a + "\\" + b;
}
std::string parent(const std::string& p) {
    size_t k = p.find_last_of("\\/");
    return k == std::string::npos ? std::string() : p.substr(0, k);
}
std::string filename(const std::string& p) {
    size_t k = p.find_last_of("\\/");
    return k == std::string::npos ? p : p.substr(k + 1);
}
std::string stem(const std::string& p) {
    std::string f = filename(p);
    if (endsWith(lower(f), ".gz")) f = f.substr(0, f.size() - 3);
    size_t k = f.find_last_of('.');
    return k == std::string::npos ? f : f.substr(0, k);
}
std::string exeDir() {
    wchar_t buf[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    return parent(narrow(std::wstring(buf, n)));
}
static std::string knownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::string r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) r = narrow(p);
    CoTaskMemFree(p);
    return r;
}
std::string appDataDir() {
    // C4D_CFD_USER_DIR: a test or second copy keeps settings, logs and reports apart from the user's own
    wchar_t o[MAX_PATH];
    DWORD on = GetEnvironmentVariableW(L"C4D_CFD_USER_DIR", o, MAX_PATH);
    if (on > 0 && on < MAX_PATH) { std::string d = narrow(std::wstring(o, on)); c4dfolder::own(d); makeDirs(d); return d; }
    std::string d = join(join(knownFolder(FOLDERID_RoamingAppData), "13STUDIO"), "4DCASE_CFD");
    c4dfolder::own(d);
    makeDirs(d);
    return d;
}
std::string publicDir() {
    wchar_t b[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"PUBLIC", b, MAX_PATH);
    if (n > 0 && n < MAX_PATH) return narrow(std::wstring(b, n));
    n = GetEnvironmentVariableW(L"SystemDrive", b, MAX_PATH);
    std::string drive = n > 0 && n < MAX_PATH ? narrow(std::wstring(b, n)) : "C:";
    return drive + "\\Users\\Public";
}
std::string documentsDir() {
    std::string d = join(knownFolder(FOLDERID_Documents), "4DCASE_CFD");  // no spaces: OpenFOAM paths
    makeDirs(d);
    return d;
}
std::string toWslPath(const std::string& w) {
    if (w.size() >= 2 && w[1] == ':') {
        std::string r = "/mnt/" + std::string(1, (char)tolower((unsigned char)w[0])) + w.substr(2);
        return replaceAll(r, "\\", "/");
    }
    return replaceAll(w, "\\", "/");
}
std::string nowStamp() {
    time_t t = time(nullptr);
    tm lt; localtime_s(&lt, &t);
    char b[64]; strftime(b, sizeof b, "%Y-%m-%d_%H-%M-%S", &lt);
    return b;
}
std::string clockTime() {
    time_t t = time(nullptr);
    tm lt; localtime_s(&lt, &t);
    char b[32]; strftime(b, sizeof b, "%H:%M:%S", &lt);
    return b;
}
double secondsSinceStart() {
    static auto t0 = std::chrono::steady_clock::now();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}
}  // namespace util
