// Folder listing with FindFirstFileEx: name, kind, size and date of every entry come from the folder itself, so no file is opened.
// std::filesystem asks Windows again for each file, which is many times slower on case folders with thousands of files.
#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>
#include <string>

struct FastEntry {
    const wchar_t* name;
    bool dir, link;
    uint64_t size;
    uint64_t time;      // last change, 100 ns since 1601
};
inline std::wstring longPath(const std::wstring& p) {   // paths over 260 characters
    return p.size() > 1 && p[1] == L':' ? L"\\\\?\\" + p : p;
}
// calls fn(entry) for each entry; fn returns false to stop. False when the folder cannot be read.
template <class F> bool listDir(const std::wstring& dir, F fn) {
    std::wstring pat = longPath(dir);
    if (!pat.empty() && pat.back() != L'\\') pat += L'\\';
    pat += L'*';
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileExW(pat.c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (h == INVALID_HANDLE_VALUE) return false;
    do {
        const wchar_t* n = d.cFileName;
        if (n[0] == L'.' && (n[1] == 0 || (n[1] == L'.' && n[2] == 0))) continue;
        FastEntry e{n, (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, (d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0,
                    ((uint64_t)d.nFileSizeHigh << 32) | d.nFileSizeLow, ((uint64_t)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime};
        if (!fn(e)) break;
    } while (FindNextFileW(h, &d));
    FindClose(h);
    return true;
}
