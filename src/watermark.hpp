#pragma once

#include "dither.hpp"
#include "image_loader.hpp"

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

inline constexpr const char* WATERMARK_ORIGIN = "jertan";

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

inline constexpr int PAYLOAD_BYTES = 6;   // "jertan"
inline constexpr int PACKET_BYTES = 8;    // 6 ASCII bytes + 2-byte CRC-16
inline constexpr int PACKET_BITS = 64;

// Layer 2: Scale-invariant global grid (48x48 = 2304 smooth 2x2 Haar quads -> 96x96 sub-cells)
inline constexpr int GLOBAL_QUADS = 48;
inline constexpr int GLOBAL_SUB = GLOBAL_QUADS * 2; // 96
inline constexpr int GLOBAL_NUM_QUADS = GLOBAL_QUADS * GLOBAL_QUADS; // 2304
inline constexpr float GLOBAL_AMP = 0.030f;

// Layer 3: Crop-resistant repeating tile (256x256 px = 16x16 smooth 2x2 Haar quads, 16x16 px per quad)
inline constexpr int TILE_SIZE = 256;
inline constexpr int TILE_QUAD_PX = 16;
inline constexpr int TILE_QUADS = TILE_SIZE / TILE_QUAD_PX; // 16
inline constexpr int TILE_NUM_QUADS = TILE_QUADS * TILE_QUADS; // 256
inline constexpr float TILED_AMP = 0.032f;

inline constexpr double WM_TWO_PI = 6.283185307179586476925286766559;

inline uint64_t splitmix64(uint64_t& state) {
    uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

inline uint16_t crc16Ccitt(const uint8_t* data, size_t len) {
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i) {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int b = 0; b < 8; ++b) {
            if (crc & 0x8000) {
                crc = static_cast<uint16_t>((crc << 1) ^ 0x1021);
            } else {
                crc = static_cast<uint16_t>(crc << 1);
            }
        }
    }
    return crc;
}

inline std::array<uint8_t, PACKET_BITS> encodePacketBits(const char* text6) {
    uint8_t pkt[PACKET_BYTES]{};
    for (int i = 0; i < PAYLOAD_BYTES; ++i) {
        pkt[i] = static_cast<uint8_t>(text6[i]);
    }
    uint16_t crc = crc16Ccitt(pkt, PAYLOAD_BYTES);
    pkt[6] = static_cast<uint8_t>((crc >> 8) & 0xFF);
    pkt[7] = static_cast<uint8_t>(crc & 0xFF);

    std::array<uint8_t, PACKET_BITS> bits{};
    for (int i = 0; i < PACKET_BYTES; ++i) {
        for (int b = 0; b < 8; ++b) {
            bits[static_cast<size_t>(i * 8 + b)] = static_cast<uint8_t>((pkt[i] >> (7 - b)) & 1);
        }
    }
    return bits;
}

inline bool decodePacketBits(const std::array<uint8_t, PACKET_BITS>& bits, std::string& outText) {
    uint8_t pkt[PACKET_BYTES]{};
    for (int i = 0; i < PACKET_BYTES; ++i) {
        uint8_t v = 0;
        for (int b = 0; b < 8; ++b) {
            v = static_cast<uint8_t>((v << 1) | (bits[static_cast<size_t>(i * 8 + b)] & 1));
        }
        pkt[i] = v;
    }
    uint16_t expectedCrc = crc16Ccitt(pkt, PAYLOAD_BYTES);
    uint16_t gotCrc = static_cast<uint16_t>((static_cast<uint16_t>(pkt[6]) << 8) | pkt[7]);
    if (expectedCrc != gotCrc) {
        return false;
    }
    std::string s(PAYLOAD_BYTES, '\0');
    for (int i = 0; i < PAYLOAD_BYTES; ++i) {
        if (pkt[i] < 0x20 || pkt[i] > 0x7E) return false;
        s[static_cast<size_t>(i)] = static_cast<char>(pkt[i]);
    }
    outText = s;
    return true;
}

struct GlobalPlan {
    std::array<int, GLOBAL_NUM_QUADS> bitForQuad{};
    std::array<float, GLOBAL_NUM_QUADS> chip{};     // +-1 spreading key per quad
    std::array<float, GLOBAL_NUM_QUADS> expected{}; // chip * bitSign for "jertan"

    GlobalPlan() {
        auto bits = encodePacketBits(WATERMARK_ORIGIN);
        std::array<int, GLOBAL_NUM_QUADS> perm{};
        for (int i = 0; i < GLOBAL_NUM_QUADS; ++i) perm[static_cast<size_t>(i)] = i;

        uint64_t rng = 0x4A455254414E5F32ULL; // "JERTAN_2"
        for (int i = GLOBAL_NUM_QUADS - 1; i > 0; --i) {
            int j = static_cast<int>(splitmix64(rng) % static_cast<uint64_t>(i + 1));
            std::swap(perm[static_cast<size_t>(i)], perm[static_cast<size_t>(j)]);
        }
        for (int k = 0; k < GLOBAL_NUM_QUADS; ++k) {
            int q = perm[static_cast<size_t>(k)];
            int b = k % PACKET_BITS;
            float c = (splitmix64(rng) & 1ULL) ? 1.0f : -1.0f;
            float bs = bits[static_cast<size_t>(b)] ? 1.0f : -1.0f;
            bitForQuad[static_cast<size_t>(q)] = b;
            chip[static_cast<size_t>(q)] = c;
            expected[static_cast<size_t>(q)] = c * bs;
        }
    }
};

inline const GlobalPlan& getGlobalPlan() {
    static const GlobalPlan plan;
    return plan;
}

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
    // Rows
    for (int y = 0; y < N; ++y) {
        size_t rowOff = static_cast<size_t>(y) * static_cast<size_t>(N);
        for (int x = 0; x < N; ++x) line[static_cast<size_t>(x)] = grid[rowOff + static_cast<size_t>(x)];
        fft1d(line, inverse);
        for (int x = 0; x < N; ++x) grid[rowOff + static_cast<size_t>(x)] = line[static_cast<size_t>(x)];
    }
    // Columns
    for (int x = 0; x < N; ++x) {
        for (int y = 0; y < N; ++y) line[static_cast<size_t>(y)] = grid[static_cast<size_t>(y) * static_cast<size_t>(N) + static_cast<size_t>(x)];
        fft1d(line, inverse);
        for (int y = 0; y < N; ++y) grid[static_cast<size_t>(y) * static_cast<size_t>(N) + static_cast<size_t>(x)] = line[static_cast<size_t>(y)];
    }
}

struct TiledPlan {
    std::array<int, TILE_NUM_QUADS> bitForQuad{};
    std::array<float, TILE_NUM_QUADS> chip{};
    std::array<float, TILE_NUM_QUADS> expected{};
    std::vector<float> tile; // TILE_SIZE * TILE_SIZE smooth zero-mean template in [-1, 1]
    std::vector<std::complex<double>> tileFftConj;

    TiledPlan() : tile(static_cast<size_t>(TILE_SIZE) * static_cast<size_t>(TILE_SIZE), 0.0f) {
        auto bits = encodePacketBits(WATERMARK_ORIGIN);
        std::array<int, TILE_NUM_QUADS> perm{};
        for (int i = 0; i < TILE_NUM_QUADS; ++i) perm[static_cast<size_t>(i)] = i;

        uint64_t rng = 0x4A455254414E5F33ULL; // "JERTAN_3"
        for (int i = TILE_NUM_QUADS - 1; i > 0; --i) {
            int j = static_cast<int>(splitmix64(rng) % static_cast<uint64_t>(i + 1));
            std::swap(perm[static_cast<size_t>(i)], perm[static_cast<size_t>(j)]);
        }
        for (int k = 0; k < TILE_NUM_QUADS; ++k) {
            int q = perm[static_cast<size_t>(k)];
            int b = k % PACKET_BITS;
            float c = (splitmix64(rng) & 1ULL) ? 1.0f : -1.0f;
            float bs = bits[static_cast<size_t>(b)] ? 1.0f : -1.0f;
            bitForQuad[static_cast<size_t>(q)] = b;
            chip[static_cast<size_t>(q)] = c;
            expected[static_cast<size_t>(q)] = c * bs;
        }

        // Precompute smooth 256x256 tile basis: sin(2*pi*lu) * sin(2*pi*lv)
        for (int ty = 0; ty < TILE_SIZE; ++ty) {
            int qy = ty / TILE_QUAD_PX;
            double lv = (static_cast<double>(ty % TILE_QUAD_PX) + 0.5) / static_cast<double>(TILE_QUAD_PX);
            double sy = std::sin(WM_TWO_PI * lv);
            for (int tx = 0; tx < TILE_SIZE; ++tx) {
                int qx = tx / TILE_QUAD_PX;
                double lu = (static_cast<double>(tx % TILE_QUAD_PX) + 0.5) / static_cast<double>(TILE_QUAD_PX);
                double sx = std::sin(WM_TWO_PI * lu);
                float sign = expected[static_cast<size_t>(qy * TILE_QUADS + qx)];
                tile[static_cast<size_t>(ty) * static_cast<size_t>(TILE_SIZE) + static_cast<size_t>(tx)] =
                    static_cast<float>(sign * sx * sy);
            }
        }

        tileFftConj.resize(tile.size());
        for (size_t i = 0; i < tile.size(); ++i) {
            tileFftConj[i] = std::complex<double>(static_cast<double>(tile[i]), 0.0);
        }
        fft2d(tileFftConj, TILE_SIZE, false);
        for (auto& c : tileFftConj) {
            c = std::conj(c);
        }
    }
};

inline const TiledPlan& getTiledPlan() {
    static const TiledPlan plan;
    return plan;
}

inline float smoothstep(float e0, float e1, float x) {
    float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline std::string toLowerCopy(std::string s) {
    for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

// Standalone GIF89a/GIF87a frame-0 decoder (for --verify-watermark on .gif files)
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
        if (intro == 0x3B) break; // Trailer
        if (intro == 0x21) {      // Extension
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
                if (label == 0xFE) { // Comment Extension
                    comment.append(reinterpret_cast<const char*>(data.data() + pos), subLen);
                }
                pos += subLen;
            }
            if (label == 0xFE && !comment.empty()) {
                outComments.push_back(comment);
            }
        } else if (intro == 0x2C) { // Image Descriptor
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
                // Decode GIF LZW stream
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

    std::array<double, GLOBAL_NUM_QUADS> resp{};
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
            // Soft-clipping suppresses extreme image edges while preserving weak spread-spectrum energy
            double r = d / (0.06 + std::abs(d));

            size_t q = static_cast<size_t>(qy * GLOBAL_QUADS + qx);
            resp[q] = r;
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
        res.detail = "exact 64-bit CRC-verified payload (" + orientLabel + ")";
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

    // Resample arbitrary resolution onto canonical 96x96 sub-cell average grid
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

    // Check 0° first, then 90°/180°/270° and horizontal mirror if needed
    best = evaluateGlobalGrid(grid, "0°");
    if (best.detected && best.payloadExact) return best;

    auto transformGrid = [&](int mode) {
        std::vector<double> out(GLOBAL_SUB * GLOBAL_SUB, 0.0);
        for (int y = 0; y < GLOBAL_SUB; ++y) {
            for (int x = 0; x < GLOBAL_SUB; ++x) {
                int ox = x, oy = y;
                switch (mode) {
                    case 1: ox = GLOBAL_SUB - 1 - y; oy = x; break;                    // 90° CW
                    case 2: ox = GLOBAL_SUB - 1 - x; oy = GLOBAL_SUB - 1 - y; break;   // 180°
                    case 3: ox = y; oy = GLOBAL_SUB - 1 - x; break;                    // 270° CW
                    case 4: ox = GLOBAL_SUB - 1 - x; oy = y; break;                    // H-flip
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

    const auto& plan = getTiledPlan();

    // Fast O(W*H) integral image for 17x17 local high-pass whitening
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

    // Fold soft-clipped high-pass residual modulo TILE_SIZE x TILE_SIZE
    std::vector<double> foldSum(static_cast<size_t>(TILE_SIZE) * static_cast<size_t>(TILE_SIZE), 0.0);
    std::vector<double> foldCnt(static_cast<size_t>(TILE_SIZE) * static_cast<size_t>(TILE_SIZE), 0.0);
    const int rad = 8; // 17x17 window matches 16x16 quad scale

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

    // 2D FFT circular cross-correlation against the 256x256 "jertan" tile template
    std::vector<std::complex<double>> spec(folded.size());
    for (size_t i = 0; i < folded.size(); ++i) {
        spec[i] = std::complex<double>(folded[i] - fMean, 0.0);
    }
    fft2d(spec, TILE_SIZE, false);
    for (size_t i = 0; i < spec.size(); ++i) {
        spec[i] *= plan.tileFftConj[i];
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

    // Circularly align folded tile by (bestDx, bestDy) and decode the 64-bit CRC payload
    // Circular cross-correlation C[dy, dx] = sum_{x,y} F[y+dy, x+dx] * T[y, x]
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
        res.detail = "exact 64-bit CRC-verified tiled payload (offset=" +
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

    // If a cropped image was also resized by a common ratio, probe standard scale factors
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
    if (text.find("data-origin=\"jertan\"") != std::string::npos ||
        text.find("<metadata>jertan</metadata>") != std::string::npos ||
        text.find("origin: jertan") != std::string::npos) {
        res.detected = true;
        res.payloadExact = true;
        res.decodedText = WATERMARK_ORIGIN;
        res.detail = "SVG <metadata> origin tag";
    }
    return res;
}

} // namespace wm_detail

// Always-on invisible multi-layer spread-spectrum watermark ("jertan").
// Embedded into the pre-dither tonal image so all 9 dithering algorithms,
// PNGs, animated GIFs, and vector SVGs carry it natively with pure palettes.
inline void embedWatermark(RenderImage& img) {
    const int W = img.width;
    const int H = img.height;
    if (W < 64 || H < 64 || img.rgb.size() != static_cast<size_t>(W) * static_cast<size_t>(H) * 3) {
        return;
    }

    const auto& gPlan = wm_detail::getGlobalPlan();
    const auto& tPlan = wm_detail::getTiledPlan();
    const size_t nPix = static_cast<size_t>(W) * static_cast<size_t>(H);

    // Measure midtone coverage so pure-black/white binary graphics still get a gentle fallback floor
    size_t fgCount = 0;
    size_t midCount = 0;
    for (size_t i = 0; i < nPix; ++i) {
        if (img.mask[i] == 0) continue;
        ++fgCount;
        float l = 0.299f * img.rgb[i * 3 + 0] + 0.587f * img.rgb[i * 3 + 1] + 0.114f * img.rgb[i * 3 + 2];
        if (l > 0.08f && l < 0.92f) ++midCount;
    }
    const bool sparseMidtones = (fgCount > 0 && static_cast<double>(midCount) / static_cast<double>(fgCount) < 0.08);
    const float minEnv = sparseMidtones ? 0.35f : 0.0f;

    const double invW = 1.0 / static_cast<double>(W);
    const double invH = 1.0 / static_cast<double>(H);

    for (int y = 0; y < H; ++y) {
        double v = (static_cast<double>(y) + 0.5) * invH;
        double qvf = v * static_cast<double>(wm_detail::GLOBAL_QUADS);
        int qy = std::min(wm_detail::GLOBAL_QUADS - 1, static_cast<int>(qvf));
        double lv = qvf - static_cast<double>(qy);
        double gSinY = std::sin(wm_detail::WM_TWO_PI * lv);

        size_t tRowOff = static_cast<size_t>(y & (wm_detail::TILE_SIZE - 1)) * static_cast<size_t>(wm_detail::TILE_SIZE);
        size_t pRowOff = static_cast<size_t>(y) * static_cast<size_t>(W);

        for (int x = 0; x < W; ++x) {
            size_t idx = pRowOff + static_cast<size_t>(x);
            if (img.mask[idx] == 0) continue; // Keep archival borders spotless

            float r = img.rgb[idx * 3 + 0];
            float g = img.rgb[idx * 3 + 1];
            float b = img.rgb[idx * 3 + 2];
            float l = 0.299f * r + 0.587f * g + 0.114f * b;

            // Smooth tone envelope: zero on pure solid black/white, full strength in tonal regions
            float env = wm_detail::smoothstep(0.02f, 0.11f, l) * wm_detail::smoothstep(0.98f, 0.89f, l);
            env = std::max(env, minEnv);
            if (env <= 1e-4f) continue;

            double u = (static_cast<double>(x) + 0.5) * invW;
            double quf = u * static_cast<double>(wm_detail::GLOBAL_QUADS);
            int qx = std::min(wm_detail::GLOBAL_QUADS - 1, static_cast<int>(quf));
            double lu = quf - static_cast<double>(qx);
            double gSinX = std::sin(wm_detail::WM_TWO_PI * lu);

            float gSign = gPlan.expected[static_cast<size_t>(qy * wm_detail::GLOBAL_QUADS + qx)];
            float wGlobal = wm_detail::GLOBAL_AMP * gSign * static_cast<float>(gSinX * gSinY);

            float wTiled = wm_detail::TILED_AMP * tPlan.tile[tRowOff + static_cast<size_t>(x & (wm_detail::TILE_SIZE - 1))];

            float delta = env * (wGlobal + wTiled);
            img.rgb[idx * 3 + 0] = std::clamp(r + delta, 0.0f, 1.0f);
            img.rgb[idx * 3 + 1] = std::clamp(g + delta, 0.0f, 1.0f);
            img.rgb[idx * 3 + 2] = std::clamp(b + delta, 0.0f, 1.0f);
        }
    }
}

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
            throw std::runtime_error("Unsupported file format for watermark verification (expected PNG, GIF, SVG, or PPM/PGM)");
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
