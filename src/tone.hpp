#pragma once

#include "dither.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace super_dither {

struct ToneOptions {
    double exposure = 0.0;    // EV stops [-2.0, +2.0]
    double contrast = 1.0;    // pivot at 0.5 [0.2, 2.5]
    double shadows = 0.0;     // lift/crush darks [-1.0, +1.0]
    double highlights = 0.0;  // boost/recover lights [-1.0, +1.0]
    double sharpen = 0.0;     // 3x3 unsharp mask strength [0.0, 2.0]
    bool invert = false;      // invert tones prior to dithering

    bool isNeutral() const {
        return std::abs(exposure) < 1e-4 &&
               std::abs(contrast - 1.0) < 1e-4 &&
               std::abs(shadows) < 1e-4 &&
               std::abs(highlights) < 1e-4 &&
               sharpen < 1e-4 &&
               !invert;
    }
};

inline void applyToneAdjustments(RenderImage& img, const ToneOptions& opt) {
    if (opt.isNeutral() || img.width <= 0 || img.height <= 0) return;

    const int W = img.width;
    const int H = img.height;
    const size_t N = static_cast<size_t>(W) * static_cast<size_t>(H);

    // 1. Optional 3x3 Unsharp Mask before tonal shaping (crisp edges before stippling)
    if (opt.sharpen > 1e-4 && W >= 3 && H >= 3) {
        const float amount = static_cast<float>(std::clamp(opt.sharpen, 0.0, 2.5));
        std::vector<float> orig = img.rgb;

        #pragma omp parallel for schedule(static)
        for (int y = 1; y < H - 1; ++y) {
            for (int x = 1; x < W - 1; ++x) {
                size_t idx = static_cast<size_t>(y) * static_cast<size_t>(W) + static_cast<size_t>(x);
                if (img.mask[idx] == 0) continue;
                for (int c = 0; c < 3; ++c) {
                    float center = orig[idx * 3 + c];
                    float blur = (
                        orig[((static_cast<size_t>(y - 1) * W + (x - 1)) * 3) + c] * 1.0f +
                        orig[((static_cast<size_t>(y - 1) * W + x)       * 3) + c] * 2.0f +
                        orig[((static_cast<size_t>(y - 1) * W + (x + 1)) * 3) + c] * 1.0f +
                        orig[((static_cast<size_t>(y)     * W + (x - 1)) * 3) + c] * 2.0f +
                        center * 4.0f +
                        orig[((static_cast<size_t>(y)     * W + (x + 1)) * 3) + c] * 2.0f +
                        orig[((static_cast<size_t>(y + 1) * W + (x - 1)) * 3) + c] * 1.0f +
                        orig[((static_cast<size_t>(y + 1) * W + x)       * 3) + c] * 2.0f +
                        orig[((static_cast<size_t>(y + 1) * W + (x + 1)) * 3) + c] * 1.0f
                    ) / 16.0f;
                    img.rgb[idx * 3 + c] = std::clamp(center + amount * (center - blur), 0.0f, 1.0f);
                }
            }
        }
    }

    // 2. Per-pixel exposure, shadows/highlights, contrast, and optional invert
    const float expMul = static_cast<float>(std::pow(2.0, std::clamp(opt.exposure, -3.0, 3.0)));
    const float con = static_cast<float>(std::clamp(opt.contrast, 0.1, 3.0));
    const float shd = static_cast<float>(std::clamp(opt.shadows, -1.0, 1.0));
    const float hlt = static_cast<float>(std::clamp(opt.highlights, -1.0, 1.0));

    #pragma omp parallel for schedule(static)
    for (size_t i = 0; i < N; ++i) {
        if (img.mask[i] == 0) continue;
        float r = std::clamp(img.rgb[i * 3 + 0] * expMul, 0.0f, 1.0f);
        float g = std::clamp(img.rgb[i * 3 + 1] * expMul, 0.0f, 1.0f);
        float b = std::clamp(img.rgb[i * 3 + 2] * expMul, 0.0f, 1.0f);

        if (std::abs(shd) > 1e-4f || std::abs(hlt) > 1e-4f) {
            float l = std::clamp(0.299f * r + 0.587f * g + 0.114f * b, 0.0f, 1.0f);
            float wShd = (1.0f - l) * (1.0f - l);
            float wHlt = l * l;
            float delta = shd * 0.35f * wShd + hlt * 0.35f * wHlt;
            r = std::clamp(r + delta, 0.0f, 1.0f);
            g = std::clamp(g + delta, 0.0f, 1.0f);
            b = std::clamp(b + delta, 0.0f, 1.0f);
        }

        if (std::abs(con - 1.0f) > 1e-4f) {
            r = std::clamp((r - 0.5f) * con + 0.5f, 0.0f, 1.0f);
            g = std::clamp((g - 0.5f) * con + 0.5f, 0.0f, 1.0f);
            b = std::clamp((b - 0.5f) * con + 0.5f, 0.0f, 1.0f);
        }

        if (opt.invert) {
            r = 1.0f - r;
            g = 1.0f - g;
            b = 1.0f - b;
        }

        img.rgb[i * 3 + 0] = r;
        img.rgb[i * 3 + 1] = g;
        img.rgb[i * 3 + 2] = b;
    }
}

inline std::vector<RGB8> parseHexPalette(const std::string& spec) {
    std::vector<RGB8> out;
    std::stringstream ss(spec);
    std::string token;
    while (std::getline(ss, token, ',')) {
        // Trim whitespace
        size_t start = 0;
        while (start < token.size() && std::isspace(static_cast<unsigned char>(token[start]))) ++start;
        size_t end = token.size();
        while (end > start && std::isspace(static_cast<unsigned char>(token[end - 1]))) --end;
        std::string s = token.substr(start, end - start);
        if (s.empty()) continue;
        if (s[0] == '#') s = s.substr(1);
        if (s.size() == 3) {
            std::string expanded;
            for (char c : s) { expanded.push_back(c); expanded.push_back(c); }
            s = expanded;
        }
        if (s.size() != 6) {
            throw std::runtime_error("Invalid hex color in --colors: '" + token + "' (expected #RRGGBB)");
        }
        unsigned int v = std::stoul(s, nullptr, 16);
        out.push_back({
            static_cast<uint8_t>((v >> 16) & 0xFF),
            static_cast<uint8_t>((v >> 8) & 0xFF),
            static_cast<uint8_t>(v & 0xFF)
        });
        if (out.size() >= 16) break;
    }
    if (out.size() < 2) {
        throw std::runtime_error("--colors requires at least 2 comma-separated hex colors (e.g. #141318,#f5f1e8)");
    }
    return out;
}

inline std::string rgbToHex(const RGB8& c) {
    std::ostringstream oss;
    oss << '#' << std::hex << std::setfill('0')
        << std::setw(2) << static_cast<int>(c.r)
        << std::setw(2) << static_cast<int>(c.g)
        << std::setw(2) << static_cast<int>(c.b);
    return oss.str();
}

// Deterministic k-means++ dominant palette extraction sorted dark -> light
inline std::vector<RGB8> extractDominantPalette(const RenderImage& img, int k) {
    k = std::clamp(k, 2, 16);
    const size_t total = static_cast<size_t>(img.width) * static_cast<size_t>(img.height);
    if (total == 0) return {{20, 19, 24}, {245, 241, 232}};

    // Uniformly subsample up to ~8000 pixels for fast, repeatable clustering
    const size_t step = std::max<size_t>(1, total / 8000);
    std::vector<std::array<float, 3>> samples;
    samples.reserve(total / step + 1);
    for (size_t i = 0; i < total; i += step) {
        if (img.mask[i] == 0) continue;
        samples.push_back({img.rgb[i * 3 + 0], img.rgb[i * 3 + 1], img.rgb[i * 3 + 2]});
    }
    if (samples.empty()) return {{20, 19, 24}, {245, 241, 232}};

    auto dist2 = [](const std::array<float, 3>& a, const std::array<float, 3>& b) -> float {
        float dr = a[0] - b[0];
        float dg = a[1] - b[1];
        float db = a[2] - b[2];
        return 0.299f * dr * dr + 0.587f * dg * dg + 0.114f * db * db;
    };

    // Deterministic farthest-point seeding (guarantees darkest + brightest + distinct hues)
    std::vector<std::array<float, 3>> centers;
    centers.reserve(static_cast<size_t>(k));

    // Seed 0: darkest sample
    size_t darkIdx = 0;
    float minL = 1e9f;
    for (size_t i = 0; i < samples.size(); ++i) {
        float l = 0.299f * samples[i][0] + 0.587f * samples[i][1] + 0.114f * samples[i][2];
        if (l < minL) { minL = l; darkIdx = i; }
    }
    centers.push_back(samples[darkIdx]);

    std::vector<float> minD(samples.size(), 1e9f);
    while (static_cast<int>(centers.size()) < k) {
        const auto& last = centers.back();
        size_t bestIdx = 0;
        float bestDist = -1.0f;
        for (size_t i = 0; i < samples.size(); ++i) {
            float d = dist2(samples[i], last);
            if (d < minD[i]) minD[i] = d;
            if (minD[i] > bestDist) {
                bestDist = minD[i];
                bestIdx = i;
            }
        }
        centers.push_back(samples[bestIdx]);
    }

    // Lloyd k-means refinement (14 passes)
    std::vector<int> assign(samples.size(), 0);
    for (int iter = 0; iter < 14; ++iter) {
        std::vector<std::array<double, 3>> sums(static_cast<size_t>(k), {0.0, 0.0, 0.0});
        std::vector<size_t> counts(static_cast<size_t>(k), 0);

        for (size_t i = 0; i < samples.size(); ++i) {
            int best = 0;
            float bestD = 1e9f;
            for (int c = 0; c < k; ++c) {
                float d = dist2(samples[i], centers[static_cast<size_t>(c)]);
                if (d < bestD) { bestD = d; best = c; }
            }
            assign[i] = best;
            sums[static_cast<size_t>(best)][0] += samples[i][0];
            sums[static_cast<size_t>(best)][1] += samples[i][1];
            sums[static_cast<size_t>(best)][2] += samples[i][2];
            counts[static_cast<size_t>(best)]++;
        }

        for (int c = 0; c < k; ++c) {
            size_t cnt = counts[static_cast<size_t>(c)];
            if (cnt > 0) {
                double inv = 1.0 / static_cast<double>(cnt);
                centers[static_cast<size_t>(c)] = {
                    static_cast<float>(sums[static_cast<size_t>(c)][0] * inv),
                    static_cast<float>(sums[static_cast<size_t>(c)][1] * inv),
                    static_cast<float>(sums[static_cast<size_t>(c)][2] * inv)
                };
            }
        }
    }

    std::vector<RGB8> palette;
    palette.reserve(static_cast<size_t>(k));
    for (const auto& c : centers) {
        palette.push_back({
            static_cast<uint8_t>(std::clamp(std::lround(c[0] * 255.0f), 0L, 255L)),
            static_cast<uint8_t>(std::clamp(std::lround(c[1] * 255.0f), 0L, 255L)),
            static_cast<uint8_t>(std::clamp(std::lround(c[2] * 255.0f), 0L, 255L))
        });
    }

    // Sort darkest -> lightest for intuitive swatch ramps
    std::sort(palette.begin(), palette.end(), [](const RGB8& a, const RGB8& b) {
        double la = 0.299 * a.r + 0.587 * a.g + 0.114 * a.b;
        double lb = 0.299 * b.r + 0.587 * b.g + 0.114 * b.b;
        return la < lb;
    });

    return palette;
}

} // namespace super_dither
