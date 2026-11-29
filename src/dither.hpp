#pragma once

#include "watermark_core.hpp"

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
    Bayer8,
    Modulation, // Topographic luminance-displaced scanline halftone + gritty Bayer shadow dither
    BlueNoise,  // High-frequency organic blue-noise threshold mask (zero grid/worm artifacts)
    Halftone,   // Rotated AM circular halftone dot screen (multi-angle rosette for color palettes)
    Crosshatch  // Sobel contour-aligned copperplate directional crosshatching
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
    Moonlight, // 7-color nocturnal shin-hanga indigo & lunar pearl
    Marathon,  // 5-tone cyber-engraving (void black, deep crimson, signal red, glitch red, stark white)
    Solar,     // 7-color celestial chiaroscuro (storm obsidian, twilight slate, bronze, amber, liquid gold, flare gold, sun-core white)
    Pastel     // 7-color soft archival risograph pastel (plum shadow, fawn cocoa, apricot peach, blush pink, sage mint, periwinkle sky, warm cream)
};

inline bool isDarkBackgroundPalette(PalettePreset preset) {
    return preset == PalettePreset::Noir ||
           preset == PalettePreset::Obsidian ||
           preset == PalettePreset::Marathon;
}

inline bool isMultiColorPalette(PalettePreset preset) {
    return preset == PalettePreset::Risograph ||
           preset == PalettePreset::Brimstone ||
           preset == PalettePreset::Moonlight ||
           preset == PalettePreset::Solar ||
           preset == PalettePreset::Pastel;
}

inline bool isOrderedRampPalette(PalettePreset preset) {
    return preset == PalettePreset::Marathon;
}

struct RGB8 {
    uint8_t r, g, b;
};

struct RgbImage8 {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels; // RGB8 row-major (width * height * 3)
};

struct IndexedImage8 {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> indices; // palette index row-major (width * height)
};

struct DitherOptions {
    DitherMethod method = DitherMethod::Atkinson;
    PalettePreset palette = PalettePreset::Ink;
    std::vector<RGB8> customPalette; // optional 2..16 custom ink colors (overrides preset when >= 2)
    int dotScale = 2;          // 1 = native 1px dots, 2 = crisp 2x2 micro-stipple at 300+ DPI
    bool serpentine = true;    // alternating scanlines eliminate directional worms
    double gamma = 1.0;        // tonal adjustment prior to dithering
    bool glitchAccents = true; // geometric HUD edge-accent markers in modulation mode
    double animPhase = 0.0;    // [0, 1) seamless periodic loop phase for animated GIFs
    int animFrame = 0;         // discrete frame index for deterministic HUD accent flicker
    bool animated = false;     // enable periodic CRT wave scroll, shimmer & HUD flicker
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
        case PalettePreset::Marathon:
            return {
                {0, 0, 0},        // 0: pure pitch black void
                {110, 0, 0},      // 1: dark dried-blood shadow crimson
                {236, 0, 6},      // 2: saturated Marathon signal red
                {255, 18, 28},    // 3: blazing graphic red accent
                {246, 224, 224}   // 4: warm glowing highlight white
            };
        case PalettePreset::Solar:
            return {
                {8, 10, 18},      // 0: deep storm-void obsidian indigo
                {34, 34, 48},     // 1: brooding cathedral-cloud twilight slate
                {108, 70, 32},    // 2: burnished antique bronze
                {188, 128, 42},   // 3: sacred golden amber
                {238, 188, 78},   // 4: radiant liquid sunlight gold
                {255, 224, 118},  // 5: blazing solar-flare HUD gold
                {254, 250, 238}   // 6: blinding heavenly sun-core white
            };
        case PalettePreset::Pastel:
            return {
                {58, 48, 66},     // 0: soft plum-charcoal shadow
                {142, 98, 86},    // 1: warm cocoa-rose fawn shadow
                {222, 158, 134},  // 2: soft apricot-fawn peach
                {242, 192, 206},  // 3: delicate blush petal pink
                {156, 194, 166},  // 4: soft sage meadow mint
                {184, 206, 234},  // 5: dreamy periwinkle-lavender sky mist
                {250, 245, 236}   // 6: warm archival cream paper
            };
    }
    return {{20, 19, 24}, {245, 241, 232}};
}

inline std::vector<RGB8> resolvePaletteColors(const DitherOptions& opt) {
    if (opt.customPalette.size() >= 2) {
        std::vector<RGB8> pal = opt.customPalette;
        if (pal.size() > 16) pal.resize(16);
        return pal;
    }
    return getPaletteColors(opt.palette);
}

inline IndexedImage8 applyDitheringIndexed(const RenderImage& src, const DitherOptions& opt) {
    const int W = src.width;
    const int H = src.height;
    const int dot = std::max(1, opt.dotScale);
    const int gw = (W + dot - 1) / dot;
    const int gh = (H + dot - 1) / dot;

    const bool hasCustom = (opt.customPalette.size() >= 2);
    const auto palette = resolvePaletteColors(opt);
    const bool isMono = (palette.size() == 2);
    const bool isRamp = (!hasCustom && isOrderedRampPalette(opt.palette));
    const bool darkBg = hasCustom ? false : isDarkBackgroundPalette(opt.palette);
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

            if (isMono || isRamp) {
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

    // Always-on invisible provenance embedding across all dither algorithms and future pipelines
    {
        size_t fgCells = 0;
        size_t midCells = 0;
        const size_t totalCells = static_cast<size_t>(gw) * static_cast<size_t>(gh);
        for (size_t i = 0; i < totalCells; ++i) {
            if (cellMask[i] == 0) continue;
            ++fgCells;
            float l = 0.299f * buf[i * 3 + 0] + 0.587f * buf[i * 3 + 1] + 0.114f * buf[i * 3 + 2];
            if (l > 0.08f && l < 0.92f) ++midCells;
        }
        const float minEnv = (fgCells > 0 && static_cast<double>(midCells) / static_cast<double>(fgCells) < 0.08)
            ? 0.35f : 0.0f;

        for (int gy = 0; gy < gh; ++gy) {
            double py = std::min(static_cast<double>(H) - 0.5, (static_cast<double>(gy) + 0.5) * static_cast<double>(dot));
            size_t rowOff = static_cast<size_t>(gy) * static_cast<size_t>(gw);
            for (int gx = 0; gx < gw; ++gx) {
                size_t gidx = rowOff + static_cast<size_t>(gx);
                if (cellMask[gidx] == 0) continue;
                double px = std::min(static_cast<double>(W) - 0.5, (static_cast<double>(gx) + 0.5) * static_cast<double>(dot));
                float r = buf[gidx * 3 + 0];
                float g = buf[gidx * 3 + 1];
                float b = buf[gidx * 3 + 2];
                float l = 0.299f * r + 0.587f * g + 0.114f * b;
                float delta = wm_detail::sampleWatermarkDelta(px, py, W, H, l, minEnv);
                if (delta != 0.0f) {
                    buf[gidx * 3 + 0] = std::clamp(r + delta, 0.0f, 1.0f);
                    buf[gidx * 3 + 1] = std::clamp(g + delta, 0.0f, 1.0f);
                    buf[gidx * 3 + 2] = std::clamp(b + delta, 0.0f, 1.0f);
                }
            }
        }
    }

    std::vector<uint8_t> indices(static_cast<size_t>(gw) * static_cast<size_t>(gh), bgIdx);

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

    // Ordered tonal stops for Marathon ramp (excludes index 3 reserved for graphic accent blocks)
    static constexpr uint8_t marathonStops[4] = {0, 1, 2, 4};
    static constexpr float marathonLevels[4] = {0.0f, 0.30f, 0.64f, 1.0f};

    auto findNearest = [&](float r, float g, float b) -> uint8_t {
        if (isMono) {
            return (r >= 0.5f) ? 1 : 0;
        }
        if (isRamp) {
            float l = std::clamp(r, 0.0f, 1.0f);
            int best = 0;
            float bestD = 1e9f;
            for (int i = 0; i < 4; ++i) {
                float d = std::abs(l - marathonLevels[i]);
                if (d < bestD) { bestD = d; best = i; }
            }
            return marathonStops[best];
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

    if (opt.method == DitherMethod::Modulation) {
        // 1. Extract luminance & compute high-detail topographic displacement field
        //    Keep blur radius very tight so every tooth, ridge, bone fissure, and rib
        //    carves steep topographic contour waves rather than flat horizontal bars!
        std::vector<float> luma(static_cast<size_t>(gw) * static_cast<size_t>(gh), 0.0f);
        for (size_t i = 0; i < luma.size(); ++i) {
            luma[i] = 0.299f * buf[i * 3 + 0] + 0.587f * buf[i * 3 + 1] + 0.114f * buf[i * 3 + 2];
        }

        const int blurRad = std::max(3, std::min(gw, gh) / 145);
        std::vector<float> tmp(luma.size(), 0.0f);
        std::vector<float> smooth(luma.size(), 0.0f);

        auto boxBlurPass = [&](const std::vector<float>& srcF, std::vector<float>& dstF, int rad) {
            for (int y = 0; y < gh; ++y) {
                size_t row = static_cast<size_t>(y) * static_cast<size_t>(gw);
                for (int x = 0; x < gw; ++x) {
                    int x0 = std::max(0, x - rad), x1 = std::min(gw - 1, x + rad);
                    float sum = 0.0f;
                    for (int k = x0; k <= x1; ++k) sum += srcF[row + static_cast<size_t>(k)];
                    tmp[row + static_cast<size_t>(x)] = sum / static_cast<float>(x1 - x0 + 1);
                }
            }
            for (int y = 0; y < gh; ++y) {
                int y0 = std::max(0, y - rad), y1 = std::min(gh - 1, y + rad);
                float inv = 1.0f / static_cast<float>(y1 - y0 + 1);
                size_t row = static_cast<size_t>(y) * static_cast<size_t>(gw);
                for (int x = 0; x < gw; ++x) {
                    float sum = 0.0f;
                    for (int k = y0; k <= y1; ++k) sum += tmp[static_cast<size_t>(k) * static_cast<size_t>(gw) + static_cast<size_t>(x)];
                    dstF[row + static_cast<size_t>(x)] = sum * inv;
                }
            }
        };
        boxBlurPass(luma, smooth, blurRad);
        std::vector<float> smooth2(luma.size(), 0.0f);
        boxBlurPass(smooth, smooth2, blurRad);

        // 2. Flowing Topographic Rutt-Etra Ribbon Modulation + Pure Gritty Bayer Shadows
        const double pitch = std::max(5.2, static_cast<double>(gh) / 142.0);
        const double animTheta = 6.283185307179586 * opt.animPhase;
        const double warpAmp = 4.65 * (opt.animated ? (1.0 + 0.14 * std::sin(animTheta)) : 1.0);
        const double scrollShift = opt.animated ? (2.0 * opt.animPhase) : 0.0; // exact 2-pitch seamless loop!
        const double rippleFreq = 6.283185307179586 / std::max(40.0, static_cast<double>(gw) * 0.11);

        auto sstep = [](double e0, double e1, double x) -> double {
            double t = std::clamp((x - e0) / (e1 - e0), 0.0, 1.0);
            return t * t * (3.0 - 2.0 * t);
        };
        auto mixd = [](double a, double b, double t) -> double {
            return a + (b - a) * t;
        };

        // Crisp 4x4 diagonal halftone matrix to pair with Bayer 8x8 for dark shadow stipple
        static constexpr int diag4[4][4] = {
            { 0,  8,  2, 10},
            {12,  4, 14,  6},
            { 3, 11,  1,  9},
            {15,  7, 13,  5}
        };

        for (int y = 0; y < gh; ++y) {
            size_t row = static_cast<size_t>(y) * static_cast<size_t>(gw);
            double crtSweep = opt.animated
                ? (0.018 * std::sin(animTheta) + 0.014 * std::sin(2.0 * animTheta - static_cast<double>(y) * 0.020))
                : 0.0;
            for (int x = 0; x < gw; ++x) {
                size_t idx = row + static_cast<size_t>(x);
                if (cellMask[idx] == 0) {
                    indices[idx] = bgIdx;
                    continue;
                }

                double L = std::clamp(static_cast<double>(luma[idx]) + crtSweep, 0.0, 1.0);
                // Smooth displacement heightfield keeps ribbon waves silky & unbroken while L preserves micro-detail
                double Ls = static_cast<double>(smooth2[idx]);
                double bayer = (bayer8[y & 7][x & 7] + 0.5) / 64.0;
                double d4 = (diag4[y & 3][x & 3] + 0.5) / 16.0;
                double ditherT = 0.65 * bayer + 0.35 * d4;

                // Topographic Rutt-Etra wave phase: bright 3D ridges sweep ribbons smoothly upward + seamless CRT drift
                double rippleAmp = opt.animated ? 0.22 : 0.14;
                double ripple = rippleAmp * std::sin(static_cast<double>(x) * rippleFreq + Ls * 2.5 - animTheta);
                double phase = (static_cast<double>(y) / pitch) + warpAmp * Ls + ripple - scrollShift;
                double wave = 0.5 + 0.5 * std::cos(phase * 6.283185307179586);

                if (!hasCustom && opt.palette == PalettePreset::Marathon) {
                    // Chiaroscuro black-crush so dark shadows fall cleanly into true #000000 void
                    double Lp = std::pow(std::clamp(L, 0.0, 1.0), 1.18);

                    if (Lp < 0.26) {
                        // Zone 1: Pure gritty dark-crimson-on-black ordered halftone (ZERO scanlines)
                        double s = Lp / 0.26;
                        if (s < 0.04) {
                            indices[idx] = 0; // pure void black
                        } else {
                            double f = (s - 0.04) / 0.96;
                            indices[idx] = (f > ditherT) ? 1 : 0;
                        }
                    } else if (Lp < 0.50) {
                        // Zone 2: Seamless transition from dark crimson stipple -> fiery red topographic waves
                        double t = (Lp - 0.26) / 0.24; // 0 .. 1
                        double wMix = sstep(0.0, 0.85, t);
                        double sig = mixd(ditherT, wave, wMix) + 0.14 * (1.0 - 0.4 * wMix) * (ditherT - 0.5);
                        double redTh = mixd(1.02, 0.14, std::pow(t, 0.90));
                        if (sig > redTh) {
                            indices[idx] = 2; // saturated Marathon signal red
                        } else if (t < 0.22 && (1.0 - t / 0.22) * 0.22 > ditherT && wave < 0.35) {
                            indices[idx] = 0; // delicate residual black stipple at deep shadow edge
                        } else {
                            indices[idx] = 1; // dark dried-blood crimson
                        }
                    } else {
                        // Zone 3: Razor-thin glowing warm-white topographic ribbons over vivid red
                        double h = std::clamp((Lp - 0.50) / 0.50, 0.0, 1.0);
                        double whiteThresh = mixd(0.95, 0.44, std::pow(h, 0.84));
                        double wJit = wave + 0.08 * (ditherT - 0.5);
                        if (wJit > whiteThresh) {
                            indices[idx] = 4; // warm glowing highlight white
                        } else if (h < 0.18 && wJit < mixd(0.14, 0.0, h / 0.18)) {
                            indices[idx] = 1; // subtle crimson depth at lower-highlight troughs
                        } else {
                            indices[idx] = 2; // saturated Marathon signal red trough
                        }
                    }
                } else if (!hasCustom && opt.palette == PalettePreset::Moonlight) {
                    // Nocturnal Moonlight Rutt-Etra Modulation:
                    // Deep abyssal navy -> Prussian indigo Bayer stipple -> twilight slate/sea-mist waves
                    // -> luminous pale lunar silver & pearl-white highlight ribbons (+ warm lantern-gold preservation!)
                    double Lp = std::pow(std::clamp(L, 0.0, 1.0), 1.12);
                    float srcR = buf[idx * 3 + 0];
                    float srcB = buf[idx * 3 + 2];
                    bool isWarmBeacon = (srcR - srcB > 0.12f) && (L > 0.36);

                    if (isWarmBeacon && wave > 0.22) {
                        indices[idx] = (L > 0.78 && wave > 0.68) ? 6 : 5; // warm lighthouse lantern gold / pearl core
                    } else if (Lp < 0.22) {
                        // Zone 1: Abyssal midnight navy + Prussian indigo Bayer stipple (no horizontal bars!)
                        double s = Lp / 0.22;
                        if (s < 0.05) {
                            indices[idx] = 0; // abyssal midnight navy
                        } else {
                            double f = (s - 0.05) / 0.95;
                            indices[idx] = (f > ditherT) ? 1 : 0;
                        }
                    } else if (Lp < 0.42) {
                        // Zone 2: Indigo stipple morphing into twilight slate-blue topographic waves
                        double t = (Lp - 0.22) / 0.20;
                        double wMix = sstep(0.0, 0.85, t);
                        double sig = mixd(ditherT, wave, wMix) + 0.14 * (1.0 - 0.35 * wMix) * (ditherT - 0.5);
                        double slateTh = mixd(0.98, 0.20, std::pow(t, 0.92));
                        if (sig > slateTh) {
                            indices[idx] = 2; // twilight slate blue
                        } else if (t < 0.24 && (1.0 - t / 0.24) * 0.25 > ditherT && wave < 0.35) {
                            indices[idx] = 0; // residual midnight navy stipple
                        } else {
                            indices[idx] = 1; // deep Prussian indigo
                        }
                    } else if (Lp < 0.66) {
                        // Zone 3: Silvery sea-mist & pale lunar silver flowing contour waves
                        double t = (Lp - 0.42) / 0.24;
                        double wJit = wave + 0.09 * (ditherT - 0.5);
                        double mistTh = mixd(0.86, 0.16, t);
                        double silvTh = mixd(1.12, 0.64, t);
                        if (wJit > silvTh) {
                            indices[idx] = 4; // pale lunar silver crest
                        } else if (wJit > mistTh) {
                            indices[idx] = 3; // silvery sea-mist blue
                        } else {
                            indices[idx] = 2; // twilight slate trough
                        }
                    } else {
                        // Zone 4: Luminous glowing moonlit pearl-white ribbons carved by silver-blue troughs
                        double h = std::clamp((Lp - 0.66) / 0.34, 0.0, 1.0);
                        double pearlTh = mixd(0.92, 0.44, std::pow(h, 0.84));
                        double wJit = wave + 0.08 * (ditherT - 0.5);
                        if (wJit > pearlTh) {
                            indices[idx] = 6; // moonlit pearl white ribbon
                        } else if (wJit > mixd(0.28, 0.12, h)) {
                            indices[idx] = 4; // pale lunar silver body
                        } else {
                            indices[idx] = 3; // silvery sea-mist trough
                        }
                    }
                } else if (!hasCustom && opt.palette == PalettePreset::Solar) {
                    // Celestial Solar Chiaroscuro Rutt-Etra Modulation:
                    // Storm obsidian -> brooding twilight slate Bayer stipple -> burnished bronze & golden amber waves
                    // -> radiant liquid sunlight gold & blinding sun-core white ribbons!
                    double Lp = std::pow(std::clamp(L, 0.0, 1.0), 1.14);
                    if (Lp < 0.22) {
                        double s = Lp / 0.22;
                        if (s < 0.05) {
                            indices[idx] = 0; // deep storm-void obsidian indigo
                        } else {
                            double f = (s - 0.05) / 0.95;
                            indices[idx] = (f > ditherT) ? 1 : 0;
                        }
                    } else if (Lp < 0.42) {
                        double t = (Lp - 0.22) / 0.20;
                        double wMix = sstep(0.0, 0.85, t);
                        double sig = mixd(ditherT, wave, wMix) + 0.14 * (1.0 - 0.35 * wMix) * (ditherT - 0.5);
                        double bronzeTh = mixd(0.98, 0.20, std::pow(t, 0.92));
                        if (sig > bronzeTh) {
                            indices[idx] = 2; // burnished antique bronze
                        } else if (t < 0.24 && (1.0 - t / 0.24) * 0.25 > ditherT && wave < 0.35) {
                            indices[idx] = 0; // residual storm obsidian stipple
                        } else {
                            indices[idx] = 1; // brooding twilight slate
                        }
                    } else if (Lp < 0.66) {
                        double t = (Lp - 0.42) / 0.24;
                        double wJit = wave + 0.09 * (ditherT - 0.5);
                        double amberTh = mixd(0.86, 0.16, t);
                        double goldTh  = mixd(1.12, 0.62, t);
                        if (wJit > goldTh) {
                            indices[idx] = 4; // radiant liquid sunlight gold crest
                        } else if (wJit > amberTh) {
                            indices[idx] = 3; // sacred golden amber
                        } else {
                            indices[idx] = 2; // burnished bronze trough
                        }
                    } else {
                        double h = std::clamp((Lp - 0.66) / 0.34, 0.0, 1.0);
                        double whiteTh = mixd(0.92, 0.42, std::pow(h, 0.84));
                        double wJit = wave + 0.08 * (ditherT - 0.5);
                        if (wJit > whiteTh) {
                            indices[idx] = 6; // blinding heavenly sun-core white ribbon
                        } else if (wJit > mixd(0.28, 0.12, h)) {
                            indices[idx] = 4; // radiant liquid sunlight gold body
                        } else {
                            indices[idx] = 3; // sacred amber trough
                        }
                    }
                } else if (isMono) {
                    double lineStrength = sstep(0.12, 0.44, L);
                    double sig = L + 0.44 * lineStrength * (wave - 0.5) + 0.24 * (1.0 - 0.55 * lineStrength) * (ditherT - 0.5);
                    indices[idx] = (sig >= 0.5) ? 1 : 0;
                } else {
                    float mod = static_cast<float>(0.76 + 0.48 * wave + 0.16 * (ditherT - 0.5));
                    float r = std::clamp(buf[idx * 3 + 0] * mod, 0.0f, 1.0f);
                    float g = std::clamp(buf[idx * 3 + 1] * mod, 0.0f, 1.0f);
                    float b = std::clamp(buf[idx * 3 + 2] * mod, 0.0f, 1.0f);
                    indices[idx] = findNearest(r, g, b);
                }
            }
        }

        // 3. Crisp geometric HUD L-bracket / square accents snapped to bright focal contours
        //    (signal red on Marathon, lantern gold on Moonlight, solar flare gold on Solar)
        if (!hasCustom && opt.glitchAccents &&
            (opt.palette == PalettePreset::Marathon ||
             opt.palette == PalettePreset::Moonlight ||
             opt.palette == PalettePreset::Solar)) {
            const uint8_t accentIdx = (opt.palette == PalettePreset::Marathon) ? 3 : 5;
            struct Candidate { int x, y; float score; };
            std::vector<Candidate> cands;
            const int step = std::max(8, gw / 64);
            const int margin = std::max(18, gw / 14);
            for (int y = margin; y < gh - margin; y += step) {
                for (int x = margin; x < gw - margin; x += step) {
                    size_t idx = static_cast<size_t>(y) * static_cast<size_t>(gw) + static_cast<size_t>(x);
                    if (cellMask[idx] == 0) continue;
                    float gx = std::abs(luma[idx + 3] - luma[idx - 3]);
                    float gy = std::abs(luma[idx + static_cast<size_t>(3 * gw)] - luma[idx - static_cast<size_t>(3 * gw)]);
                    float grad = gx + gy;
                    // Focus accents strictly along crisp bright-vs-dark focal contours
                    if (grad > 0.36f && luma[idx] > 0.26f) {
                        cands.push_back({x, y, grad * (0.6f + luma[idx])});
                    }
                }
            }
            std::sort(cands.begin(), cands.end(), [](const Candidate& a, const Candidate& b) {
                return a.score > b.score;
            });

            std::vector<std::pair<int, int>> placed;
            const int minDist = std::max(44, gw / 8);
            const int unit = std::max(4, gw / 76);
            auto paintRect = [&](int rx, int ry, int rw, int rh) {
                for (int py = std::max(0, ry); py < std::min(gh, ry + rh); ++py) {
                    for (int px = std::max(0, rx); px < std::min(gw, rx + rw); ++px) {
                        size_t pidx = static_cast<size_t>(py) * static_cast<size_t>(gw) + static_cast<size_t>(px);
                        if (cellMask[pidx] != 0) indices[pidx] = accentIdx;
                    }
                }
            };

            const size_t maxMarkers = opt.animated ? 10 : 12;
            const int flickerTick = opt.animFrame / 2; // crisp 6Hz telemetry pulse at 12 FPS
            for (size_t i = 0; i < cands.size() && placed.size() < maxMarkers; ++i) {
                const auto& c = cands[i];
                bool farEnough = true;
                for (const auto& p : placed) {
                    if (std::hypot(c.x - p.first, c.y - p.second) < minDist) {
                        farEnough = false;
                        break;
                    }
                }
                if (!farEnough) continue;

                // In animated mode, deterministically blink/cycle a couple of markers like a live HUD lock
                bool visible = true;
                if (opt.animated) {
                    uint32_t h = static_cast<uint32_t>((placed.size() * 2654435761u) ^ (static_cast<uint32_t>(flickerTick) * 2246822519u));
                    visible = ((h % 10u) < 7u);
                }

                if (visible) {
                    int shape = static_cast<int>((placed.size() + (opt.animated ? static_cast<size_t>(flickerTick / 2) : 0)) % 5);
                    if (shape == 0) {
                        // Classic L-bracket
                        paintRect(c.x, c.y, unit, unit * 3);
                        paintRect(c.x, c.y + unit * 2, unit * 2, unit);
                    } else if (shape == 1) {
                        // Inverted top-right L-bracket
                        paintRect(c.x, c.y, unit * 2, unit);
                        paintRect(c.x + unit, c.y, unit, unit * 3);
                    } else if (shape == 2) {
                        // Mirrored J-bracket
                        paintRect(c.x + unit, c.y, unit, unit * 3);
                        paintRect(c.x, c.y + unit * 2, unit * 2, unit);
                    } else if (shape == 3) {
                        // Vertical glitch bar
                        paintRect(c.x, c.y, unit, unit * 3);
                    } else {
                        // Crisp 2x2 graphic square
                        paintRect(c.x, c.y, unit * 2, unit * 2);
                    }
                }
                placed.emplace_back(c.x, c.y);
            }
        }
    } else if (opt.method == DitherMethod::Bayer8) {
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
                } else if (isRamp) {
                    float v = std::clamp(buf[idx * 3 + 0] + t * 0.34f, 0.0f, 1.0f);
                    indices[idx] = findNearest(v, v, v);
                } else {
                    float spread = 0.30f;
                    float r = std::clamp(buf[idx * 3 + 0] + t * spread, 0.0f, 1.0f);
                    float g = std::clamp(buf[idx * 3 + 1] + t * spread, 0.0f, 1.0f);
                    float b = std::clamp(buf[idx * 3 + 2] + t * spread, 0.0f, 1.0f);
                    indices[idx] = findNearest(r, g, b);
                }
            }
        }
    } else if (opt.method == DitherMethod::BlueNoise) {
        // High-frequency Interleaved Gradient Noise + R2 quasirandom golden-ratio blue-noise threshold
        // Produces organic film-like stipple with zero grid/worm artifacts and rock-steady video stability
        auto blueNoiseAt = [](int x, int y) -> float {
            double fx = static_cast<double>(x);
            double fy = static_cast<double>(y);
            double ign = std::fmod(52.9829189 * std::fmod(0.06711056 * fx + 0.00583715 * fy, 1.0), 1.0);
            // Blend with 2nd-order shifted IGN for even flatter high-frequency blue spectrum
            double ign2 = std::fmod(52.9829189 * std::fmod(0.06711056 * (fx + 5.588238) + 0.00583715 * (fy + 11.176476), 1.0), 1.0);
            // Triangular-PDF-like centered noise in [-0.5, +0.5]
            return static_cast<float>(0.5 * (ign + ign2) - 0.5);
        };

        #pragma omp parallel for schedule(static)
        for (int y = 0; y < gh; ++y) {
            for (int x = 0; x < gw; ++x) {
                size_t idx = static_cast<size_t>(y) * static_cast<size_t>(gw) + static_cast<size_t>(x);
                if (cellMask[idx] == 0) {
                    indices[idx] = bgIdx;
                    continue;
                }
                float t = blueNoiseAt(x, y);
                if (isMono) {
                    indices[idx] = (buf[idx * 3 + 0] + t >= 0.5f) ? 1 : 0;
                } else if (isRamp) {
                    float v = std::clamp(buf[idx * 3 + 0] + t * 0.42f, 0.0f, 1.0f);
                    indices[idx] = findNearest(v, v, v);
                } else {
                    float spread = 0.36f;
                    float r = std::clamp(buf[idx * 3 + 0] + t * spread, 0.0f, 1.0f);
                    float g = std::clamp(buf[idx * 3 + 1] + t * spread, 0.0f, 1.0f);
                    float b = std::clamp(buf[idx * 3 + 2] + t * spread, 0.0f, 1.0f);
                    indices[idx] = findNearest(r, g, b);
                }
            }
        }
    } else if (opt.method == DitherMethod::Halftone) {
        // Rotated AM Circular Halftone Dot Screen (45° engraving mono; multi-angle CMYK-style rosette for color)
        const double cell = std::max(5.0, static_cast<double>(std::min(gw, gh)) / 120.0);
        auto screenDot = [&](double x, double y, double angleDeg) -> double {
            double rad = angleDeg * 0.017453292519943295;
            double c = std::cos(rad);
            double s = std::sin(rad);
            double u = (x * c - y * s) / cell;
            double v = (x * s + y * c) / cell;
            double fu = u - std::floor(u) - 0.5;
            double fv = v - std::floor(v) - 0.5;
            // Normalized circular dot metric in [0, 1] (0 at cell center, 1 at corners)
            double d = std::sqrt(fu * fu + fv * fv) * 1.41421356;
            return std::clamp(d, 0.0, 1.0);
        };

        #pragma omp parallel for schedule(static)
        for (int y = 0; y < gh; ++y) {
            for (int x = 0; x < gw; ++x) {
                size_t idx = static_cast<size_t>(y) * static_cast<size_t>(gw) + static_cast<size_t>(x);
                if (cellMask[idx] == 0) {
                    indices[idx] = bgIdx;
                    continue;
                }
                if (isMono) {
                    double l = std::clamp(static_cast<double>(buf[idx * 3 + 0]), 0.0, 1.0);
                    double d = screenDot(x, y, 45.0);
                    // Ink dot grows from center in dark areas (l=0 => full ink, l=1 => pure paper)
                    double radius = std::sqrt(std::clamp(1.0 - l, 0.0, 1.0));
                    indices[idx] = (d < radius) ? 0 : 1;
                } else if (isRamp) {
                    double l = std::clamp(static_cast<double>(buf[idx * 3 + 0]), 0.0, 1.0);
                    double d = screenDot(x, y, 45.0) - 0.5;
                    float v = std::clamp(static_cast<float>(l + d * 0.42), 0.0f, 1.0f);
                    indices[idx] = findNearest(v, v, v);
                } else {
                    // Angled multi-ink screenprint rosette (15°, 75°, 0° channels)
                    double dR = screenDot(x, y, 15.0) - 0.5;
                    double dG = screenDot(x, y, 75.0) - 0.5;
                    double dB = screenDot(x, y, 0.0)  - 0.5;
                    float spread = 0.44f;
                    float r = std::clamp(buf[idx * 3 + 0] + static_cast<float>(dR) * spread, 0.0f, 1.0f);
                    float g = std::clamp(buf[idx * 3 + 1] + static_cast<float>(dG) * spread, 0.0f, 1.0f);
                    float b = std::clamp(buf[idx * 3 + 2] + static_cast<float>(dB) * spread, 0.0f, 1.0f);
                    indices[idx] = findNearest(r, g, b);
                }
            }
        }
    } else if (opt.method == DitherMethod::Crosshatch) {
        // Directional Copperplate Crosshatching guided by Sobel luminance gradients
        std::vector<float> luma(static_cast<size_t>(gw) * static_cast<size_t>(gh), 0.0f);
        for (size_t i = 0; i < luma.size(); ++i) {
            luma[i] = 0.299f * buf[i * 3 + 0] + 0.587f * buf[i * 3 + 1] + 0.114f * buf[i * 3 + 2];
        }

        // Smooth luminance slightly for stable contour tangent directions
        std::vector<float> sm(luma.size(), 0.0f);
        for (int y = 0; y < gh; ++y) {
            for (int x = 0; x < gw; ++x) {
                float s = 0.0f;
                int cnt = 0;
                for (int dy = -2; dy <= 2; ++dy) {
                    int yy = std::clamp(y + dy, 0, gh - 1);
                    for (int dx = -2; dx <= 2; ++dx) {
                        int xx = std::clamp(x + dx, 0, gw - 1);
                        s += luma[static_cast<size_t>(yy) * static_cast<size_t>(gw) + static_cast<size_t>(xx)];
                        ++cnt;
                    }
                }
                sm[static_cast<size_t>(y) * static_cast<size_t>(gw) + static_cast<size_t>(x)] = s / static_cast<float>(cnt);
            }
        }

        const double spacing = std::max(4.5, static_cast<double>(std::min(gw, gh)) / 135.0);
        const double strokeW = 0.22; // fraction of pitch

        #pragma omp parallel for schedule(static)
        for (int y = 0; y < gh; ++y) {
            for (int x = 0; x < gw; ++x) {
                size_t idx = static_cast<size_t>(y) * static_cast<size_t>(gw) + static_cast<size_t>(x);
                if (cellMask[idx] == 0) {
                    indices[idx] = bgIdx;
                    continue;
                }

                int xm = std::max(0, x - 1), xp = std::min(gw - 1, x + 1);
                int ym = std::max(0, y - 1), yp = std::min(gh - 1, y + 1);
                float gx = sm[static_cast<size_t>(y) * gw + xp] - sm[static_cast<size_t>(y) * gw + xm];
                float gy = sm[static_cast<size_t>(yp) * gw + x] - sm[static_cast<size_t>(ym) * gw + x];
                double gradMag = std::sqrt(static_cast<double>(gx * gx + gy * gy));

                // Quantize orientation gently toward dominant contour angle or classic 45° engraving angle
                double baseAngle = (gradMag > 0.015) ? (std::atan2(gy, gx) + 1.57079632679) : 0.78539816339;
                // Snap angle smoothly into 12 discrete directions to prevent noisy moire
                double snapStep = 3.14159265358979 / 12.0;
                double ang1 = std::round(baseAngle / snapStep) * snapStep;
                double ang2 = ang1 + 1.0471975512; // +60°
                double ang3 = ang1 - 1.0471975512; // -60°

                auto hatchHit = [&](double ang, double sp, double widthFrac) -> bool {
                    double p = (x * std::cos(ang) + y * std::sin(ang)) / sp;
                    double f = std::abs(p - std::round(p));
                    return f < widthFrac;
                };

                double l = std::clamp(static_cast<double>(luma[idx]), 0.0, 1.0);
                double darkness = 1.0 - l;
                bool inked = false;
                if (darkness > 0.22 && hatchHit(ang1, spacing, strokeW)) inked = true;
                if (darkness > 0.46 && hatchHit(ang2, spacing, strokeW)) inked = true;
                if (darkness > 0.68 && hatchHit(ang3, spacing * 0.85, strokeW * 1.1)) inked = true;
                if (darkness > 0.86 && hatchHit(ang1 + 1.5707963, spacing * 0.65, strokeW * 1.25)) inked = true;

                if (isMono) {
                    indices[idx] = inked ? 0 : 1;
                } else if (isRamp) {
                    float v = inked ? std::max(0.0f, luma[idx] - 0.32f) : std::min(1.0f, luma[idx] + 0.24f);
                    indices[idx] = findNearest(v, v, v);
                } else {
                    float boost = inked ? 0.68f : 1.18f;
                    float r = std::clamp(buf[idx * 3 + 0] * boost, 0.0f, 1.0f);
                    float g = std::clamp(buf[idx * 3 + 1] * boost, 0.0f, 1.0f);
                    float b = std::clamp(buf[idx * 3 + 2] * boost, 0.0f, 1.0f);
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
            case DitherMethod::Modulation:
            case DitherMethod::BlueNoise:
            case DitherMethod::Halftone:
            case DitherMethod::Crosshatch:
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
                } else if (isRamp) {
                    float q = 0.0f;
                    for (int i = 0; i < 4; ++i) {
                        if (marathonStops[i] == chosen) q = marathonLevels[i];
                    }
                    newR = newG = newB = q;
                } else {
                    newR = palF[chosen][0];
                    newG = palF[chosen][1];
                    newB = palF[chosen][2];
                }

                float errR = oldR - newR;
                float errG = oldG - newG;
                float errB = oldB - newB;

                if (!isMono && !isRamp) {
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

    IndexedImage8 out;
    out.width = W;
    out.height = H;
    out.indices.resize(static_cast<size_t>(W) * static_cast<size_t>(H));

    for (int y = 0; y < H; ++y) {
        int gy = y / dot;
        size_t outRow = static_cast<size_t>(y) * static_cast<size_t>(W);
        size_t gridRow = static_cast<size_t>(gy) * static_cast<size_t>(gw);
        for (int x = 0; x < W; ++x) {
            int gx = x / dot;
            out.indices[outRow + static_cast<size_t>(x)] = indices[gridRow + static_cast<size_t>(gx)];
        }
    }

    return out;
}

inline RgbImage8 applyDithering(const RenderImage& src, const DitherOptions& opt) {
    const auto palette = resolvePaletteColors(opt);
    IndexedImage8 idxImg = applyDitheringIndexed(src, opt);

    RgbImage8 out;
    out.width = idxImg.width;
    out.height = idxImg.height;
    out.pixels.resize(static_cast<size_t>(out.width) * static_cast<size_t>(out.height) * 3);

    for (size_t i = 0; i < idxImg.indices.size(); ++i) {
        RGB8 c = palette[idxImg.indices[i]];
        out.pixels[i * 3 + 0] = c.r;
        out.pixels[i * 3 + 1] = c.g;
        out.pixels[i * 3 + 2] = c.b;
    }

    return out;
}

} // namespace super_dither
