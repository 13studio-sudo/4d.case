/* 4D CASE — portable launcher ("4D CASE.exe" next to bin\). Works like a shortcut that survives moving the folder:
   starts bin\4DCASE.exe from its own folder and passes the command line through (e.g. --offline, --mcp, a .case file). */
#include <windows.h>
#include <wchar.h>

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR args, int show) {
    wchar_t dir[MAX_PATH * 2], exe[MAX_PATH * 2], bin[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(NULL, dir, MAX_PATH * 2);
    if (!n || n >= MAX_PATH * 2) return 1;
    wchar_t* s = wcsrchr(dir, L'\\'); if (s) *s = 0;
    _snwprintf(bin, MAX_PATH * 2, L"%ls\\bin", dir);
    _snwprintf(exe, MAX_PATH * 2, L"%ls\\bin\\4DCASE.exe", dir);
    if (GetFileAttributesW(exe) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(NULL, L"bin\\4DCASE.exe was not found next to this launcher.\nKeep the whole 4D CASE folder together.", L"4D CASE", MB_ICONERROR);
        return 1;
    }
    size_t len = wcslen(exe) + (args ? wcslen(args) : 0) + 8;
    wchar_t* line = (wchar_t*)HeapAlloc(GetProcessHeap(), 0, len * sizeof(wchar_t));
    if (!line) return 1;
    _snwprintf(line, len, L"\"%ls\"%ls%ls", exe, (args && *args) ? L" " : L"", args ? args : L"");
    STARTUPINFOW si; PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof si); si.cb = sizeof si; ZeroMemory(&pi, sizeof pi);
    if (!CreateProcessW(exe, line, NULL, NULL, FALSE, 0, NULL, bin, &si, &pi)) {
        MessageBoxW(NULL, L"Could not start bin\\4DCASE.exe.", L"4D CASE", MB_ICONERROR);
        return 1;
    }
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    (void)inst; (void)prev; (void)show;
    return 0;
}
