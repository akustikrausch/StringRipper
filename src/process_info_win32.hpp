#pragma once

#include "watch.hpp"
#include <windows.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace ur {

inline std::string utf8Of(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string o(std::size_t(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), o.data(), n, nullptr, nullptr);
    return o;
}

inline uint64_t procStart(HANDLE h) {
    FILETIME c, e, k, u;
    return h && GetProcessTimes(h, &c, &e, &k, &u) ? (uint64_t(c.dwHighDateTime) << 32) | c.dwLowDateTime : 0;
}

/* pid, parent, name; start times only on request (one OpenProcess each) */
inline std::vector<ProcEntry> procSnapshot(bool times = false) {
    std::vector<ProcEntry> out;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return out;
    PROCESSENTRY32W pe{sizeof(pe)};
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
        ProcEntry p; p.pid = pe.th32ProcessID; p.parent = pe.th32ParentProcessID; p.name = utf8Of(pe.szExeFile);
        if (times && p.pid > 4)
            if (HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p.pid)) { p.started = procStart(h); CloseHandle(h); }
        out.push_back(std::move(p));
    }
    CloseHandle(snap);
    return out;
}

/* where the command line and the environment block live, 64-bit and (WOW64) 32-bit copies */
struct ParamRange { uint64_t lo, hi; const char* label; };

inline bool readMem(HANDLE h, uint64_t at, void* out, std::size_t n) {
    SIZE_T got = 0;
    return at && ReadProcessMemory(h, reinterpret_cast<LPCVOID>(at), out, n, &got) && got == n;
}

inline std::vector<ParamRange> paramRanges(HANDLE h) {
    std::vector<ParamRange> out;
    using NtQuery = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
    static auto q = reinterpret_cast<NtQuery>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess"));
    if (!q || !h) return out;
    /* the size field belongs to the target: never past the block's own region */
    auto envEnd = [&](uint64_t env, uint64_t size) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!VirtualQueryEx(h, reinterpret_cast<LPCVOID>(env), &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return env;
        const uint64_t room = uint64_t(reinterpret_cast<uintptr_t>(mbi.BaseAddress)) + mbi.RegionSize - env;
        if (size && size <= room) return env + size;
        std::vector<wchar_t> b(std::size_t(std::min<uint64_t>(room, 1u << 20) / 2));
        if (b.empty() || !readMem(h, env, b.data(), b.size() * 2)) return env;
        for (std::size_t i = 1; i < b.size(); ++i) if (!b[i] && !b[i - 1]) return env + (i + 1) * 2;
        return env + b.size() * 2;
    };
    struct { PVOID r1; PVOID peb; PVOID r2[2]; ULONG_PTR pid; PVOID r3; } pbi{};
    if (q(h, 0, &pbi, sizeof(pbi), nullptr) == 0) {
        uint64_t params = 0, env = 0, envSize = 0, buf = 0; uint16_t len = 0;
        if (readMem(h, uint64_t(pbi.peb) + 0x20, &params, 8) && params) {
            if (readMem(h, params + 0x70, &len, 2) && readMem(h, params + 0x78, &buf, 8) && buf && len)
                out.push_back({buf, buf + len, "cmdline"});
            if (readMem(h, params + 0x80, &env, 8) && env) {
                readMem(h, params + 0x3F0, &envSize, 8);
                out.push_back({env, envEnd(env, envSize), "env"});
            }
        }
    }
    ULONG_PTR peb32 = 0;
    if (q(h, 26, &peb32, sizeof(peb32), nullptr) == 0 && peb32) {
        uint32_t params = 0, buf = 0, env = 0, envSize = 0; uint16_t len = 0;
        if (readMem(h, peb32 + 0x10, &params, 4) && params) {
            if (readMem(h, params + 0x40, &len, 2) && readMem(h, params + 0x44, &buf, 4) && buf && len)
                out.push_back({buf, uint64_t(buf) + len, "cmdline"});
            if (readMem(h, params + 0x48, &env, 4) && env) {
                readMem(h, params + 0x290, &envSize, 4);
                out.push_back({env, envEnd(env, envSize), "env"});
            }
        }
    }
    return out;
}

struct ProcInfo {
    uint32_t pid = 0, parent = 0;
    std::string name, path, parentName, user, started, cmdline;
    std::vector<std::string> env;
    int bits = 0;
    bool opened = false, readable = false;
};

inline std::string localTime(uint64_t ft) {
    if (!ft) return {};
    FILETIME f{DWORD(ft), DWORD(ft >> 32)}, l; SYSTEMTIME s;
    if (!FileTimeToLocalFileTime(&f, &l) || !FileTimeToSystemTime(&l, &s)) return {};
    char b[32];
    snprintf(b, sizeof(b), "%04u-%02u-%02u %02u:%02u:%02u", s.wYear, s.wMonth, s.wDay, s.wHour, s.wMinute, s.wSecond);
    return b;
}

inline ProcInfo procInfo(uint32_t pid) {
    ProcInfo i; i.pid = pid;
    uint64_t mine = 0;
    auto snap = procSnapshot();
    for (const auto& p : snap) if (p.pid == pid) { i.name = p.name; i.parent = p.parent; }
    HANDLE h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!h) h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return i;
    i.opened = true;
    mine = procStart(h);
    i.started = localTime(mine);
    wchar_t path[MAX_PATH * 4]; DWORD n = MAX_PATH * 4;
    if (QueryFullProcessImageNameW(h, 0, path, &n)) i.path = utf8Of(std::wstring(path, n));
    BOOL wow = FALSE;
    SYSTEM_INFO si; GetNativeSystemInfo(&si);
    if (IsWow64Process(h, &wow)) i.bits = wow || si.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_INTEL ? 32 : 64;
    HANDLE tok = nullptr;
    if (OpenProcessToken(h, TOKEN_QUERY, &tok)) {
        BYTE b[256]; DWORD got = 0;
        if (GetTokenInformation(tok, TokenUser, b, sizeof(b), &got)) {
            wchar_t nm[256], dom[256]; DWORD nn = 256, dn = 256; SID_NAME_USE use;
            if (LookupAccountSidW(nullptr, reinterpret_cast<TOKEN_USER*>(b)->User.Sid, nm, &nn, dom, &dn, &use))
                i.user = utf8Of(std::wstring(dom) + L"\\" + nm);
        }
        CloseHandle(tok);
    }
    if (i.parent)
        for (const auto& p : snap)
            if (p.pid == i.parent) {
                HANDLE ph = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p.pid);
                const uint64_t ps = procStart(ph);
                if (ph) CloseHandle(ph);
                i.parentName = ps && mine && ps > mine ? std::string() : p.name;
            }
    for (const auto& r : paramRanges(h)) {
        std::wstring w((r.hi - r.lo) / 2, L'\0');
        if (w.empty() || !readMem(h, r.lo, w.data(), w.size() * 2)) continue;
        i.readable = true;
        if (std::string(r.label) == "cmdline") { if (i.cmdline.empty()) i.cmdline = utf8Of(w); continue; }
        if (!i.env.empty()) continue;
        for (std::size_t a = 0; a < w.size() && w[a];) {
            std::size_t b = w.find(L'\0', a);
            if (b == std::wstring::npos) b = w.size();
            if (w[a] != L'=') i.env.push_back(utf8Of(w.substr(a, b - a)));
            a = b + 1;
        }
    }
    CloseHandle(h);
    return i;
}

} // namespace ur
