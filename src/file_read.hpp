/* expand files and folders (recursive, no symlinks) into a flat file list */
#pragma once

#include "workspace.hpp"
#include "path_encoding.hpp"
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string_view>
#include <vector>

namespace ur {

inline bool globMatch(std::string_view pattern, std::string_view value) {
    std::size_t p = 0, v = 0, star = std::string_view::npos, retry = 0;
    auto next = [&](std::size_t i) {
        while (++i < value.size() && (static_cast<unsigned char>(value[i]) & 0xC0) == 0x80) {}
        return i;
    };
    while (v < value.size()) {
        if (p < pattern.size() && pattern[p] == '?') { ++p; v = next(v); }
        else if (p < pattern.size() && pattern[p] == '*') { star = p++; retry = v; }
        else if (p < pattern.size() && std::tolower(static_cast<unsigned char>(pattern[p])) ==
                 std::tolower(static_cast<unsigned char>(value[v]))) { ++p; ++v; }
        else if (star != std::string_view::npos) { p = star + 1; v = retry = next(retry); }
        else return false;
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

inline bool patternListMatch(const std::string& patterns, const std::filesystem::path& path) {
    const auto filename = pathUtf8(path.filename()), full = pathUtf8(path, true);
    std::size_t pos = 0;
    while (pos < patterns.size()) {
        auto end = patterns.find_first_of(";,", pos);
        auto token = patterns.substr(pos, end == std::string::npos ? end : end - pos);
        auto first = token.find_first_not_of(" \t");
        if (first != std::string::npos) {
            token.erase(0, first);
            token.erase(token.find_last_not_of(" \t") + 1);
            if (globMatch(token, filename) || globMatch(token, full)) return true;
            if (token.find('/') != std::string::npos) {
                for (std::size_t slash = full.find('/'); slash != std::string::npos;
                     slash = full.find('/', slash + 1))
                    if (globMatch(token, std::string_view(full).substr(slash + 1))) return true;
            }
        }
        if (end == std::string::npos) break;
        pos = end + 1;
    }
    return false;
}

inline bool selectedFile(const std::filesystem::directory_entry& entry, const FileSelection& selection,
                         std::uintmax_t maxBytes, uint64_t& size, std::error_code& ec) {
    const auto& path = entry.path();
    if (selection.include != "*" && !selection.include.empty() && !patternListMatch(selection.include, path)) return false;
    if (!selection.exclude.empty() && patternListMatch(selection.exclude, path)) return false;
    size = entry.file_size(ec);
    if (ec || (maxBytes && size > maxBytes) || size < selection.minSize ||
        (selection.maxSize && size > selection.maxSize)) return false;
    if (selection.modifiedAfter || selection.modifiedBefore) {
        auto modified = entry.last_write_time(ec);
        if (ec) return false;
        auto utc = std::chrono::time_point_cast<std::chrono::seconds>(
            modified - decltype(modified)::clock::now() + std::chrono::system_clock::now());
        auto seconds = utc.time_since_epoch().count();
        if ((selection.modifiedAfter && seconds < selection.modifiedAfter) ||
            (selection.modifiedBefore && seconds > selection.modifiedBefore)) return false;
    }
    return true;
}

inline std::vector<std::filesystem::path>
expandInputs(const std::vector<std::filesystem::path>& inputs, std::uintmax_t maxBytes = 0,
             const std::function<bool()>& cancel = {}, const FileSelection& selection = {},
             std::vector<uint64_t>* sizes = nullptr, bool* denied = nullptr) {
    namespace fs = std::filesystem;
    std::vector<fs::path> files;
    auto add = [&](const fs::directory_entry& entry) {
        std::error_code error;
        uint64_t size = 0;
        if (entry.is_regular_file(error) && selectedFile(entry, selection, maxBytes, size, error)) {
            files.push_back(entry.path());
            if (sizes) sizes->push_back(size);
        }
        if (error && denied) *denied = true;
    };
    for (const auto& in : inputs) {
        if (cancel && cancel()) break;
        std::error_code ec;
        fs::directory_entry root(in, ec);
        if (ec) { if (denied) *denied = true; continue; }
        if (!root.is_directory(ec)) { add(root); continue; }
        fs::recursive_directory_iterator it(in, fs::directory_options::skip_permission_denied, ec), end;
        while (it != end) {
            if (cancel && cancel()) return files;
            if (it->is_symlink(ec)) it.disable_recursion_pending();
            else if (!selection.exclude.empty() && it->is_directory(ec) &&
                     patternListMatch(selection.exclude, it->path())) it.disable_recursion_pending();
            else add(*it);
            if (ec && denied) *denied = true;
            it.increment(ec);
            if (ec && denied) *denied = true;
        }
        if (ec && denied) *denied = true;
    }
    return files;
}

} // namespace ur
