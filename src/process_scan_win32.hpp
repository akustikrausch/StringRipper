#pragma once

#include "scan_driver.hpp"
#include "pe_sections.hpp"
#include "process_info_win32.hpp"
#include "audio/rip_backend.h"
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ur {

/* names the memory an address sits in: "xul.dll .rdata", "mapped foo.dat",
   "stack", "heap" or "private", and where that name stops holding (section
   end, else region end). Stacks come from each thread's TEB, heaps from the
   PEB heap list (their base segments; the rest of private memory stays
   "private"). Own handle, so it works whatever the reader holds. */
class RegionLabeler {
public:
    explicit RegionLabeler(uint32_t pid) {
        h_ = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
        if (!h_) return;
        params_ = paramRanges(h_);
        BOOL wow = FALSE;
        IsWow64Process(h_, &wow);
        using NtQuery = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
        HMODULE nt = GetModuleHandleW(L"ntdll.dll");
        auto thread = reinterpret_cast<NtQuery>(GetProcAddress(nt, "NtQueryInformationThread"));
        auto process = reinterpret_cast<NtQuery>(GetProcAddress(nt, "NtQueryInformationProcess"));
        struct { LONG exit; PVOID teb; PVOID ids[2]; ULONG_PTR affinity; LONG priority, base; } tbi{};
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap != INVALID_HANDLE_VALUE && thread) {
            THREADENTRY32 te{sizeof(te)};
            for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
                if (te.th32OwnerProcessID != pid) continue;
                HANDLE th = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
                if (!th) continue;
                if (thread(th, 0, &tbi, sizeof(tbi), nullptr) == 0) {
                    const uint64_t teb = reinterpret_cast<uint64_t>(tbi.teb);
                    uint64_t tib[3];
                    if (read(teb, tib, sizeof(tib))) stacks_.push_back({tib[2], tib[1]});
                    uint32_t tib32[3];
                    if (wow && read(teb + 0x2000, tib32, sizeof(tib32))) stacks_.push_back({tib32[2], tib32[1]});
                }
                CloseHandle(th);
            }
        }
        if (snap != INVALID_HANDLE_VALUE) CloseHandle(snap);
        if (!process) return;
        struct { PVOID r1; PVOID peb; PVOID r2[2]; ULONG_PTR pid; PVOID r3; } pbi{};
        uint32_t count = 0;
        if (process(h_, 0, &pbi, sizeof(pbi), nullptr) == 0) {
            const uint64_t peb = reinterpret_cast<uint64_t>(pbi.peb);
            uint64_t list = 0;
            if (read(peb + 0xE8, &count, 4) && read(peb + 0xF0, &list, 8) && count && count < 4096) {
                std::vector<uint64_t> hs(count);
                if (read(list, hs.data(), count * 8)) heaps_.insert(hs.begin(), hs.end());
            }
        }
        ULONG_PTR peb32 = 0;
        if (wow && process(h_, 26, &peb32, sizeof(peb32), nullptr) == 0 && peb32) {
            uint32_t list = 0;
            if (read(peb32 + 0x88, &count, 4) && read(peb32 + 0x90, &list, 4) && count && count < 4096) {
                std::vector<uint32_t> hs(count);
                if (read(list, hs.data(), count * 4)) heaps_.insert(hs.begin(), hs.end());
            }
        }
    }
    ~RegionLabeler() { if (h_) CloseHandle(h_); }
    RegionLabeler(const RegionLabeler&) = delete;
    RegionLabeler& operator=(const RegionLabeler&) = delete;

    std::string operator()(uint64_t address, uint64_t& spanEnd) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (!h_ || !VirtualQueryEx(h_, reinterpret_cast<LPCVOID>(address), &mbi, sizeof(mbi))) return {};
        const uint64_t base = reinterpret_cast<uint64_t>(mbi.AllocationBase);
        spanEnd = reinterpret_cast<uint64_t>(mbi.BaseAddress) + mbi.RegionSize;
        if (mbi.Type != MEM_IMAGE)
            for (const auto& r : params_) {
                if (address >= r.lo && address < r.hi) { spanEnd = std::min(spanEnd, r.hi); return r.label; }
                if (r.lo > address && r.lo < spanEnd) spanEnd = r.lo;
            }
        if (mbi.Type == MEM_IMAGE) {
            const Module& m = module(base);
            const uint64_t rva = address - base;
            uint64_t next = UINT64_MAX;
            for (const auto& [name, lo, hi] : m.sections) {
                if (rva >= lo && rva < hi) { spanEnd = std::min(spanEnd, base + hi); return m.name + " " + name; }
                if (lo > rva) next = std::min<uint64_t>(next, lo);
            }
            if (next != UINT64_MAX) spanEnd = std::min(spanEnd, base + next);
            return m.name;
        }
        if (mbi.Type == MEM_MAPPED) {
            auto it = mapped_.find(base);
            if (it == mapped_.end()) it = mapped_.emplace(base, fileName(base)).first;
            return it->second.empty() ? "mapped" : "mapped " + it->second;
        }
        for (const auto& [lo, hi] : stacks_) if (address >= lo && address < hi) return "stack";
        return heaps_.count(base) ? "heap" : "private";
    }

private:
    struct Module { std::string name; std::vector<PeSection> sections; };

    bool read(uint64_t at, void* out, std::size_t n) const {
        SIZE_T got = 0;
        return ReadProcessMemory(h_, reinterpret_cast<LPCVOID>(at), out, n, &got) && got == n;
    }
    std::string fileName(uint64_t base) const {
        wchar_t path[1024];
        DWORD n = GetMappedFileNameW(h_, reinterpret_cast<LPVOID>(base), path, 1024);
        if (!n) return {};
        std::wstring w(path, n);
        auto slash = w.find_last_of(L"\\/");
        if (slash != std::wstring::npos) w.erase(0, slash + 1);
        int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
        std::string out(std::size_t(len), '\0');
        WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), out.data(), len, nullptr, nullptr);
        return out;
    }
    const Module& module(uint64_t base) {
        auto it = modules_.find(base);
        if (it != modules_.end()) return it->second;
        Module m;
        m.name = fileName(base);
        if (m.name.empty()) m.name = "image";
        uint8_t h[4096];
        if (read(base, h, sizeof(h))) m.sections = parsePeSections(h, sizeof(h));
        return modules_.emplace(base, std::move(m)).first->second;
    }

    HANDLE h_ = nullptr;
    std::vector<ParamRange> params_;
    std::vector<std::pair<uint64_t, uint64_t>> stacks_;
    std::unordered_set<uint64_t> heaps_;
    std::unordered_map<uint64_t, Module> modules_;
    std::unordered_map<uint64_t, std::string> mapped_;
};

struct ProcessScan {
    std::vector<Group> groups;
    std::size_t opened = 0, denied = 0;
    bool needsElevation = false;
};

/* several processes into one result. The source names the process ("app.exe",
   or "app.exe (pid 42)" with pidInSource) and the region each hit came from.
   With more than one target, every one is planned first so the percent covers
   the whole job; maxBytes still caps each process on its own. */
inline ProcessScan scanProcesses(const Detector& detector, const std::vector<uint32_t>& pids, bool pidInSource,
                                 const std::function<bool()>& cancel, ScanProgress* progress = nullptr,
                                 const DriverLimits& limits = {}, const std::function<void()>& pause = {}) {
    ProcessScan out;
    ScanPool pool(detector, 0, 256u * 1024 * 1024, progress, cancel, pause);
    const bool shared = pids.size() > 1;
    if (progress && shared) {
        uint64_t total = 0;
        for (uint32_t pid : pids) {
            fxchain::RipStats stats; fxchain::RipTargetInfo info;
            fxchain::ripBackend().withReader(pid, stats, info, [&](fxchain::IMemoryReader& reader) {
                uint64_t planned = 0; planRegions(reader, limits, planned, cancel); total += planned;
            });
        }
        progress->total = total; progress->planning = false;
    }
    for (uint32_t pid : pids) {
        if (cancel && cancel()) break;
        std::string name = fxchain::ripBackend().processName(pid);
        if (name.empty()) name = "pid" + std::to_string(pid);
        if (pidInSource) name += " (pid " + std::to_string(pid) + ")";
        RegionLabeler label(pid);
        fxchain::RipStats stats; fxchain::RipTargetInfo info;
        const bool opened = fxchain::ripBackend().withReader(pid, stats, info, [&](fxchain::IMemoryReader& reader) {
            scanReaderInto(reader, pool, name, limits, {}, progress, pause,
                           [&label](uint64_t a, uint64_t& end) { return label(a, end); }, shared);
        });
        if (opened) ++out.opened;
        else { ++out.denied; out.needsElevation |= stats.access == fxchain::RipAccess::NeedsElevation; }
    }
    out.groups = pool.finish();
    return out;
}

/* the pid and every live process below it */
inline std::vector<uint32_t> processTree(uint32_t root) { return descendants(root, procSnapshot(true)); }

/* catch on start: poll every 100 ms, scan each new match at once and again every
   everyMs until it exits, all passes in one result. With tree its children are
   followed too, also after it exited. Ends when every caught instance and
   followed child has gone, or on cancel. */
struct CatchRun { std::vector<Group> groups; std::vector<std::string> caught; std::size_t passes = 0; };
inline CatchRun catchProcesses(const Detector& detector, const std::string& pattern, unsigned everyMs, bool tree,
                               const std::function<bool()>& cancel,
                               const std::function<void(const CatchRun&)>& onPass = {},
                               const std::function<void()>& pause = {}) {
    CatchRun run;
    Watch w; w.pattern = pattern; w.arm(procSnapshot());
    std::unordered_map<uint32_t, ULONGLONG> due;
    std::unordered_set<uint32_t> kids, prev(w.known);
    std::unordered_map<uint32_t, ULONGLONG> family;    /* caught + children: pid -> when it was seen gone */
    while (!(cancel && cancel())) {
        const ULONGLONG t0 = GetTickCount64();
        const auto now = procSnapshot();
        for (uint32_t pid : w.tick(now)) {
            due[pid] = 0; family[pid] = 0;
            for (const auto& p : now) if (p.pid == pid) run.caught.push_back(p.name + " (pid " + std::to_string(pid) + ")");
        }
        std::unordered_set<uint32_t> running;
        for (const auto& p : now) running.insert(p.pid);
        if (tree) {
            /* a new process whose parent is in the family joins it at once, also when
               that parent just exited: setup.exe starts msiexec and quits */
            for (const auto& p : now)
                if (!prev.count(p.pid) && family.count(p.parent) && family.emplace(p.pid, 0).second) {
                    kids.insert(p.pid); due[p.pid] = 0;
                }
            for (auto it = family.begin(); it != family.end();) {
                if (running.count(it->first)) it->second = 0;
                else if (!it->second) it->second = t0;
                it = it->second && t0 - it->second > 1000 ? family.erase(it) : ++it;
            }
        }
        prev = running;
        for (auto it = due.begin(); it != due.end();)
            it = w.live.count(it->first) || (kids.count(it->first) && running.count(it->first)) ? ++it : due.erase(it);
        std::vector<uint32_t> roots;
        for (auto& [pid, at] : due) if (t0 >= at) { roots.push_back(pid); at = t0 + everyMs; }
        if (!roots.empty()) {
            std::vector<uint32_t> pids = roots;
            if (tree) {
                /* children stay followed after their parent exits: a bootstrapper
                   hands over to its child and quits */
                const auto timed = procSnapshot(true);
                std::unordered_set<uint32_t> seen(roots.begin(), roots.end());
                for (uint32_t r : roots)
                    for (uint32_t c : descendants(r, timed))
                        if (seen.insert(c).second) {
                            pids.push_back(c);
                            if (!due.count(c)) { due[c] = t0 + everyMs; kids.insert(c); }
                        }
            }
            auto scan = scanProcesses(detector, pids, true, cancel, nullptr, {}, pause);
            run.groups = mergeGroups(std::move(run.groups), std::move(scan.groups));
            ++run.passes;
            if (onPass) onPass(run);
        }
        if (w.done() && due.empty()) break;
        const ULONGLONG spent = GetTickCount64() - t0;
        if (spent < 100) Sleep(DWORD(100 - spent));
    }
    return run;
}

inline std::vector<Group> scanProcess(const Detector& detector, uint32_t pid,
                                      const std::function<bool()>& cancel,
                                      bool& accessDenied, bool& needsElevation,
                                      ScanProgress* progress = nullptr,
                                      const DriverLimits& limits = {},
                                      const std::function<void()>& pause = {}) {
    auto scan = scanProcesses(detector, {pid}, false, cancel, progress, limits, pause);
    accessDenied = scan.denied != 0;
    needsElevation = scan.needsElevation;
    return std::move(scan.groups);
}

} // namespace ur
