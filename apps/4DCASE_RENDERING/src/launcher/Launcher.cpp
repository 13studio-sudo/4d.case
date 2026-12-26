// "4D CASE RENDERING.exe" at the package root: starts bin\4DCASE_RENDERING.exe with the same arguments.
#include <windows.h>
#include <shlwapi.h>
#include <string>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR cmd, int) {
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    PathRemoveFileSpecW(self);
    std::wstring dir = self;
    std::wstring exe = dir + L"\\bin\\4DCASE_RENDERING.exe";
    std::wstring line = L"\"" + exe + L"\" " + (cmd ? cmd : L"");
    STARTUPINFOW si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring binDir = dir + L"\\bin";
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, binDir.c_str(), &si, &pi)) {
        MessageBoxW(nullptr, (L"Could not start " + exe + L"\nKeep the folder together after extracting the zip.").c_str(), L"4D CASE RENDERING", MB_ICONERROR);
        return 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
