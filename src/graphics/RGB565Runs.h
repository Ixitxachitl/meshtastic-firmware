#pragma once

#include <cstddef>
#include <cstdint>

// Run-length encodes RGB565 artwork at compile time, so flash holds the runs and not the raw pixels: a boot
// splash that is mostly one background colour shrinks several-fold. Runs stay within a row and are at most
// 255 pixels long; TFTDisplay::drawRGB565Runs() draws them.
namespace rgb565runs
{

template <size_t N> struct Runs {
    uint16_t colors[N];
    uint8_t lengths[N];
};

// Length of the run starting at row[c]. The scans go a row at a time so that no one constexpr loop runs past
// GCC's per-loop iteration limit, even for a 480x480 panel.
constexpr size_t runLength(const uint16_t *row, size_t c, size_t w)
{
    size_t len = 1;
    while (c + len < w && len < 255 && row[c + len] == row[c])
        len++;
    return len;
}

constexpr size_t countRuns(const uint16_t *pixels, size_t w, size_t h)
{
    size_t count = 0;
    for (size_t r = 0; r < h; r++)
        for (size_t c = 0; c < w; c += runLength(pixels + r * w, c, w))
            count++;
    return count;
}

template <size_t N> constexpr Runs<N> encode(const uint16_t *pixels, size_t w, size_t h)
{
    Runs<N> out{};
    size_t i = 0;
    for (size_t r = 0; r < h; r++) {
        const uint16_t *row = pixels + r * w;
        for (size_t c = 0; c < w;) {
            const size_t len = runLength(row, c, w);
            out.colors[i] = row[c];
            out.lengths[i] = static_cast<uint8_t>(len);
            i++;
            c += len;
        }
    }
    return out;
}

} // namespace rgb565runs
