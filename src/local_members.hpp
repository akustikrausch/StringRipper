#pragma once
#include "scan_driver.hpp"
#include "file_read.hpp"
#include <memory>
#include <cstring>
#ifdef SR_ARCHIVE
#include <archive.h>
#include <archive_entry.h>
#ifdef __APPLE__
#include <CoreFoundation/CFString.h>
#endif
#endif

namespace ur {
enum class ContainerStatus { ok, skipped, unsupported, corrupt, unreadable, cancelled };
inline const char* containerNote(ContainerStatus status) {
    switch (status) {
    case ContainerStatus::skipped: return "skipped entries or limit exceeded";
    case ContainerStatus::unsupported: return "unsupported format or compression";
    case ContainerStatus::unreadable: return "cannot read input";
    case ContainerStatus::corrupt: return "damaged or truncated input";
    default: return "";
    }
}

struct LocalMembers {
    using Bytes = std::vector<uint8_t>;
    using Status = ContainerStatus;
    static constexpr size_t maxEntries = 1024, maxMember = 8u << 20, maxTotal = 32u << 20;
    ScanPool& pool;
    const std::function<void()>& pause;
    ScanProgress* progress;
    std::string source;

    bool stopped() const {
        if (pause) pause();
        return pool.cancelled();
    }
    void submit(const std::string& name, Bytes bytes) const {
        if (bytes.empty() || stopped()) return;
        if (progress) progress->total += bytes.size();
        auto order = utf16Bom(bytes);
        pool.submit(std::move(bytes), source + " :: " + name, 0, 0, true, false, false, order);
    }

#if defined(__APPLE__) && defined(SR_ARCHIVE)
    // The Mac archive reader decomposes names for the filesystem. These are display labels.
    static bool composeMember(std::string& name) {
        if (std::none_of(name.begin(), name.end(), [](unsigned char c) { return c >= 128; })) return true;
        auto raw = CFStringCreateWithCString(nullptr, name.c_str(), kCFStringEncodingUTF8);
        if (!raw) return false;
        auto text = CFStringCreateMutableCopy(nullptr, 0, raw);
        CFRelease(raw);
        if (!text) return false;
        CFStringNormalize(text, kCFStringNormalizationFormC);
        char bytes[4097];
        bool ok = CFStringGetCString(text, bytes, sizeof bytes, kCFStringEncodingUTF8);
        CFRelease(text);
        if (ok) name = bytes;
        return ok;
    }
#endif

    Status archiveData(const Bytes& data, bool zip) const {
#ifndef SR_ARCHIVE
        return Status::unsupported;
#else
        if (data.size() < 7) return Status::corrupt;
        size_t expected = 0;
        if (zip) {
            // Use the streaming reader to avoid allocating a directory index.
            // Require a complete single-disk end record, even after valid members.
            if (data.size() < 22) return Status::corrupt;
            size_t pos = data.size() - 22;
            auto word = [&](size_t i) { return data[pos+i] | (data[pos+i+1] << 8); };
            while (std::memcmp(data.data()+pos, "PK\x05\x06", 4) ||
                   pos + 22 + word(20) != data.size()) {
                if (!pos || data.size() - pos >= 65557) return Status::corrupt;
                --pos;
            }
            if (word(4) || word(6) || word(8) != word(10)) return Status::unsupported;
            expected = word(10);
            if (expected > maxEntries) return Status::skipped;
            const uint64_t start = word(16) + 65536ull * word(18);
            const uint64_t size = word(12) + 65536ull * word(14);
            if (start + size != pos || size < 46 * expected) return Status::corrupt;
            if (!expected) return pos ? Status::corrupt : Status::ok;
            const size_t end = pos;
            pos = size_t(start);
            for (size_t i = 0; i < expected; ++i) {
                if (stopped()) return Status::cancelled;
                if (pos + 46 > end || std::memcmp(data.data()+pos, "PK\x01\x02", 4))
                    return Status::corrupt;
                if (word(8) & 1) return Status::skipped;
                if (word(10) != 0 && word(10) != 8) return Status::unsupported;
                pos += 46 + word(28) + word(30) + word(32);
            }
            if (pos != end) return Status::corrupt;
        }
        std::unique_ptr<archive, decltype(&archive_read_free)> handle(archive_read_new(), archive_read_free);
        auto* a = handle.get();
        if (!a || (zip ? archive_read_support_format_zip_streamable(a) :
                         archive_read_support_format_lha(a)) != ARCHIVE_OK) return Status::unsupported;
        if (archive_read_open_memory(a, data.data(), data.size()) != ARCHIVE_OK) return Status::corrupt;
        archive_entry* entry = nullptr;
        Status result = Status::ok;
        size_t count = 0, total = 0;
        while (!stopped()) {
            int rc = archive_read_next_header(a, &entry);
            if (rc == ARCHIVE_EOF) return (zip ? count == expected : count > 0) ? result : Status::corrupt;
            if (rc < ARCHIVE_WARN || !entry) return Status::corrupt;
            if (++count > maxEntries) return Status::skipped;
            if (archive_entry_is_encrypted(entry)) return Status::skipped;
            if (archive_entry_filetype(entry) == AE_IFDIR) continue;
            const auto length = archive_entry_size(entry);
            if (archive_entry_filetype(entry) != AE_IFREG || archive_entry_symlink(entry) ||
                archive_entry_hardlink(entry) || length < 0 || uint64_t(length) > maxMember) {
                result = Status::skipped;
                continue;
            }
            std::string name;
#ifdef _WIN32
            if (auto wide = archive_entry_pathname_w(entry)) name = pathUtf8(wide);
#endif
            if (name.empty()) if (auto utf = archive_entry_pathname_utf8(entry)) name = utf;
#ifdef __APPLE__
            if (name.size() <= 4096 && !composeMember(name)) name.clear();
#endif
            if (name.empty() || accepts(name) || name.size() > 4096 || name.find_first_of("\r\n") != std::string::npos) {
                result = Status::skipped;
                continue;
            }
            if (uint64_t(length) > maxTotal - total) return Status::skipped;
            Bytes member;
            member.reserve(static_cast<size_t>(length));
            uint8_t block[32768];
            for (;;) {
                if (stopped()) return Status::cancelled;
                const auto n = archive_read_data(a, block, sizeof block);
                if (n < 0) {
                    const char* error = archive_error_string(a);
                    return error && (std::strstr(error, "unsupported") || std::strstr(error, "Unsupported"))
                        ? Status::unsupported : Status::corrupt;
                }
                if (!n) break;
                total += n;
                if (total > maxTotal || member.size() + n > maxMember) return Status::skipped;
                member.insert(member.end(), block, block+n);
            }
            if (archive_entry_size_is_set(entry) && member.size() != size_t(length)) return Status::corrupt;
            const bool wide = !(member.size() & 1) && utf16Bom(member) != Utf16Order::Detect;
            if (!wide && std::find(member.begin(), member.end(), 0) != member.end()) {
                result = Status::skipped;
                continue;
            }
            submit(name, std::move(member));
        }
        return Status::cancelled;
#endif
    }

    Status read(const std::filesystem::path& path, uint64_t size, bool range) const;
    static bool accepts(const std::string& path) {
        if (path.size() < 4 || path[path.size()-4] != '.') return false;
        const auto ext = std::string_view(path).substr(path.size()-3);
        return globMatch("adf", ext) || globMatch("dms", ext) || globMatch("zip", ext) ||
               globMatch("lha", ext) || globMatch("lzh", ext);
    }
};
} // namespace ur
