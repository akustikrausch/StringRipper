#pragma once
#include <cstdint>

namespace ur {
// One UTF-16 cell per byte for RichEdit offsets. Approximate the C64's
// sub-cell strokes and shading with BMP line/block glyphs.
constexpr wchar_t petscii(uint8_t b, bool mixed) {
    if (b < 32 || (b >= 128 && b < 160)) return L'\u00b7';
    if (b == 255) b = 126;
    if (b >= 192) b -= b < 224 ? 96 : 64;
    if (b == 92) return L'\u00a3';
    if (b == 94) return L'\u2191';
    if (b == 95) return L'\u2190';
    if (mixed && b >= 65 && b <= 90) return b + 32;
    if (mixed && b >= 97 && b <= 122) return b - 32;
    if (mixed && (b == 126 || b == 127 || b == 169)) return L'\u2592';
    if (mixed && b == 186) return L'\u2713';
    constexpr wchar_t graphics[] =
        L"\u2500\u2660\u2502\u2500\u2500\u2500\u2500\u2502\u2502\u256e\u2570\u256f\u2514\u2572\u2571\u2518"
        L"\u250c\u2022\u2500\u2665\u2502\u256d\u2573\u25cb\u2663\u2502\u2666\u253c\u2592\u2502\u03c0\u25e5"
        L"\u00a0\u258c\u2584\u2594\u2581\u258f\u2592\u2595\u2584\u25e4\u258c\u251c\u2597\u2514\u2510\u2582"
        L"\u250c\u2534\u252c\u2524\u258e\u258d\u258c\u2580\u2580\u2583\u2510\u2596\u259d\u2518\u2598\u259a";
    return b < 96 ? b : graphics[b < 128 ? b - 96 : b - 128];
}
} // namespace ur
