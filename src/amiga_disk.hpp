#pragma once
#include "local_members.hpp"
#ifdef SR_ANCIENT
#include <ancient/ancient.hpp>
#endif

namespace ur {
// Classic DD/HD floppy layout, 512-byte blocks, big-endian longs.
// https://adflib.github.io/FAQ/adf_info.html (root, directory and file blocks)
class AmigaDisk {
    using Bytes = LocalMembers::Bytes;
    using Status = ContainerStatus;
    const LocalMembers& sink;
    const Bytes& data;
    std::vector<bool> used;
    size_t entries = 0;
    size_t begin = 0, end;
    int fast; // -1 when a partial DMS has no boot block
    bool skipped = false;

    uint32_t word(uint32_t block, unsigned index) const {
        const auto p = data.data() + block*512 + index*4;
        return uint32_t(p[0])<<24 | uint32_t(p[1])<<16 | uint32_t(p[2])<<8 | p[3];
    }
    bool claim(uint32_t block) {
        if (block < 2 || block < begin || block >= end || used[block]) return false;
        used[block] = true;
        return true;
    }
    bool checked(uint32_t block) const {
        uint32_t sum = 0;
        for (unsigned i = 0; i < 128; ++i) sum += word(block, i);
        return sum == 0;
    }
    Status file(uint32_t header, const std::string& path) {
        const size_t size = word(header, 81);
        if (size > data.size()) return Status::corrupt;
        Bytes bytes;
        uint32_t sequence = 0, next = word(header, 4);
        for (auto list = header; list; list = word(list, 126)) {
            if (list != header && (!claim(list) || !checked(list) || word(list, 0) != 16 ||
                word(list, 125) != header || word(list, 127) != 0xfffffffd)) return Status::corrupt;
            const auto count = word(list, 2);
            if (count > 72 || (!count && size)) return Status::corrupt;
            for (unsigned i = 0; i < count; ++i) {
                if (sink.stopped()) return Status::cancelled;
                auto block = word(list, 77-i);
                if (!claim(block) || bytes.size() >= size) return Status::corrupt;
                ++sequence;
                if (fast < 0) {
                    // Without a DOS signature accept only unambiguous OFS data.
                    if (word(block, 0) != 8 || !checked(block)) return Status::unsupported;
                    fast = 0;
                }
                size_t n = std::min<size_t>(size - bytes.size(), fast ? 512 : 488);
                if (!fast) {
                    if (block != next || !checked(block) || word(block, 0) != 8 ||
                        word(block, 1) != header || word(block, 2) != sequence || word(block, 3) != n)
                        return Status::corrupt;
                    next = word(block, 4);
                }
                auto first = data.begin() + 512*block + (fast ? 0 : 24);
                bytes.insert(bytes.end(), first, first+n);
            }
        }
        if (bytes.size() != size || (!fast && next)) return Status::corrupt;
        sink.submit(path, std::move(bytes));
        return Status::ok;
    }
    Status directory(uint32_t parent, const std::string& prefix, unsigned depth) {
        if (depth > 32) return Status::skipped;
        for (unsigned slot = 6; slot < 78; ++slot) {
            for (auto b = word(parent, slot); b; b = word(b, 124)) {
                if (sink.stopped()) return Status::cancelled;
                if (++entries > LocalMembers::maxEntries) return Status::skipped;
                if (!claim(b) || !checked(b) || word(b, 0) != 2 || word(b, 1) != b ||
                    word(b, 125) != parent) return Status::corrupt;
                const auto* name = data.data() + b*512 + 432;
                if (!name[0] || name[0] > 30) return Status::corrupt;
                std::string path = prefix;
                for (unsigned i = 1; i <= name[0]; ++i) {
                    unsigned c = name[i];
                    if (c < 32 || c == '/' || c == ':') return Status::corrupt;
                    if (c >= 128) {
                        path += char(192 | (c >> 6));
                        c = 128 | (c & 63);
                    }
                    path += char(c);
                }
                auto type = word(b, 127);
                Status status;
                if (type == 2) status = directory(b, path + "/", depth+1);
                else if (type == 0xfffffffd) status = file(b, path);
                else { skipped = true; continue; } // never follow links
                if (status != Status::ok) return status;
            }
        }
        return Status::ok;
    }
public:
    AmigaDisk(const LocalMembers& sink, const Bytes& data)
        : sink(sink), data(data), used(data.size()/512), end(used.size()), fast(-1) {}

    Status walk(bool partial = false) {
        if (data.size() != 901120 && data.size() != 1802240) return Status::corrupt;
        if (!partial) {
            if (std::memcmp(data.data(), "DOS", 3) || data[3] > 5) return Status::unsupported;
            fast = data[3] & 1;
        }
        uint32_t root = uint32_t(used.size()/2);
        if (!claim(root) || !checked(root) || word(root, 0) != 2 ||
            word(root, 3) != 72 || word(root, 127) != 1) return Status::corrupt;
        auto status = directory(root, "", 0);
        return status == Status::ok && skipped ? Status::skipped : status;
    }

    static Status dms(const LocalMembers& sink, const Bytes& input) {
#ifndef SR_ANCIENT
        return Status::unsupported;
#else
        if (input.size() < 56 || std::memcmp(input.data(), "DMS!", 4)) return Status::corrupt;
        if (input[11] & 2) return Status::skipped;
        if (input.size() > 4u << 20) return Status::skipped;
        if (sink.stopped()) return Status::cancelled;
        try {
            // Reject gaps instead of treating absent FFS blocks as real zeroes.
            const size_t track = (input[11] & 16) ? 22528 : 11264;
            size_t pos = 56, first = 80, last = 80;
            auto be = [&](size_t i) { return size_t(input[i])*256 + input[i+1]; };
            while (pos < input.size()) {
                if (sink.stopped()) return Status::cancelled;
                if (input.size()-pos < 20 || be(pos) != 0x5452) return Status::corrupt;
                auto number = be(pos+2);
                if (number < 80) {
                    if (first == 80) first = number;
                    else if (number != last+1) return Status::unsupported;
                    if (be(pos+10) != track) return Status::unsupported;
                    last = number;
                } else if (number < 0x8000) return Status::unsupported;
                if (input[pos+13] > 6) return Status::unsupported;
                pos += 20 + be(pos+6);
            }
            if (pos != input.size() || first == 80) return Status::corrupt;
            ancient::Decompressor decoder(input, true, true);
            auto size = decoder.getImageSize(), offset = decoder.getImageOffset(), raw = decoder.getRawSize();
            if (!size || !offset || !raw || (*size != 901120 && *size != 1802240) ||
                *offset >= *size || *raw > *size - *offset) return Status::corrupt;
            if (*offset != first*track || *raw != (last-first+1)*track) return Status::corrupt;
            auto bytes = decoder.decompress(true);
            if (sink.stopped()) return Status::cancelled;
            if (bytes.size() != *raw) return Status::corrupt;
            Bytes image(*size);
            std::copy(bytes.begin(), bytes.end(), image.begin()+*offset);
            AmigaDisk disk(sink, image);
            disk.begin = *offset/512;
            disk.end = (*offset + *raw)/512;
            return disk.walk(*offset != 0);
        } catch (const ancient::Error&) { return Status::corrupt; }
#endif
    }
};

} // namespace ur
