#pragma once

#include "scan_core.hpp"
#include "file_read.hpp"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ur {

struct ProcEntry { uint32_t pid = 0, parent = 0; uint64_t started = 0; std::string name; };

/* "setup*.exe", "Setup", "setup.exe": case-insensitive, * and ?, .exe optional */
inline bool procNameMatch(std::string pattern, const std::string& name) {
    auto stripExe = [](std::string s) {
        if (s.size() > 4 && globMatch(".exe", std::string_view(s).substr(s.size() - 4))) s.resize(s.size() - 4);
        return s;
    };
    while (!pattern.empty() && (pattern.back() == ' ' || pattern.back() == '"')) pattern.pop_back();
    while (!pattern.empty() && (pattern.front() == ' ' || pattern.front() == '"')) pattern.erase(0, 1);
    if (pattern.empty()) return false;
    return globMatch(pattern, name) || globMatch(stripExe(pattern), stripExe(name));
}

/* root and everything below it. A child must not be older than its parent: an
   older one names a parent pid that was reused after it started */
inline std::vector<uint32_t> descendants(uint32_t root, const std::vector<ProcEntry>& all) {
    std::unordered_map<uint32_t, const ProcEntry*> byPid;
    std::unordered_map<uint32_t, std::vector<const ProcEntry*>> kids;
    for (const auto& p : all) byPid[p.pid] = &p;
    for (const auto& p : all) if (p.pid != p.parent) kids[p.parent].push_back(&p);
    std::vector<uint32_t> out;
    if (!byPid.count(root)) return out;
    std::unordered_set<uint32_t> seen{root};
    out.push_back(root);
    for (std::size_t i = 0; i < out.size(); ++i) {
        const ProcEntry* parent = byPid[out[i]];
        auto it = kids.find(out[i]);
        if (it == kids.end()) continue;
        for (const ProcEntry* c : it->second)
            if ((!parent->started || !c->started || c->started >= parent->started) && seen.insert(c->pid).second)
                out.push_back(c->pid);
    }
    return out;
}

/* catch on start: only pids that appear after arming count */
struct Watch {
    std::string pattern;
    std::unordered_set<uint32_t> known, caught, live;
    void arm(const std::vector<ProcEntry>& now) {
        known.clear(); caught.clear(); live.clear();
        for (const auto& p : now) known.insert(p.pid);
    }
    /* new matches since the last tick; live keeps the caught ones still running */
    std::vector<uint32_t> tick(const std::vector<ProcEntry>& now) {
        std::vector<uint32_t> fresh;
        std::unordered_set<uint32_t> running;
        for (const auto& p : now) {
            running.insert(p.pid);
            if (known.insert(p.pid).second && procNameMatch(pattern, p.name)) {
                caught.insert(p.pid); fresh.push_back(p.pid);
            }
        }
        for (auto it = known.begin(); it != known.end();) it = running.count(*it) ? ++it : known.erase(it);
        live.clear();
        for (uint32_t pid : caught) if (running.count(pid)) live.insert(pid);
        return fresh;
    }
    bool done() const { return !caught.empty() && live.empty(); }
};

inline std::vector<Group> mergeGroups(std::vector<Group> a, std::vector<Group> b) {
    std::vector<Sink> s(1);
    for (auto* gs : {&a, &b}) for (auto& g : *gs) for (auto& f : g.items) s[0].items.push_back(std::move(f));
    return mergeSinks(s);
}

} // namespace ur
