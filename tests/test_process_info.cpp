// Windows only: command line, environment, parent, tree of our own child processes
#include "process_info_win32.hpp"
#include <algorithm>
#include <cstdio>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++failures; } } while (0)

static PROCESS_INFORMATION spawn(const wchar_t* exe, const wchar_t* args, const wchar_t* env) {
    std::wstring cmd = std::wstring(L"\"") + exe + L"\" " + args;
    STARTUPINFOW si{sizeof(si)}; PROCESS_INFORMATION pi{};
    CreateProcessW(exe, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
                   (LPVOID)env, nullptr, &si, &pi);
    return pi;
}

static void check(const wchar_t* exe, int bits) {
    const wchar_t env[] = L"SRINFO=https://env.rippertest.net/x\0SystemRoot=C:\\Windows\0\0";
    auto pi = spawn(exe, L"/c %SystemRoot%\\System32\\ping.exe -n 20 127.0.0.1 >nul & rem --feed https://cmd.rippertest.net/y", env);
    CHECK(pi.hProcess);
    if (!pi.hProcess) return;
    Sleep(500);
    auto i = ur::procInfo(pi.dwProcessId);
    CHECK(i.opened && i.readable);
    CHECK(i.bits == bits);
    CHECK(i.parent == GetCurrentProcessId());
    CHECK(i.cmdline.find("--feed https://cmd.rippertest.net/y") != std::string::npos);
    CHECK(std::find(i.env.begin(), i.env.end(), "SRINFO=https://env.rippertest.net/x") != i.env.end());
    CHECK(!i.started.empty() && !i.user.empty() && i.path.find("cmd.exe") != std::string::npos);
    /* the labeler's ranges hold exactly those strings */
    HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pi.dwProcessId);
    bool cmd = false, envHit = false;
    for (const auto& r : ur::paramRanges(h)) {
        std::wstring w((r.hi - r.lo) / 2, L'\0');
        if (!ur::readMem(h, r.lo, w.data(), w.size() * 2)) continue;
        const std::string s = ur::utf8Of(w);
        if (std::string(r.label) == "cmdline") cmd |= s.find("cmd.rippertest.net") != std::string::npos;
        else envHit |= w.find(L"SRINFO=") != std::wstring::npos;
    }
    CloseHandle(h);
    CHECK(cmd && envHit);
    /* tree: the shell started ping */
    Sleep(300);
    auto tree = ur::descendants(pi.dwProcessId, ur::procSnapshot(true));
    bool ping = false;
    for (const auto& p : ur::procSnapshot()) if (p.parent == pi.dwProcessId && p.name == "PING.EXE") ping |= std::find(tree.begin(), tree.end(), p.pid) != tree.end();
    CHECK(tree.size() >= 2 && tree[0] == pi.dwProcessId && ping);
    for (uint32_t pid : tree) if (pid != pi.dwProcessId)
        if (HANDLE c = OpenProcess(PROCESS_TERMINATE, FALSE, pid)) { TerminateProcess(c, 0); CloseHandle(c); }
    TerminateProcess(pi.hProcess, 0);
    CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
}

int main() {
    wchar_t sys[MAX_PATH]; GetSystemDirectoryW(sys, MAX_PATH);
    check((std::wstring(sys) + L"\\cmd.exe").c_str(), 64);
    wchar_t wow[MAX_PATH];
    if (GetSystemWow64DirectoryW(wow, MAX_PATH)) check((std::wstring(wow) + L"\\cmd.exe").c_str(), 32);
    auto none = ur::procInfo(4);
    CHECK(none.name == "System" && !none.readable);
    CHECK(ur::procNameMatch("cmd", "cmd.exe"));
    std::printf(failures ? "%d failures\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
