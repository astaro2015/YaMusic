// Standalone Win32 launcher. No Qt or non-system runtime DLLs are required.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>
#include <cwchar>

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR args, int) {
    wchar_t path[32768];
    const DWORD n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(sizeof(path)/sizeof(path[0])));
    if (!n || n >= sizeof(path)/sizeof(path[0])) return 2;
    std::wstring root(path, n);
    const auto slash = root.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return 2;
    root.resize(slash);
    const std::wstring exe = root + L"\\runtime\\bin\\YaMusic.exe";
    std::wstring command = L"\"" + exe + L"\"";
    if (args && *args) { command += L" "; command += args; }
    const bool check = args && std::wcscmp(args, L"--deployment-check") == 0;
    if (check && !FindResourceW(nullptr, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(14))) return 6;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0,
                        nullptr, root.c_str(), &si, &pi)) {
        if (!check) {
            const auto code = GetLastError();
            const auto message = L"Cannot start YaMusic. Keep the runtime folder next to YaMusic.exe.\nWindows error: " + std::to_wstring(code);
            MessageBoxW(nullptr, message.c_str(), L"YaMusic", MB_OK | MB_ICONERROR);
        }
        return 3;
    }
    CloseHandle(pi.hThread);
    DWORD result = 0;
    if (check) {
        if (WaitForSingleObject(pi.hProcess, 30000) != WAIT_OBJECT_0) {
            TerminateProcess(pi.hProcess, 4);
            WaitForSingleObject(pi.hProcess, 5000);
            result = 4;
        } else if (!GetExitCodeProcess(pi.hProcess, &result)) {
            result = 5;
        }
    }
    CloseHandle(pi.hProcess);
    return static_cast<int>(result);
}
