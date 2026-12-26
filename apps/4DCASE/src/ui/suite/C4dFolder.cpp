// C4dFolder - see C4dFolder.h
#include "C4dFolder.h"
#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <vector>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#endif

namespace fs = std::filesystem;
namespace c4dfolder {

static std::mutex m;
static std::string s_app = "4DCASE", s_program, s_root;
static std::vector<std::string> s_own;
static bool s_rule = false;
static thread_local int s_person = 0;

#ifdef _WIN32
static std::wstring W(const std::string& s) { int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0); std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w; }
static std::string U(const std::wstring& w) { int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr); std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr); return s; }

// the real place of a path that may not exist yet; "" when it is no plain file path
static std::wstring real(const std::string& path) {
    if (path.empty() || path.find('\0') != std::string::npos) return {};
    std::wstring w = W(path);
    wchar_t* b = nullptr;
    DWORD n = GetFullPathNameW(w.c_str(), 0, nullptr, nullptr);
    if (!n) return {};
    std::wstring f(n, 0);
    n = GetFullPathNameW(w.c_str(), n, &f[0], &b);
    f.resize(n);
    if (f.rfind(L"\\\\?\\", 0) == 0 || f.rfind(L"\\\\.\\", 0) == 0) return {};      // raw and device paths
    if (f.find(L':', 2) != std::wstring::npos) return {};                          // a second stream of a file
    while (f.size() > 3 && f.back() == L'\\') f.pop_back();
    std::wstring head = f, tail;
    for (;;) {      // the deepest part that exists, with its links followed
        HANDLE h = CreateFileW(head.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD k = GetFinalPathNameByHandleW(h, nullptr, 0, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
            std::wstring r(k, 0);
            if (k) k = GetFinalPathNameByHandleW(h, &r[0], k, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
            CloseHandle(h);
            if (!k) return {};
            r.resize(k);
            if (r.rfind(L"\\\\?\\UNC\\", 0) == 0) r = L"\\\\" + r.substr(8);
            else if (r.rfind(L"\\\\?\\", 0) == 0) r = r.substr(4);
            while (r.size() > 3 && r.back() == L'\\') r.pop_back();
            if (tail.empty()) return r;
            return (r.back() == L'\\' ? r : r + L"\\") + tail;
        }
        if (GetFileAttributesW(head.c_str()) != INVALID_FILE_ATTRIBUTES) return {};   // it is there but cannot be followed: a link to nowhere, or no access
        const size_t p = head.find_last_of(L'\\');
        if (p == std::wstring::npos || p < 2) return {};
        std::wstring name = head.substr(p + 1);
        if (name.empty() || name.back() == L'.' || name.back() == L' ') return {};    // Windows would cut these and write another file
        tail = tail.empty() ? name : name + L"\\" + tail;
        const std::wstring up = head.substr(0, p == 2 ? 3 : p);
        if (up == head) return {};
        head = up;
    }
}
static bool inside(const std::wstring& f, const std::wstring& dir) {
    if (f.empty() || dir.empty()) return false;
    std::wstring d = dir.back() == L'\\' ? dir.substr(0, dir.size() - 1) : dir;
    if (f.size() < d.size() || CompareStringOrdinal(f.c_str(), (int)d.size(), d.c_str(), (int)d.size(), TRUE) != CSTR_EQUAL) return false;
    return f.size() == d.size() || f[d.size()] == L'\\';
}
static bool isDir(const std::string& p) { const DWORD a = GetFileAttributesW(W(p).c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static std::wstring known(REFKNOWNFOLDERID id) { PWSTR p = nullptr; std::wstring r; if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) r = p; CoTaskMemFree(p); return r.empty() ? r : real(U(r)); }
static fs::path P(const std::string& s) { return fs::path(W(s)); }
#else
static std::wstring real(const std::string& p) { std::error_code e; fs::path r = fs::weakly_canonical(fs::absolute(fs::u8path(p), e), e); return e ? std::wstring() : r.wstring(); }
static bool inside(const std::wstring& f, const std::wstring& d) { return !f.empty() && !d.empty() && f.compare(0, d.size(), d) == 0 && (f.size() == d.size() || f[d.size()] == L'/'); }
static bool isDir(const std::string& p) { std::error_code e; return fs::is_directory(fs::u8path(p), e); }
static fs::path P(const std::string& s) { return fs::u8path(s); }
#endif

void setApp(const std::string& id, const std::string& programFolder) { std::lock_guard<std::mutex> l(m); s_app = id; s_program = programFolder; }
void own(const std::string& dir) { std::lock_guard<std::mutex> l(m); for (auto& d : s_own) if (d == dir) return; s_own.push_back(dir); }
void set(bool rule, const std::string& folder) { std::lock_guard<std::mutex> l(m); s_rule = rule; s_root = folder; }
bool on() { std::lock_guard<std::mutex> l(m); return s_rule; }
std::string root() { std::lock_guard<std::mutex> l(m); return s_root; }
bool ready() { const std::string r = root(); std::string why; return on() && !r.empty() && valid(r, why); }

bool valid(const std::string& dir, std::string& why) {
    why.clear();
    if (dir.empty()) { why = "Choose a folder."; return false; }
    if (!P(dir).is_absolute()) { why = "Give the whole path of the folder, with its drive."; return false; }
    if (!isDir(dir)) { why = "This folder does not exist."; return false; }
    const std::wstring f = real(dir);
    if (f.empty()) { why = "This folder cannot be used."; return false; }
#ifdef _WIN32
    if (f.size() <= 3) { why = "Choose a folder, not a whole drive."; return false; }
    if (inside(f, known(FOLDERID_Windows)) || inside(f, known(FOLDERID_ProgramFiles)) || inside(f, known(FOLDERID_ProgramFilesX86)) || inside(f, known(FOLDERID_ProgramData))) { why = "This folder belongs to Windows or to installed programs."; return false; }
    if (f == known(FOLDERID_Profile)) { why = "Choose a folder inside your user folder, not all of it."; return false; }
#endif
    std::string prog; { std::lock_guard<std::mutex> l(m); prog = s_program; }
    if (!prog.empty() && inside(f, real(prog))) { why = "This is the folder of the program itself."; return false; }
    return true;
}
std::string place(const std::string& sub) {
    std::string r, a; { std::lock_guard<std::mutex> l(m); r = s_root; a = s_app; }
    if (r.empty()) return {};
    while (r.size() > 3 && (r.back() == '\\' || r.back() == '/')) r.pop_back();
    r += "\\" + a + (sub.empty() ? "" : "\\" + sub);
#ifndef _WIN32
    for (auto& c : r) if (c == '\\') c = '/';
#endif
    std::error_code e;
    if (mayWrite(r)) fs::create_directories(P(r), e);
    return r;
}
std::string place(const std::string& sub, const std::string& otherwise) { return ready() ? place(sub) : otherwise; }
std::string in(const std::string& rel) { std::string r = root(); while (r.size() > 3 && (r.back() == '\\' || r.back() == '/')) r.pop_back(); return r + "\\" + rel; }
bool mayWrite(const std::string& path) {
    std::string r, prog; bool rule; { std::lock_guard<std::mutex> l(m); r = s_root; prog = s_program; rule = s_rule; }
    if (!rule || s_person) return true;
    if (r.empty() || !isDir(r)) return false;
    const std::wstring f = real(path);
    return inside(f, real(r)) && !(!prog.empty() && inside(f, real(prog)));
}
bool mayStore(const std::string& path) {
    if (mayWrite(path)) return true;
    std::vector<std::string> o; { std::lock_guard<std::mutex> l(m); o = s_own; }
    const std::wstring f = real(path);
    for (auto& d : o) if (inside(f, real(d))) return true;
    return false;
}
std::string refusal(const std::string& path) {
    const std::string r = root();
    if (r.empty()) return "Not allowed: no work folder is chosen. A person chooses it in SETTINGS > Control.";
    return "Not allowed: " + path + " is outside the work folder " + r + ". With MCP on, the app writes only there. A person can change the folder in SETTINGS > Control.";
}
void check(const std::string& path) { if (!mayWrite(path)) throw std::runtime_error(refusal(path)); }
std::string target(const std::string& path) {
    std::string p = path;
    if (on() && !p.empty() && P(p).is_relative() && !P(p).has_root_path()) p = root() + "/" + p;
    check(p);
    return p;
}
Person::Person() { ++s_person; }
Person::~Person() { --s_person; }

std::string startName(const std::string& name) { std::string p = ready() ? place("") + "\\" + name : name; for (auto& c : p) if (c == '/') c = '\\'; return p; }
bool picked(const std::string& path) {
    if (path.empty() || mayWrite(path)) return true;
#ifdef _WIN32
    MessageBoxW(GetActiveWindow(), W(refusal(path)).c_str(), L"4D CASE", MB_ICONINFORMATION);
#endif
    return false;
}
bool writable(const std::string& dir) {
    const fs::path t = P(dir) / ".4dcase_write_test";
#ifdef _WIN32
    HANDLE h = CreateFileW(t.wstring().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
#endif
    return true;
}
std::string pick(const std::string& title, const std::string& start) {
    std::string out;
#ifdef _WIN32
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOpenDialog* d = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) {
        DWORD o = 0; d->GetOptions(&o); d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR);
        d->SetTitle(W(title).c_str());
        IShellItem* it = nullptr;
        if (!start.empty() && isDir(start) && SUCCEEDED(SHCreateItemFromParsingName(W(start).c_str(), nullptr, IID_PPV_ARGS(&it)))) { d->SetFolder(it); it->Release(); }
        if (SUCCEEDED(d->Show(GetActiveWindow())) && SUCCEEDED(d->GetResult(&it))) {
            PWSTR p = nullptr;
            if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) out = U(p);
            CoTaskMemFree(p); it->Release();
        }
        d->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
#endif
    return out;
}

}   // namespace c4dfolder
