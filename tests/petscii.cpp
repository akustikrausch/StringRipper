#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../src/petscii.hpp"
#include <cassert>
#include <initializer_list>
int main() {
    using ur::petscii;
    constexpr uint8_t bytes[17] = {0x41, 0x61, 0xc1, 0x0d, 0x93, 0x5c, 0x5e, 0x5f,
                                   0, 1, 2, 3, 4, 5, 6, 0xfe, 0xff};
    assert(petscii(bytes[0], false) == L'A' && petscii(bytes[0], true) == L'a');
    assert(petscii(bytes[1], false) == L'\u2660' && petscii(bytes[2], true) == L'A');
    assert(petscii(bytes[15], true) == L'\u2598' && petscii(bytes[16], false) == L'\u03c0');
    for (bool m : {true, false})
        for (int i = 0; i < 256; ++i) {
            auto c = petscii(i, m);
            assert(c >= 32 && (c < 127 || c >= 160));
            if (i < 32 || (128 <= i && i < 160)) assert(c == L'\u00b7');
        }
}
