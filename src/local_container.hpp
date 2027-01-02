#pragma once
#include "amiga_disk.hpp"

namespace ur {
inline LocalMembers::Status LocalMembers::read(const std::filesystem::path& path, uint64_t size, bool range) const {
    if (range || size > maxTotal) return Status::skipped;
    std::ifstream in(path, std::ios::binary);
    if (!in) return Status::unreadable;
    Bytes data(size);
    for (size_t pos = 0; pos < size; pos += 65536) {
        if (stopped()) return Status::cancelled;
        if (!in.read(reinterpret_cast<char*>(data.data()+pos), std::min<size_t>(65536, size-pos)))
            return Status::unreadable;
    }
    if (globMatch("*.adf", source)) return AmigaDisk(*this, data).walk();
    if (globMatch("*.dms", source)) return AmigaDisk::dms(*this, data);
    return archiveData(data, globMatch("*.zip", source));
}
} // namespace ur
