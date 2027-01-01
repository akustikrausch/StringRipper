#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../src/local_container.hpp"
#include <cassert>

int main() {
    ur::Options options;
    options.mode = ur::Mode::Regex;
    options.customRegex = "TulipOrchid";
    ur::Detector detector(options);
    std::atomic<unsigned> calls{0};
    ur::ScanPool pool(detector, 1, 1 << 20, nullptr, [&] { return calls >= 2; });
    std::function<void()> pause = [&] { ++calls; };
    ur::LocalMembers reader{pool, pause, nullptr, "flowers.zip"};
    assert(reader.read("missing-folder/flowers.zip", 11, false) == ur::ContainerStatus::unreadable);
    // Two directory records. Stop during directory validation.
    std::vector<uint8_t> data(114);
    data[0] = 'P'; data[1] = 'K'; data[2] = 1; data[3] = 2;
    data[92] = 'P'; data[93] = 'K'; data[94] = 5; data[95] = 6;
    data[100] = data[102] = 2; data[104] = 92;
    assert(reader.archiveData(data, true) == ur::ContainerStatus::cancelled);
    calls = 0;
    data.assign(901120, 0);
    data[0] = 'D'; data[1] = 'O'; data[2] = 'S';
    auto put = [&](unsigned index, uint32_t value) {
        for (int i = 3; i >= 0; --i, value >>= 8) data[880*512 + index*4 + i] = uint8_t(value);
    };
    put(0, 2); put(3, 72); put(6, 881); put(127, 1); put(5, 0u-956);
    calls = 1;
    assert(ur::AmigaDisk(reader, data).walk() == ur::ContainerStatus::cancelled);
    assert(pool.finish().empty());
}
