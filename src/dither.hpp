#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace super_dither {

struct RenderImage {
    int width = 0;
    int height = 0;
    // Linear/tonal RGB float [0, 1] per pixel (row-major, 3 floats per pixel)
    std::vector<float> rgb;
    // Mask: 1 = foreground/plate interior, 0 = pure archival margin
    std::vector<uint8_t> mask;

    RenderImage() = default;
    RenderImage(int w, int h)
        : width(w),
          height(h),
          rgb(static_cast<size_t>(w) * static_cast<size_t>(h) * 3, 1.0f),
          mask(static_cast<size_t>(w) * static_cast<size_t>(h), 0) {}
};

enum class DitherMethod {
    Atkinson,
    FloydSteinberg,
    JJN,
    Stucki,
    Bayer8
};

enum class PalettePreset {
    Ink,       // 1-bit archival charcoal ink on cotton paper (flower default)
    Noir,      // 1-bit luminous ivory on deep obsidian
    Cobalt,    // 1-bit Prussian blue cyanotype ink on paper
    Risograph, // 7-color botanical risograph
    Etching,   // 1-bit engraving charcoal ink on parchment (hell default)
    Obsidian,  // 1-bit bone-ivory on pitch obsidian
    Brimstone, // 7-color infernal risograph
    Sanguine,  // 1-bit antique crimson ink on parchment
    Moonlight  // 7-color nocturnal shin-hanga indigo & lunar pearl
};

inline bool isDarkBackgroundPalette(PalettePreset preset) {
    return preset == PalettePreset::Noir || preset == PalettePreset::Obsidian;
}

inline bool isMultiColorPalette(PalettePreset preset) {
    return preset == PalettePreset::Risograph ||
           preset == PalettePreset::Brimstone ||
           preset == PalettePreset::Moonlight;
}

struct RGB8 {
    uint8_t r, g, b;
};

struct RgbImage8 {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels; // RGB8 row-major (width * height * 3)
};

struct DitherOptions {
    DitherMethod method = DitherMethod::Atkinson;
    PalettePreset palette = PalettePreset::Ink;
    int dotScale = 2;       // 1 = native 1px dots, 2 = crisp 2x2 micro-stipple at 300+ DPI
    bool serpentine = true; // alternating scanlines eliminate directional worms
    double gamma = 1.0;     // tonal adjustment prior to dithering
};

inline std::vector<RGB8> getPaletteColors(PalettePreset preset) {
    switch (preset) {
        case PalettePreset::Ink:
            return {
                {20, 19, 24},
                {245, 241, 232}
            };
        case PalettePreset::Noir:
            return {
                {14, 15, 20},
                {243, 238, 227}
            };
        case PalettePreset::Cobalt:
            return {
                {17, 42, 76},
                {246, 243, 235}
            };
        case PalettePreset::Risograph:
            return {
                {23, 24, 33},
                {152, 34, 54},
                {226, 128, 138},
                {31, 79, 62},
                {102, 146, 109},
                {217, 160, 56},
                {246, 241, 230}
            };
        case PalettePreset::Etching:
            return {
                {19, 18, 23},
                {244, 239, 228}
            };
        case PalettePreset::Obsidian:
            return {
                {11, 11, 16},
                {242, 236, 224}
            };
        case PalettePreset::Sanguine:
            return {
                {96, 16, 26},
                {245, 239, 227}
            };
        case PalettePreset::Brimstone:
            return {
                {14, 11, 16},
                {58, 17, 25},
                {142, 27, 34},
                {208, 56, 30},
                {236, 116, 34},
                {244, 190, 74},
                {247, 241, 226}
            };
        case PalettePreset::Moonlight:
            return {
                {9, 14, 26},      // abyssal midnight navy
                {21, 37, 68},     // deep Prussian indigo
                {46, 76, 116},    // twilight slate blue
                {98, 136, 170},   // silvery sea-mist blue
                {168, 194, 214},  // pale lunar silver
                {242, 214, 146},  // warm ship-lantern gold
                {246, 242, 231}   // moonlit pearl / archival paper
            };
    }
    return {{20, 19, 24}, {245, 241, 232}};
}

inline RgbImage8 applyDithering(const RenderImage& src, const DitherOptions& opt) {
    const int W = src.width;
    const int H = src.height;
    const int dot = std::max(1, opt.dotScale);
    const int gw = (W + dot - 1) / dot;
    const int gh = (H + dot - 1) / dot;

    const auto palette = getPaletteColors(opt.palette);
    const bool isMono = (palette.size() == 2);
    const bool darkBg = isDarkBackgroundPalette(opt.palette);
    const uint8_t bgIdx = darkBg ? 0 : static_cast<uint8_t>(palette.size() - 1);

    std::vector<std::array<float, 3>> palF(palette.size());
    for (size_t i = 0; i < palette.size(); ++i) {
        palF[i] = {
            palette[i].r / 255.0f,
            palette[i].g / 255.0f,
            palette[i].b / 255.0f
        };
    }

    std::vector<float> buf(static_cast<size_t>(gw) * static_cast<size_t>(gh) * 3, 0.0f);
    std::vector<uint8_t> cellMask(static_cast<size_t>(gw) * static_cast<size_t>(gh), 0);

    for (int gy = 0; gy < gh; ++gy) {
        int y0 = gy * dot;
        int y1 = std::min(H, y0 + dot);
        for (int gx = 0; gx < gw; ++gx) {
            int x0 = gx * dot;
            int x1 = std::min(W, x0 + dot);
            float sr = 0.0f, sg = 0.0f, sb = 0.0f;
            int count = 0;
            int fgCount = 0;
            for (int y = y0; y < y1; ++y) {
                size_t rowOff = static_cast<size_t>(y) * static_cast<size_t>(W);
                for (int x = x0; x < x1; ++x) {
                    size_t idx = rowOff + static_cast<size_t>(x);
                    sr += src.rgb[idx * 3 + 0];
                    sg += src.rgb[idx * 3 + 1];
                    sb += src.rgb[idx * 3 + 2];
                    fgCount += src.mask[idx];
                    ++count;
                }
            }
            float inv = 1.0f / static_cast<float>(std::max(1, count));
            size_t gidx = static_cast<size_t>(gy) * static_cast<size_t>(gw) + static_cast<size_t>(gx);

            float r = std::clamp(sr * inv, 0.0f, 1.0f);
            float g = std::clamp(sg * inv, 0.0f, 1.0f);
            float b = std::clamp(sb * inv, 0.0f, 1.0f);

            if (opt.gamma != 1.0) {
                float gm = static_cast<float>(opt.gamma);
                r = std::pow(r, gm);
                g = std::pow(g, gm);
                b = std::pow(b, gm);
            }

            if (isMono) {
                float luma = 0.299f * r + 0.587f * g + 0.114f * b;
                buf[gidx * 3 + 0] = luma;
                buf[gidx * 3 + 1] = luma;
                buf[gidx * 3 + 2] = luma;
            } else {
                if (fgCount == 0) {
                    buf[gidx * 3 + 0] = palF[bgIdx][0];
                    buf[gidx * 3 + 1] = palF[bgIdx][1];
                    buf[gidx * 3 + 2] = palF[bgIdx][2];
                } else {
                    buf[gidx * 3 + 0] = r;
                    buf[gidx * 3 + 1] = g;
                    buf[gidx * 3 + 2] = b;
                }
            }
            cellMask[gidx] = (fgCount > 0) ? 1 : 0;
        }
    }

    std::vector<uint8_t> indices(static_cast<size_t>(gw) * static_cast<size_t>(gh), bgIdx);

    auto findNearest = [&](float r, float g, float b) -> uint8_t {
        if (isMono) {
            return (r >= 0.5f) ? 1 : 0;
        }
        uint8_t best = 0;
        float bestDist = 1e9f;
        for (size_t i = 0; i < palF.size(); ++i) {
            float dr = r - palF[i][0];
            float dg = g - palF[i][1];
            float db = b - palF[i][2];
            float d = 0.30f * dr * dr + 0.59f * dg * dg + 0.11f * db * db;
            if (d < bestDist) {
                bestDist = d;
                best = static_cast<uint8_t>(i);
            }
        }
        return best;
    };

    if (opt.method == DitherMethod::Bayer8) {
        static constexpr int bayer8[8][8] = {
            { 0, 32,  8, 40,  2, 34, 10, 42},
            {48, 16, 56, 24, 50, 18, 58, 26},
            {12, 44,  4, 36, 14, 46,  6, 38},
            {60, 28, 52, 20, 62, 30, 54, 22},
            { 3, 35, 11, 43,  1, 33,  9, 41},
            {51, 19, 59, 27, 49, 17, 57, 25},
            {15, 47,  7, 39, 13, 45,  5, 37},
            {63, 31, 55, 23, 61, 29, 53, 21}
        };

        for (int y = 0; y < gh; ++y) {
            for (int x = 0; x < gw; ++x) {
                size_t idx = static_cast<size_t>(y) * static_cast<size_t>(gw) + static_cast<size_t>(x);
                if (cellMask[idx] == 0) {
                    indices[idx] = bgIdx;
                    continue;
                }
                float t = (bayer8[y & 7][x & 7] + 0.5f) / 64.0f - 0.5f;
                if (isMono) {
                    indices[idx] = (buf[idx * 3 + 0] + t >= 0.5f) ? 1 : 0;
                } else {
                    float spread = 0.30f;
                    float r = std::clamp(buf[idx * 3 + 0] + t * spread, 0.0f, 1.0f);
                    float g = std::clamp(buf[idx * 3 + 1] + t * spread, 0.0f, 1.0f);
                    float b = std::clamp(buf[idx * 3 + 2] + t * spread, 0.0f, 1.0f);
                    indices[idx] = findNearest(r, g, b);
                }
            }
        }
    } else {
        struct Tap { int dx; int dy; float w; };
        std::vector<Tap> kernel;

        switch (opt.method) {
            case DitherMethod::Atkinson:
                kernel = {
                    { 1, 0, 1.0f / 8.0f}, { 2, 0, 1.0f / 8.0f},
                    {-1, 1, 1.0f / 8.0f}, { 0, 1, 1.0f / 8.0f}, { 1, 1, 1.0f / 8.0f},
                    { 0, 2, 1.0f / 8.0f}
                };
                break;
            case DitherMethod::FloydSteinberg:
                kernel = {
                    { 1, 0, 7.0f / 16.0f},
                    {-1, 1, 3.0f / 16.0f}, { 0, 1, 5.0f / 16.0f}, { 1, 1, 1.0f / 16.0f}
                };
                break;
            case DitherMethod::JJN:
                kernel = {
                    { 1, 0, 7.0f / 48.0f}, { 2, 0, 5.0f / 48.0f},
                    {-2, 1, 3.0f / 48.0f}, {-1, 1, 5.0f / 48.0f}, { 0, 1, 7.0f / 48.0f},
                    { 1, 1, 5.0f / 48.0f}, { 2, 1, 3.0f / 48.0f},
                    {-2, 2, 1.0f / 48.0f}, {-1, 2, 3.0f / 48.0f}, { 0, 2, 5.0f / 48.0f},
                    { 1, 2, 3.0f / 48.0f}, { 2, 2, 1.0f / 48.0f}
                };
                break;
            case DitherMethod::Stucki:
                kernel = {
                    { 1, 0, 8.0f / 42.0f}, { 2, 0, 4.0f / 42.0f},
                    {-2, 1, 2.0f / 42.0f}, {-1, 1, 4.0f / 42.0f}, { 0, 1, 8.0f / 42.0f},
                    { 1, 1, 4.0f / 42.0f}, { 2, 1, 2.0f / 42.0f},
                    {-2, 2, 1.0f / 42.0f}, {-1, 2, 2.0f / 42.0f}, { 0, 2, 4.0f / 42.0f},
                    { 1, 2, 2.0f / 42.0f}, { 2, 2, 1.0f / 42.0f}
                };
                break;
            case DitherMethod::Bayer8:
                break;
        }

        for (int y = 0; y < gh; ++y) {
            bool rev = opt.serpentine && ((y & 1) == 1);
            int xStart = rev ? (gw - 1) : 0;
            int xEnd = rev ? -1 : gw;
            int xStep = rev ? -1 : 1;

            for (int x = xStart; x != xEnd; x += xStep) {
                size_t idx = static_cast<size_t>(y) * static_cast<size_t>(gw) + static_cast<size_t>(x);

                if (cellMask[idx] == 0) {
                    indices[idx] = bgIdx;
                    continue;
                }

                float oldR = buf[idx * 3 + 0];
                float oldG = buf[idx * 3 + 1];
                float oldB = buf[idx * 3 + 2];

                uint8_t chosen = findNearest(oldR, oldG, oldB);
                indices[idx] = chosen;

                float newR, newG, newB;
                if (isMono) {
                    float q = (chosen == 1) ? 1.0f : 0.0f;
                    newR = newG = newB = q;
                } else {
                    newR = palF[chosen][0];
                    newG = palF[chosen][1];
                    newB = palF[chosen][2];
                }

                float errR = oldR - newR;
                float errG = oldG - newG;
                float errB = oldB - newB;

                if (!isMono) {
                    errR = std::clamp(errR, -0.45f, 0.45f);
                    errG = std::clamp(errG, -0.45f, 0.45f);
                    errB = std::clamp(errB, -0.45f, 0.45f);
                }

                for (const auto& tap : kernel) {
                    int nx = x + (rev ? -tap.dx : tap.dx);
                    int ny = y + tap.dy;
                    if (nx < 0 || nx >= gw || ny < 0 || ny >= gh) continue;
                    size_t nIdx = static_cast<size_t>(ny) * static_cast<size_t>(gw) + static_cast<size_t>(nx);
                    if (cellMask[nIdx] == 0) continue;
                    buf[nIdx * 3 + 0] += errR * tap.w;
                    buf[nIdx * 3 + 1] += errG * tap.w;
                    buf[nIdx * 3 + 2] += errB * tap.w;
                }
            }
        }
    }

    RgbImage8 out;
    out.width = W;
    out.height = H;
    out.pixels.resize(static_cast<size_t>(W) * static_cast<size_t>(H) * 3);

    for (int y = 0; y < H; ++y) {
        int gy = y / dot;
        size_t outRow = static_cast<size_t>(y) * static_cast<size_t>(W);
        size_t gridRow = static_cast<size_t>(gy) * static_cast<size_t>(gw);
        for (int x = 0; x < W; ++x) {
            int gx = x / dot;
            RGB8 c = palette[indices[gridRow + static_cast<size_t>(gx)]];
            size_t oidx = (outRow + static_cast<size_t>(x)) * 3;
            out.pixels[oidx + 0] = c.r;
            out.pixels[oidx + 1] = c.g;
            out.pixels[oidx + 2] = c.b;
        }
    }

    return out;
}

} // namespace super_dither
