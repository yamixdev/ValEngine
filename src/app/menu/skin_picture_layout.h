#pragma once
#include <algorithm>
#include <cstddef>

// Accepted one-face texture layouts. BC1/3 are expanded to BGRA for the
// existing alpha-weighted mip filter. Unknown layouts (including cubes) are
// not forwarded to createTextures, which otherwise has fallback mappings.
struct SkinPictureLayout {
    size_t input = 0, resident = 0;
};
inline SkinPictureLayout skinPictureLayout(int format, int w, int h) {
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return {};
    const size_t points = size_t(w) * size_t(h);
    const size_t blocks = size_t((w + 3) / 4) * size_t((h + 3) / 4);
    size_t input = 0;
    switch (format) {
    case 1: case 4: input = blocks * 8; break;
    case 3: case 5: case 6: case 7: input = blocks * 16; break;
    case 61: input = points; break;
    case 56: input = points * 2; break; // legacy one-face R16_UNORM assets; not emitted by current writer
    case 87: input = points * 4; break;
    case 10: input = points * 8; break;
    default: return {};
    }
    if (format != 1 && format != 3 && format != 87) return {input, input};
    const size_t pixels = points * 4;
    size_t resident = pixels;
    while (std::max(w >> 1, h >> 1) > 8) {
        w = std::max(1, w >> 1); h = std::max(1, h >> 1);
        resident += size_t(w) * size_t(h) * 4;
    }
    return {input, resident};
}
