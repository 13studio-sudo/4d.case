// "4D CASE CFD.exe": starts bin\4DCASE_CFD.exe with the same arguments (same layout as 4D CASE)
#include <windows.h>
#include <string>
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR cmd, int) {
    wchar_t self[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, self, MAX_PATH * 2);
    std::wstring dir(self, n);
    dir = dir.substr(0, dir.find_last_of(L"\\/"));
    std::wstring exe = dir + L"\\bin\\4DCASE_CFD.exe";
    std::wstring line = L"\"" + exe + L"\" " + (cmd ? cmd : L"");
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), &line[0], nullptr, nullptr, FALSE, 0, nullptr, (dir + L"\\bin").c_str(), &si, &pi)) {
        MessageBoxW(nullptr, (L"Cannot start " + exe + L"\nKeep the folder together (bin, resources, samples).").c_str(), L"4D CASE CFD", MB_ICONERROR);
        return 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}
