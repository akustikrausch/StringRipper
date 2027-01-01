#pragma once

#include "file_read.hpp"
#include "local_container.hpp"
#include "scan_driver.hpp"
#include <algorithm>
#include <filesystem>
#include <functional>
#include <vector>

namespace ur {

inline std::vector<Group> scanPaths(const Detector& detector,
                                    const std::vector<std::filesystem::path>& inputs,
                                    bool* denied = nullptr,
                                    ScanProgress* progress = nullptr,
                                    const std::function<bool()>& cancel = {},
                                    const FileSelection& selection = {},
                                    const std::function<void()>& pause = {},
                                    std::string* notices = nullptr) {
    DriverLimits limits;
    limits.rangeStart = selection.rangeStart;
    limits.rangeEnd = selection.rangeEnd;
    ScanPool pool(detector, 0, 256u * 1024 * 1024, progress, cancel, pause);
    bool bad = false;
    std::vector<uint64_t> sizes;
    auto files = expandInputs(inputs, 0, cancel, selection, &sizes, &bad);
    uint64_t planned = 0;
    std::vector<bool> containers(files.size());
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (pool.cancelled()) break;
        containers[i] = LocalMembers::accepts(pathUtf8(files[i]));
        if (containers[i]) continue;
        const auto end = selection.rangeEnd ? std::min(sizes[i], selection.rangeEnd) : sizes[i];
        sizes[i] = end > selection.rangeStart ? end - selection.rangeStart : 0;
        planned += sizes[i];
    }
    if (progress) { progress->total = planned; progress->planning = false; }
    for (std::size_t i = 0; i < sizes.size() && !pool.cancelled(); ++i) {
        if (containers[i]) {
            const auto label = pathUtf8(files[i]);
            LocalMembers members{pool, pause, progress, label};
            const auto status = members.read(files[i], sizes[i], limits.rangeStart || limits.rangeEnd);
            if (status == ContainerStatus::cancelled) break;
            if (status == ContainerStatus::unreadable) bad = true;
            if (status != ContainerStatus::ok && notices && notices->size() < 4096)
                *notices += label + ": " + containerNote(status) + "\n";
            continue;
        }
        uint64_t read = 0;
        if (!scanFileInto(files[i], pool, limits, [&](uint64_t n) { read = n; }, sizes[i], pause))
            bad = true;
        if (read < sizes[i] && !pool.cancelled()) {
            bad = true;
            if (progress) progress->skipped += sizes[i] - read;
        }
    }
    if (denied) *denied = bad;
    return pool.finish();
}

} // namespace ur
