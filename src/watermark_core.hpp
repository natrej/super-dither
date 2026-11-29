#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace super_dither {

inline constexpr const char* WATERMARK_ORIGIN = "super-dither";

namespace wm_detail {

inline constexpr int PAYLOAD_BYTES = 12; // "super-dither"
inline constexpr int PACKET_BYTES = 14;  // 12 ASCII bytes + 2-byte CRC-16
inline constexpr int PACKET_BITS = PACKET_BYTES * 8; // 112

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

inline std::array<uint8_t, PACKET_BITS> encodePacketBits(const char* text) {
    uint8_t pkt[PACKET_BYTES]{};
    for (int i = 0; i < PAYLOAD_BYTES; ++i) {
        pkt[i] = static_cast<uint8_t>(text[i]);
    }
    uint16_t crc = crc16Ccitt(pkt, PAYLOAD_BYTES);
    pkt[PAYLOAD_BYTES] = static_cast<uint8_t>((crc >> 8) & 0xFF);
    pkt[PAYLOAD_BYTES + 1] = static_cast<uint8_t>(crc & 0xFF);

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
    uint16_t gotCrc = static_cast<uint16_t>((static_cast<uint16_t>(pkt[PAYLOAD_BYTES]) << 8) | pkt[PAYLOAD_BYTES + 1]);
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
    std::array<float, GLOBAL_NUM_QUADS> chip{};
    std::array<float, GLOBAL_NUM_QUADS> expected{};

    GlobalPlan() {
        auto bits = encodePacketBits(WATERMARK_ORIGIN);
        std::array<int, GLOBAL_NUM_QUADS> perm{};
        for (int i = 0; i < GLOBAL_NUM_QUADS; ++i) perm[static_cast<size_t>(i)] = i;

        uint64_t rng = 0x5355504552444932ULL; // "SUPERDI2"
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

struct TiledCorePlan {
    std::array<int, TILE_NUM_QUADS> bitForQuad{};
    std::array<float, TILE_NUM_QUADS> chip{};
    std::array<float, TILE_NUM_QUADS> expected{};
    std::vector<float> tile;

    TiledCorePlan() : tile(static_cast<size_t>(TILE_SIZE) * static_cast<size_t>(TILE_SIZE), 0.0f) {
        auto bits = encodePacketBits(WATERMARK_ORIGIN);
        std::array<int, TILE_NUM_QUADS> perm{};
        for (int i = 0; i < TILE_NUM_QUADS; ++i) perm[static_cast<size_t>(i)] = i;

        uint64_t rng = 0x5355504552444933ULL; // "SUPERDI3"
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
    }
};

inline const TiledCorePlan& getTiledCorePlan() {
    static const TiledCorePlan plan;
    return plan;
}

inline float smoothstep(float e0, float e1, float x) {
    float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Compute the invisible multi-layer luminance delta at image coordinate (px, py) in a W x H output.
inline float sampleWatermarkDelta(double px, double py, int W, int H, float luma, float minEnv = 0.0f) {
    if (W < 64 || H < 64) return 0.0f;
    float env = smoothstep(0.02f, 0.11f, luma) * smoothstep(0.98f, 0.89f, luma);
    env = std::max(env, minEnv);
    if (env <= 1e-4f) return 0.0f;

    const auto& gPlan = getGlobalPlan();
    const auto& tPlan = getTiledCorePlan();

    double u = std::clamp(px / static_cast<double>(W), 0.0, 0.999999);
    double v = std::clamp(py / static_cast<double>(H), 0.0, 0.999999);
    double quf = u * static_cast<double>(GLOBAL_QUADS);
    double qvf = v * static_cast<double>(GLOBAL_QUADS);
    int qx = std::min(GLOBAL_QUADS - 1, static_cast<int>(quf));
    int qy = std::min(GLOBAL_QUADS - 1, static_cast<int>(qvf));
    double lu = quf - static_cast<double>(qx);
    double lv = qvf - static_cast<double>(qy);

    float gSign = gPlan.expected[static_cast<size_t>(qy * GLOBAL_QUADS + qx)];
    float wGlobal = GLOBAL_AMP * gSign * static_cast<float>(std::sin(WM_TWO_PI * lu) * std::sin(WM_TWO_PI * lv));

    int tx = static_cast<int>(std::floor(px)) & (TILE_SIZE - 1);
    int ty = static_cast<int>(std::floor(py)) & (TILE_SIZE - 1);
    float wTiled = TILED_AMP * tPlan.tile[static_cast<size_t>(ty) * static_cast<size_t>(TILE_SIZE) + static_cast<size_t>(tx)];

    return env * (wGlobal + wTiled);
}

} // namespace wm_detail
} // namespace super_dither
