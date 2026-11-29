#pragma once

#include "dither.hpp"
#include "image_loader.hpp"
#include "watermark_core.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace super_dither {

struct WatermarkLayerResult {
    bool detected = false;
    bool payloadExact = false;
    std::string decodedText;
    double zScore = 0.0;
    bool inverted = false;
    std::string detail;
};

struct WatermarkVerifyResult {
    bool verified = false;
    std::string origin;
    std::string fileFormat;
    int width = 0;
    int height = 0;
    WatermarkLayerResult metadata;
    WatermarkLayerResult globalVisual;
    WatermarkLayerResult tiledVisual;
};

namespace wm_detail {

// Fast radix-2 1D FFT (in-place, N must be power of two)
inline void fft1d(std::vector<std::complex<double>>& a, bool inverse) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        double ang = (inverse ? WM_TWO_PI : -WM_TWO_PI) / static_cast<double>(len);
        std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (size_t j = 0; j < len / 2; ++j) {
                auto u = a[i + j];
                auto v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
    if (inverse) {
        double invN = 1.0 / static_cast<double>(n);
        for (auto& x : a) x *= invN;
    }
}

inline void fft2d(std::vector<std::complex<double>>& grid, int N, bool inverse) {
    std::vector<std::complex<double>> line(static_cast<size_t>(N));
    for (int y = 0; y < N; ++y) {
        size_t rowOff = static_cast<size_t>(y) * static_cast<size_t>(N);
        for (int x = 0; x < N; ++x) line[static_cast<size_t>(x)] = grid[rowOff + static_cast<size_t>(x)];
        fft1d(line, inverse);
        for (int x = 0; x < N; ++x) grid[rowOff + static_cast<size_t>(x)] = line[static_cast<size_t>(x)];
    }
    for (int x = 0; x < N; ++x) {
        for (int y = 0; y < N; ++y) line[static_cast<size_t>(y)] = grid[static_cast<size_t>(y) * static_cast<size_t>(N) + static_cast<size_t>(x)];
        fft1d(line, inverse);
        for (int y = 0; y < N; ++y) grid[static_cast<size_t>(y) * static_cast<size_t>(N) + static_cast<size_t>(x)] = line[static_cast<size_t>(y)];
    }
}

struct TiledFftPlan {
    std::vector<std::complex<double>> tileFftConj;

    TiledFftPlan() {
        const auto& core = getTiledCorePlan();
        tileFftConj.resize(core.tile.size());
        for (size_t i = 0; i < core.tile.size(); ++i) {
            tileFftConj[i] = std::complex<double>(static_cast<double>(core.tile[i]), 0.0);
        }
        fft2d(tileFftConj, TILE_SIZE, false);
        for (auto& c : tileFftConj) {
            c = std::conj(c);
        }
    }
};

inline const TiledFftPlan& getTiledFftPlan() {
    static const TiledFftPlan plan;
    return plan;
}

inline std::string toLowerCopy(std::string s) {
    for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

inline bool decodeGifFirstFrame(const std::vector<uint8_t>& data,
                                int& outW,
                                int& outH,
                                std::vector<float>& outLuma,
                                std::vector<std::string>& outComments) {
    if (data.size() < 14) return false;
    if (std::memcmp(data.data(), "GIF87a", 6) != 0 && std::memcmp(data.data(), "GIF89a", 6) != 0) {
        return false;
    }

    auto readLE16 = [&](size_t p) -> uint16_t {
        return static_cast<uint16_t>(data[p] | (static_cast<uint16_t>(data[p + 1]) << 8));
    };

    int screenW = readLE16(6);
    int screenH = readLE16(8);
    if (screenW <= 0 || screenH <= 0) return false;

    uint8_t gPacked = data[10];
    bool hasGct = (gPacked & 0x80) != 0;
    int gctCount = hasGct ? (1 << ((gPacked & 0x07) + 1)) : 0;

    size_t pos = 13;
    std::vector<uint8_t> gct;
    if (hasGct) {
        size_t gctBytes = static_cast<size_t>(gctCount) * 3;
        if (pos + gctBytes > data.size()) return false;
        gct.assign(data.begin() + static_cast<std::ptrdiff_t>(pos),
                   data.begin() + static_cast<std::ptrdiff_t>(pos + gctBytes));
        pos += gctBytes;
    }

    bool gotFrame = false;
    outW = screenW;
    outH = screenH;
    outLuma.assign(static_cast<size_t>(screenW) * static_cast<size_t>(screenH), 0.0f);

    while (pos < data.size()) {
        uint8_t intro = data[pos++];
        if (intro == 0x3B) break;
        if (intro == 0x21) {
            if (pos >= data.size()) break;
            uint8_t label = data[pos++];
            std::string comment;
            while (pos < data.size()) {
                uint8_t subLen = data[pos++];
                if (subLen == 0) break;
                if (pos + subLen > data.size()) {
                    pos = data.size();
                    break;
                }
                if (label == 0xFE) {
                    comment.append(reinterpret_cast<const char*>(data.data() + pos), subLen);
                }
                pos += subLen;
            }
            if (label == 0xFE && !comment.empty()) {
                outComments.push_back(comment);
            }
        } else if (intro == 0x2C) {
            if (pos + 9 > data.size()) break;
            int left = readLE16(pos);
            int top = readLE16(pos + 2);
            int fw = readLE16(pos + 4);
            int fh = readLE16(pos + 6);
            uint8_t lPacked = data[pos + 8];
            pos += 9;

            bool hasLct = (lPacked & 0x80) != 0;
            bool interlaced = (lPacked & 0x40) != 0;
            std::vector<uint8_t> lct;
            if (hasLct) {
                int lctCount = 1 << ((lPacked & 0x07) + 1);
                size_t lctBytes = static_cast<size_t>(lctCount) * 3;
                if (pos + lctBytes > data.size()) break;
                lct.assign(data.begin() + static_cast<std::ptrdiff_t>(pos),
                           data.begin() + static_cast<std::ptrdiff_t>(pos + lctBytes));
                pos += lctBytes;
            }

            if (pos >= data.size()) break;
            int minCodeSize = data[pos++];
            std::vector<uint8_t> lzwBytes;
            while (pos < data.size()) {
                uint8_t subLen = data[pos++];
                if (subLen == 0) break;
                if (pos + subLen > data.size()) {
                    pos = data.size();
                    break;
                }
                lzwBytes.insert(lzwBytes.end(),
                                data.begin() + static_cast<std::ptrdiff_t>(pos),
                                data.begin() + static_cast<std::ptrdiff_t>(pos + subLen));
                pos += subLen;
            }

            if (!gotFrame && minCodeSize >= 2 && minCodeSize <= 8 && fw > 0 && fh > 0) {
                const int clearCode = 1 << minCodeSize;
                const int eoiCode = clearCode + 1;
                std::vector<int> prefix(4096, -1);
                std::vector<uint8_t> suffix(4096, 0);
                std::vector<uint8_t> stack;
                stack.reserve(4096);

                auto resetTable = [&](int& codeSize, int& nextCode) {
                    codeSize = minCodeSize + 1;
                    nextCode = eoiCode + 1;
                    for (int i = 0; i < clearCode; ++i) {
                        prefix[static_cast<size_t>(i)] = -1;
                        suffix[static_cast<size_t>(i)] = static_cast<uint8_t>(i);
                    }
                };

                int codeSize = minCodeSize + 1;
                int nextCode = eoiCode + 1;
                resetTable(codeSize, nextCode);

                size_t bytePos = 0;
                uint32_t bitBuf = 0;
                int bitCount = 0;
                auto nextCodeVal = [&]() -> int {
                    while (bitCount < codeSize && bytePos < lzwBytes.size()) {
                        bitBuf |= static_cast<uint32_t>(lzwBytes[bytePos++]) << bitCount;
                        bitCount += 8;
                    }
                    if (bitCount < codeSize) return -1;
                    int code = static_cast<int>(bitBuf & ((1u << codeSize) - 1u));
                    bitBuf >>= codeSize;
                    bitCount -= codeSize;
                    return code;
                };

                std::vector<uint8_t> indices;
                indices.reserve(static_cast<size_t>(fw) * static_cast<size_t>(fh));
                int oldCode = -1;
                uint8_t firstChar = 0;

                while (indices.size() < static_cast<size_t>(fw) * static_cast<size_t>(fh)) {
                    int code = nextCodeVal();
                    if (code < 0 || code == eoiCode) break;
                    if (code == clearCode) {
                        resetTable(codeSize, nextCode);
                        oldCode = -1;
                        continue;
                    }
                    int inCode = code;
                    stack.clear();
                    if (code >= nextCode) {
                        if (oldCode < 0) break;
                        stack.push_back(firstChar);
                        code = oldCode;
                    }
                    while (code >= clearCode && code < 4096) {
                        stack.push_back(suffix[static_cast<size_t>(code)]);
                        code = prefix[static_cast<size_t>(code)];
                        if (stack.size() >= 4096) break;
                    }
                    if (code < 0 || code >= clearCode) break;
                    firstChar = suffix[static_cast<size_t>(code)];
                    stack.push_back(firstChar);

                    for (auto it = stack.rbegin(); it != stack.rend(); ++it) {
                        indices.push_back(*it);
                    }

                    if (oldCode >= 0 && nextCode < 4096) {
                        prefix[static_cast<size_t>(nextCode)] = oldCode;
                        suffix[static_cast<size_t>(nextCode)] = firstChar;
                        ++nextCode;
                        if (nextCode == (1 << codeSize) && codeSize < 12) {
                            ++codeSize;
                        }
                    }
                    oldCode = inCode;
                }

                const auto& ct = hasLct ? lct : gct;
                const int numEntries = static_cast<int>(ct.size() / 3);
                static constexpr int iStart[4] = {0, 4, 2, 1};
                static constexpr int iStep[4] = {8, 8, 4, 2};

                size_t srcIdx = 0;
                if (!interlaced) {
                    for (int y = 0; y < fh && srcIdx < indices.size(); ++y) {
                        int dy = top + y;
                        for (int x = 0; x < fw && srcIdx < indices.size(); ++x) {
                            uint8_t ci = indices[srcIdx++];
                            int dx = left + x;
                            if (dx >= 0 && dx < screenW && dy >= 0 && dy < screenH && ci < numEntries) {
                                float r = ct[static_cast<size_t>(ci) * 3 + 0] / 255.0f;
                                float g = ct[static_cast<size_t>(ci) * 3 + 1] / 255.0f;
                                float b = ct[static_cast<size_t>(ci) * 3 + 2] / 255.0f;
                                outLuma[static_cast<size_t>(dy) * static_cast<size_t>(screenW) + static_cast<size_t>(dx)] =
                                    0.299f * r + 0.587f * g + 0.114f * b;
                            }
                        }
                    }
                } else {
                    for (int pass = 0; pass < 4; ++pass) {
                        for (int y = iStart[pass]; y < fh && srcIdx < indices.size(); y += iStep[pass]) {
                            int dy = top + y;
                            for (int x = 0; x < fw && srcIdx < indices.size(); ++x) {
                                uint8_t ci = indices[srcIdx++];
                                int dx = left + x;
                                if (dx >= 0 && dx < screenW && dy >= 0 && dy < screenH && ci < numEntries) {
                                    float r = ct[static_cast<size_t>(ci) * 3 + 0] / 255.0f;
                                    float g = ct[static_cast<size_t>(ci) * 3 + 1] / 255.0f;
                                    float b = ct[static_cast<size_t>(ci) * 3 + 2] / 255.0f;
                                    outLuma[static_cast<size_t>(dy) * static_cast<size_t>(screenW) + static_cast<size_t>(dx)] =
                                        0.299f * r + 0.587f * g + 0.114f * b;
                                }
                            }
                        }
                    }
                }
                gotFrame = true;
            }
        } else {
            break;
        }
    }

    return gotFrame;
}

inline WatermarkLayerResult evaluateGlobalGrid(const std::vector<double>& grid96, const std::string& orientLabel) {
    const auto& plan = getGlobalPlan();

    double energy = 0.0;
    double corr = 0.0;
    std::array<double, PACKET_BITS> bitVotes{};

    for (int qy = 0; qy < GLOBAL_QUADS; ++qy) {
        for (int qx = 0; qx < GLOBAL_QUADS; ++qx) {
            double tl = grid96[static_cast<size_t>(2 * qy) * GLOBAL_SUB + static_cast<size_t>(2 * qx)];
            double tr = grid96[static_cast<size_t>(2 * qy) * GLOBAL_SUB + static_cast<size_t>(2 * qx + 1)];
            double bl = grid96[static_cast<size_t>(2 * qy + 1) * GLOBAL_SUB + static_cast<size_t>(2 * qx)];
            double br = grid96[static_cast<size_t>(2 * qy + 1) * GLOBAL_SUB + static_cast<size_t>(2 * qx + 1)];
            double d = (tl + br) - (tr + bl);
            double r = d / (0.06 + std::abs(d));

            size_t q = static_cast<size_t>(qy * GLOBAL_QUADS + qx);
            energy += r * r;
            corr += r * static_cast<double>(plan.expected[q]);
            bitVotes[static_cast<size_t>(plan.bitForQuad[q])] += r * static_cast<double>(plan.chip[q]);
        }
    }

    WatermarkLayerResult res;
    if (energy < 1e-12) return res;

    double z = corr / std::sqrt(energy);
    bool inv = (z < 0.0);
    double absZ = std::abs(z);
    res.zScore = absZ;
    res.inverted = inv;

    std::array<uint8_t, PACKET_BITS> decodedBits{};
    for (int b = 0; b < PACKET_BITS; ++b) {
        double v = inv ? -bitVotes[static_cast<size_t>(b)] : bitVotes[static_cast<size_t>(b)];
        decodedBits[static_cast<size_t>(b)] = (v >= 0.0) ? 1 : 0;
    }

    std::string text;
    if (decodePacketBits(decodedBits, text) && text == WATERMARK_ORIGIN && absZ >= 4.0) {
        res.detected = true;
        res.payloadExact = true;
        res.decodedText = text;
        res.detail = "exact 112-bit CRC-verified payload (" + orientLabel + ")";
    } else if (absZ >= 6.5) {
        res.detected = true;
        res.payloadExact = false;
        res.decodedText = WATERMARK_ORIGIN;
        res.detail = "high-confidence matched-filter detection (" + orientLabel + ")";
    }
    return res;
}

inline WatermarkLayerResult detectGlobalWatermark(const std::vector<float>& luma, int W, int H) {
    WatermarkLayerResult best;
    if (W < 96 || H < 96 || luma.size() != static_cast<size_t>(W) * static_cast<size_t>(H)) {
        return best;
    }

    std::vector<double> sum(GLOBAL_SUB * GLOBAL_SUB, 0.0);
    std::vector<double> cnt(GLOBAL_SUB * GLOBAL_SUB, 0.0);
    const double scaleX = static_cast<double>(GLOBAL_SUB) / static_cast<double>(W);
    const double scaleY = static_cast<double>(GLOBAL_SUB) / static_cast<double>(H);

    for (int y = 0; y < H; ++y) {
        int sy = std::min(GLOBAL_SUB - 1, static_cast<int>((static_cast<double>(y) + 0.5) * scaleY));
        size_t sRow = static_cast<size_t>(sy) * GLOBAL_SUB;
        size_t iRow = static_cast<size_t>(y) * static_cast<size_t>(W);
        for (int x = 0; x < W; ++x) {
            int sx = std::min(GLOBAL_SUB - 1, static_cast<int>((static_cast<double>(x) + 0.5) * scaleX));
            sum[sRow + static_cast<size_t>(sx)] += static_cast<double>(luma[iRow + static_cast<size_t>(x)]);
            cnt[sRow + static_cast<size_t>(sx)] += 1.0;
        }
    }

    std::vector<double> grid(GLOBAL_SUB * GLOBAL_SUB, 0.0);
    for (size_t i = 0; i < grid.size(); ++i) {
        grid[i] = (cnt[i] > 0.0) ? (sum[i] / cnt[i]) : 0.0;
    }

    best = evaluateGlobalGrid(grid, "0°");
    if (best.detected && best.payloadExact) return best;

    auto transformGrid = [&](int mode) {
        std::vector<double> out(GLOBAL_SUB * GLOBAL_SUB, 0.0);
        for (int y = 0; y < GLOBAL_SUB; ++y) {
            for (int x = 0; x < GLOBAL_SUB; ++x) {
                int ox = x, oy = y;
                switch (mode) {
                    case 1: ox = GLOBAL_SUB - 1 - y; oy = x; break;
                    case 2: ox = GLOBAL_SUB - 1 - x; oy = GLOBAL_SUB - 1 - y; break;
                    case 3: ox = y; oy = GLOBAL_SUB - 1 - x; break;
                    case 4: ox = GLOBAL_SUB - 1 - x; oy = y; break;
                    default: break;
                }
                out[static_cast<size_t>(oy) * GLOBAL_SUB + static_cast<size_t>(ox)] =
                    grid[static_cast<size_t>(y) * GLOBAL_SUB + static_cast<size_t>(x)];
            }
        }
        return out;
    };

    static const char* labels[5] = {"0°", "90°", "180°", "270°", "mirrored"};
    for (int m = 1; m <= 4; ++m) {
        auto r = evaluateGlobalGrid(transformGrid(m), labels[m]);
        if ((r.payloadExact && !best.payloadExact) ||
            (r.payloadExact == best.payloadExact && r.zScore > best.zScore)) {
            best = r;
        }
    }
    return best;
}

inline WatermarkLayerResult detectTiledAtScale(const std::vector<float>& luma, int W, int H, const std::string& scaleLabel) {
    WatermarkLayerResult res;
    if (W < 128 || H < 128 || luma.size() != static_cast<size_t>(W) * static_cast<size_t>(H)) {
        return res;
    }

    const auto& plan = getTiledCorePlan();
    const auto& fftPlan = getTiledFftPlan();

    const size_t iw = static_cast<size_t>(W) + 1;
    std::vector<double> sat((static_cast<size_t>(H) + 1) * iw, 0.0);
    for (int y = 0; y < H; ++y) {
        double rowSum = 0.0;
        size_t rCur = static_cast<size_t>(y + 1) * iw;
        size_t rPrev = static_cast<size_t>(y) * iw;
        size_t lRow = static_cast<size_t>(y) * static_cast<size_t>(W);
        for (int x = 0; x < W; ++x) {
            rowSum += static_cast<double>(luma[lRow + static_cast<size_t>(x)]);
            sat[rCur + static_cast<size_t>(x + 1)] = sat[rPrev + static_cast<size_t>(x + 1)] + rowSum;
        }
    }

    std::vector<double> foldSum(static_cast<size_t>(TILE_SIZE) * static_cast<size_t>(TILE_SIZE), 0.0);
    std::vector<double> foldCnt(static_cast<size_t>(TILE_SIZE) * static_cast<size_t>(TILE_SIZE), 0.0);
    const int rad = 8;

    for (int y = 0; y < H; ++y) {
        int y0 = std::max(0, y - rad);
        int y1 = std::min(H - 1, y + rad);
        size_t ty = static_cast<size_t>(y & (TILE_SIZE - 1));
        size_t tRow = ty * static_cast<size_t>(TILE_SIZE);
        size_t lRow = static_cast<size_t>(y) * static_cast<size_t>(W);

        for (int x = 0; x < W; ++x) {
            int x0 = std::max(0, x - rad);
            int x1 = std::min(W - 1, x + rad);
            double boxSum = sat[static_cast<size_t>(y1 + 1) * iw + static_cast<size_t>(x1 + 1)]
                          - sat[static_cast<size_t>(y0) * iw + static_cast<size_t>(x1 + 1)]
                          - sat[static_cast<size_t>(y1 + 1) * iw + static_cast<size_t>(x0)]
                          + sat[static_cast<size_t>(y0) * iw + static_cast<size_t>(x0)];
            double area = static_cast<double>((x1 - x0 + 1) * (y1 - y0 + 1));
            double hp = static_cast<double>(luma[lRow + static_cast<size_t>(x)]) - (boxSum / area);
            double sc = hp / (0.08 + std::abs(hp));

            size_t tx = static_cast<size_t>(x & (TILE_SIZE - 1));
            foldSum[tRow + tx] += sc;
            foldCnt[tRow + tx] += 1.0;
        }
    }

    std::vector<double> folded(foldSum.size(), 0.0);
    double fMean = 0.0;
    for (size_t i = 0; i < folded.size(); ++i) {
        folded[i] = (foldCnt[i] > 0.0) ? (foldSum[i] / foldCnt[i]) : 0.0;
        fMean += folded[i];
    }
    fMean /= static_cast<double>(folded.size());

    std::vector<std::complex<double>> spec(folded.size());
    for (size_t i = 0; i < folded.size(); ++i) {
        spec[i] = std::complex<double>(folded[i] - fMean, 0.0);
    }
    fft2d(spec, TILE_SIZE, false);
    for (size_t i = 0; i < spec.size(); ++i) {
        spec[i] *= fftPlan.tileFftConj[i];
    }
    fft2d(spec, TILE_SIZE, true);

    double mean = 0.0;
    double sqSum = 0.0;
    double bestAbs = -1.0;
    double bestVal = 0.0;
    int bestDx = 0, bestDy = 0;

    for (int dy = 0; dy < TILE_SIZE; ++dy) {
        size_t r = static_cast<size_t>(dy) * static_cast<size_t>(TILE_SIZE);
        for (int dx = 0; dx < TILE_SIZE; ++dx) {
            double v = spec[r + static_cast<size_t>(dx)].real();
            mean += v;
            sqSum += v * v;
            if (std::abs(v) > bestAbs) {
                bestAbs = std::abs(v);
                bestVal = v;
                bestDx = dx;
                bestDy = dy;
            }
        }
    }

    const double N = static_cast<double>(spec.size());
    mean /= N;
    double var = std::max(1e-18, (sqSum / N) - mean * mean);
    double z = (bestVal - mean) / std::sqrt(var);
    bool inv = (z < 0.0);
    double absZ = std::abs(z);

    res.zScore = absZ;
    res.inverted = inv;

    std::array<double, PACKET_BITS> bitVotes{};
    for (int qy = 0; qy < TILE_QUADS; ++qy) {
        for (int qx = 0; qx < TILE_QUADS; ++qx) {
            double qCorr = 0.0;
            for (int py = 0; py < TILE_QUAD_PX; ++py) {
                int ty = qy * TILE_QUAD_PX + py;
                int fy = (ty + bestDy) & (TILE_SIZE - 1);
                double lv = (static_cast<double>(py) + 0.5) / static_cast<double>(TILE_QUAD_PX);
                double sy = std::sin(WM_TWO_PI * lv);
                size_t fRow = static_cast<size_t>(fy) * static_cast<size_t>(TILE_SIZE);
                for (int px = 0; px < TILE_QUAD_PX; ++px) {
                    int tx = qx * TILE_QUAD_PX + px;
                    int fx = (tx + bestDx) & (TILE_SIZE - 1);
                    double lu = (static_cast<double>(px) + 0.5) / static_cast<double>(TILE_QUAD_PX);
                    double sx = std::sin(WM_TWO_PI * lu);
                    qCorr += folded[fRow + static_cast<size_t>(fx)] * (sx * sy);
                }
            }
            size_t q = static_cast<size_t>(qy * TILE_QUADS + qx);
            bitVotes[static_cast<size_t>(plan.bitForQuad[q])] += qCorr * static_cast<double>(plan.chip[q]);
        }
    }

    std::array<uint8_t, PACKET_BITS> decodedBits{};
    for (int b = 0; b < PACKET_BITS; ++b) {
        double v = inv ? -bitVotes[static_cast<size_t>(b)] : bitVotes[static_cast<size_t>(b)];
        decodedBits[static_cast<size_t>(b)] = (v >= 0.0) ? 1 : 0;
    }

    std::string text;
    if (decodePacketBits(decodedBits, text) && text == WATERMARK_ORIGIN && absZ >= 6.0) {
        res.detected = true;
        res.payloadExact = true;
        res.decodedText = text;
        res.detail = "exact 112-bit CRC-verified tiled payload (offset=" +
                     std::to_string(bestDx) + "," + std::to_string(bestDy) + ", scale=" + scaleLabel + ")";
    } else if (absZ >= 8.5) {
        res.detected = true;
        res.payloadExact = false;
        res.decodedText = WATERMARK_ORIGIN;
        res.detail = "high-confidence 2D-FFT tiled match (offset=" +
                     std::to_string(bestDx) + "," + std::to_string(bestDy) + ", scale=" + scaleLabel + ")";
    }
    return res;
}

inline std::vector<float> resampleLumaBilinear(const std::vector<float>& src, int sw, int sh, int dw, int dh) {
    std::vector<float> dst(static_cast<size_t>(dw) * static_cast<size_t>(dh), 0.0f);
    for (int y = 0; y < dh; ++y) {
        double sy = ((static_cast<double>(y) + 0.5) * static_cast<double>(sh) / static_cast<double>(dh)) - 0.5;
        int y0 = std::clamp(static_cast<int>(std::floor(sy)), 0, sh - 1);
        int y1 = std::min(sh - 1, y0 + 1);
        double fy = std::clamp(sy - y0, 0.0, 1.0);
        for (int x = 0; x < dw; ++x) {
            double sx = ((static_cast<double>(x) + 0.5) * static_cast<double>(sw) / static_cast<double>(dw)) - 0.5;
            int x0 = std::clamp(static_cast<int>(std::floor(sx)), 0, sw - 1);
            int x1 = std::min(sw - 1, x0 + 1);
            double fx = std::clamp(sx - x0, 0.0, 1.0);
            double v00 = src[static_cast<size_t>(y0) * static_cast<size_t>(sw) + static_cast<size_t>(x0)];
            double v10 = src[static_cast<size_t>(y0) * static_cast<size_t>(sw) + static_cast<size_t>(x1)];
            double v01 = src[static_cast<size_t>(y1) * static_cast<size_t>(sw) + static_cast<size_t>(x0)];
            double v11 = src[static_cast<size_t>(y1) * static_cast<size_t>(sw) + static_cast<size_t>(x1)];
            double v0 = v00 * (1.0 - fx) + v10 * fx;
            double v1 = v01 * (1.0 - fx) + v11 * fx;
            dst[static_cast<size_t>(y) * static_cast<size_t>(dw) + static_cast<size_t>(x)] =
                static_cast<float>(v0 * (1.0 - fy) + v1 * fy);
        }
    }
    return dst;
}

inline WatermarkLayerResult detectTiledWatermark(const std::vector<float>& luma, int W, int H, bool tryExtraScales) {
    auto best = detectTiledAtScale(luma, W, H, "1.0x");
    if (best.detected || !tryExtraScales) return best;

    static constexpr double scales[] = {2.0, 1.5, 0.75, 0.5};
    static const char* labels[] = {"0.5x", "0.67x", "1.33x", "2.0x"};
    for (int i = 0; i < 4; ++i) {
        int dw = static_cast<int>(std::round(static_cast<double>(W) * scales[i]));
        int dh = static_cast<int>(std::round(static_cast<double>(H) * scales[i]));
        if (dw < 160 || dh < 160 || dw > 3200 || dh > 3200) continue;
        auto scaled = resampleLumaBilinear(luma, W, H, dw, dh);
        auto r = detectTiledAtScale(scaled, dw, dh, labels[i]);
        if ((r.payloadExact && !best.payloadExact) ||
            (r.payloadExact == best.payloadExact && r.zScore > best.zScore)) {
            best = r;
        }
        if (best.detected) break;
    }
    return best;
}

inline WatermarkLayerResult inspectPngMetadata(const std::vector<uint8_t>& data) {
    WatermarkLayerResult res;
    if (data.size() < 33) return res;
    size_t pos = 8;
    while (pos + 12 <= data.size()) {
        uint32_t len = detail::readBE32(data.data() + pos);
        const char* type = reinterpret_cast<const char*>(data.data() + pos + 4);
        pos += 8;
        if (pos + len + 4 > data.size()) break;
        if (std::memcmp(type, "tEXt", 4) == 0 && len > 0) {
            const char* p = reinterpret_cast<const char*>(data.data() + pos);
            const char* nul = static_cast<const char*>(std::memchr(p, 0, len));
            if (nul) {
                std::string key(p, static_cast<size_t>(nul - p));
                std::string val(nul + 1, static_cast<size_t>((p + len) - (nul + 1)));
                if (toLowerCopy(val).find(WATERMARK_ORIGIN) != std::string::npos) {
                    res.detected = true;
                    res.payloadExact = true;
                    res.decodedText = WATERMARK_ORIGIN;
                    res.detail = "PNG tEXt[" + key + "]=\"" + val + "\"";
                    return res;
                }
            }
        } else if (std::memcmp(type, "IEND", 4) == 0) {
            break;
        }
        pos += len + 4;
    }
    return res;
}

inline WatermarkLayerResult inspectSvgMetadata(const std::vector<uint8_t>& data) {
    WatermarkLayerResult res;
    std::string text(reinterpret_cast<const char*>(data.data()), data.size());
    if (text.find("data-origin=\"super-dither\"") != std::string::npos ||
        text.find("<metadata>super-dither</metadata>") != std::string::npos) {
        res.detected = true;
        res.payloadExact = true;
        res.decodedText = WATERMARK_ORIGIN;
        res.detail = "SVG <metadata> origin tag";
    }
    return res;
}

} // namespace wm_detail

inline WatermarkVerifyResult verifyWatermarkFile(const std::string& filepath) {
    std::ifstream ifs(filepath, std::ios::binary);
    if (!ifs) {
        throw std::runtime_error("Failed to open file for watermark verification: " + filepath);
    }
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (data.empty()) {
        throw std::runtime_error("Input file is empty: " + filepath);
    }

    WatermarkVerifyResult out;
    std::vector<float> luma;
    int W = 0, H = 0;

    static constexpr uint8_t pngSig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (data.size() >= 8 && std::memcmp(data.data(), pngSig, 8) == 0) {
        out.fileFormat = "png";
        out.metadata = wm_detail::inspectPngMetadata(data);
        auto raw = detail::decodePngBytes(data);
        W = raw.width;
        H = raw.height;
        luma.resize(static_cast<size_t>(W) * static_cast<size_t>(H));
        for (size_t i = 0; i < luma.size(); ++i) {
            luma[i] = 0.299f * raw.rgb[i * 3 + 0] + 0.587f * raw.rgb[i * 3 + 1] + 0.114f * raw.rgb[i * 3 + 2];
        }
    } else if (data.size() >= 6 &&
               (std::memcmp(data.data(), "GIF87a", 6) == 0 || std::memcmp(data.data(), "GIF89a", 6) == 0)) {
        out.fileFormat = "gif";
        std::vector<std::string> comments;
        wm_detail::decodeGifFirstFrame(data, W, H, luma, comments);
        for (const auto& c : comments) {
            if (wm_detail::toLowerCopy(c).find(WATERMARK_ORIGIN) != std::string::npos) {
                out.metadata.detected = true;
                out.metadata.payloadExact = true;
                out.metadata.decodedText = WATERMARK_ORIGIN;
                out.metadata.detail = "GIF89a Comment Extension=\"" + c + "\"";
                break;
            }
        }
    } else if (data.size() >= 2 && data[0] == 'P' && (data[1] == '5' || data[1] == '6')) {
        out.fileFormat = "pnm";
        auto raw = detail::decodePnmBytes(data);
        W = raw.width;
        H = raw.height;
        luma.resize(static_cast<size_t>(W) * static_cast<size_t>(H));
        for (size_t i = 0; i < luma.size(); ++i) {
            luma[i] = 0.299f * raw.rgb[i * 3 + 0] + 0.587f * raw.rgb[i * 3 + 1] + 0.114f * raw.rgb[i * 3 + 2];
        }
    } else {
        std::string head(reinterpret_cast<const char*>(data.data()), std::min<size_t>(data.size(), 512));
        if (head.find("<svg") != std::string::npos || head.find("<?xml") != std::string::npos) {
            out.fileFormat = "svg";
            out.metadata = wm_detail::inspectSvgMetadata(data);
        } else {
            throw std::runtime_error("Unsupported file format for verification (expected PNG, GIF, SVG, or PPM/PGM)");
        }
    }

    out.width = W;
    out.height = H;

    if (!luma.empty() && W > 0 && H > 0) {
        out.globalVisual = wm_detail::detectGlobalWatermark(luma, W, H);
        bool needExtraScales = !out.globalVisual.detected;
        out.tiledVisual = wm_detail::detectTiledWatermark(luma, W, H, needExtraScales);
    }

    out.verified = out.metadata.detected || out.globalVisual.detected || out.tiledVisual.detected;
    if (out.verified) {
        out.origin = WATERMARK_ORIGIN;
    }
    return out;
}

inline std::string watermarkResultToJson(const WatermarkVerifyResult& r) {
    auto esc = [](const std::string& s) {
        std::string o;
        o.reserve(s.size() + 8);
        for (char c : s) {
            if (c == '\\') o += "\\\\";
            else if (c == '"') o += "\\\"";
            else if (c == '\n') o += "\\n";
            else if (c == '\r') o += "\\r";
            else o.push_back(c);
        }
        return o;
    };
    auto layerJson = [&](const WatermarkLayerResult& l) {
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(2)
            << "{\"detected\":" << (l.detected ? "true" : "false")
            << ",\"payloadExact\":" << (l.payloadExact ? "true" : "false")
            << ",\"decodedText\":\"" << esc(l.decodedText) << "\""
            << ",\"zScore\":" << l.zScore
            << ",\"inverted\":" << (l.inverted ? "true" : "false")
            << ",\"detail\":\"" << esc(l.detail) << "\"}";
        return oss.str();
    };

    std::ostringstream oss;
    oss << "{\"verified\":" << (r.verified ? "true" : "false")
        << ",\"origin\":\"" << esc(r.origin) << "\""
        << ",\"fileFormat\":\"" << esc(r.fileFormat) << "\""
        << ",\"width\":" << r.width
        << ",\"height\":" << r.height
        << ",\"metadata\":" << layerJson(r.metadata)
        << ",\"globalVisual\":" << layerJson(r.globalVisual)
        << ",\"tiledVisual\":" << layerJson(r.tiledVisual)
        << "}";
    return oss.str();
}

} // namespace super_dither
