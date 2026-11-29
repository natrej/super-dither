#pragma once

#include "dither.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace super_dither {

struct GifFrame {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> indices; // palette index per pixel (width * height)
};

namespace detail {

inline void writeLE16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

// Standalone GIF LZW compressor (RFC / GIF89a spec compliant with automatic dictionary reset)
inline std::vector<uint8_t> lzwEncodeGif(const std::vector<uint8_t>& indices, int minCodeSize) {
    const int clearCode = 1 << minCodeSize;
    const int eoiCode = clearCode + 1;
    const int maxDictSize = 4096;

    std::vector<uint8_t> subBlocked;
    uint8_t blockBuf[255];
    int blockLen = 0;

    uint32_t bitBuf = 0;
    int bitCount = 0;

    auto flushBlock = [&]() {
        if (blockLen > 0) {
            subBlocked.push_back(static_cast<uint8_t>(blockLen));
            subBlocked.insert(subBlocked.end(), blockBuf, blockBuf + blockLen);
            blockLen = 0;
        }
    };

    auto emitCode = [&](int code, int codeSize) {
        bitBuf |= (static_cast<uint32_t>(code) << bitCount);
        bitCount += codeSize;
        while (bitCount >= 8) {
            blockBuf[blockLen++] = static_cast<uint8_t>(bitBuf & 0xFF);
            bitBuf >>= 8;
            bitCount -= 8;
            if (blockLen == 255) flushBlock();
        }
    };

    // Flat trie: nextNode[node * alphabet + sym] -> child code (-1 if absent)
    const int alphabet = 1 << minCodeSize;
    std::vector<int16_t> trie(static_cast<size_t>(maxDictSize * alphabet), -1);

    int codeSize = minCodeSize + 1;
    int nextCode = eoiCode + 1;

    auto resetDict = [&]() {
        std::fill(trie.begin(), trie.end(), static_cast<int16_t>(-1));
        codeSize = minCodeSize + 1;
        nextCode = eoiCode + 1;
    };

    emitCode(clearCode, codeSize);
    if (indices.empty()) {
        emitCode(eoiCode, codeSize);
    } else {
        int prefix = static_cast<int>(indices[0]) & (alphabet - 1);
        for (size_t i = 1; i < indices.size(); ++i) {
            int k = static_cast<int>(indices[i]) & (alphabet - 1);
            int child = trie[static_cast<size_t>(prefix * alphabet + k)];
            if (child >= 0) {
                prefix = child;
            } else {
                emitCode(prefix, codeSize);
                if (nextCode < maxDictSize) {
                    trie[static_cast<size_t>(prefix * alphabet + k)] = static_cast<int16_t>(nextCode);
                    if (nextCode == (1 << codeSize) && codeSize < 12) {
                        ++codeSize;
                    }
                    ++nextCode;
                } else {
                    emitCode(clearCode, codeSize);
                    resetDict();
                }
                prefix = k;
            }
        }
        emitCode(prefix, codeSize);
        emitCode(eoiCode, codeSize);
    }

    if (bitCount > 0) {
        blockBuf[blockLen++] = static_cast<uint8_t>(bitBuf & 0xFF);
        if (blockLen == 255) flushBlock();
    }
    flushBlock();
    subBlocked.push_back(0x00); // Block terminator
    return subBlocked;
}

} // namespace detail

inline void saveAnimatedGif(const std::string& path,
                            const std::vector<GifFrame>& frames,
                            const std::vector<RGB8>& palette,
                            int fps = 12,
                            bool loopForever = true) {
    if (frames.empty()) {
        throw std::runtime_error("saveAnimatedGif: no frames to write");
    }
    const int W = frames[0].width;
    const int H = frames[0].height;
    if (W <= 0 || H <= 0 || W > 65535 || H > 65535) {
        throw std::runtime_error("saveAnimatedGif: invalid GIF dimensions");
    }

    // Power-of-two Global Color Table size (minimum 4 entries -> minCodeSize >= 2)
    int colorBits = 2;
    while ((1 << colorBits) < static_cast<int>(palette.size()) && colorBits < 8) {
        ++colorBits;
    }
    const int gctSize = 1 << colorBits;
    const uint16_t delayCs = static_cast<uint16_t>(std::max(2, static_cast<int>(std::round(100.0 / std::max(1, fps)))));

    std::vector<uint8_t> out;
    out.reserve(static_cast<size_t>(W) * static_cast<size_t>(H) * frames.size() / 3);

    // 1. GIF89a Header
    const char* hdr = "GIF89a";
    out.insert(out.end(), hdr, hdr + 6);

    // 2. Logical Screen Descriptor
    detail::writeLE16(out, static_cast<uint16_t>(W));
    detail::writeLE16(out, static_cast<uint16_t>(H));
    uint8_t packed = static_cast<uint8_t>(0x80 | ((colorBits - 1) << 4) | (colorBits - 1));
    out.push_back(packed);
    out.push_back(0x00); // background color index
    out.push_back(0x00); // pixel aspect ratio

    // 3. Global Color Table
    for (int i = 0; i < gctSize; ++i) {
        if (i < static_cast<int>(palette.size())) {
            out.push_back(palette[static_cast<size_t>(i)].r);
            out.push_back(palette[static_cast<size_t>(i)].g);
            out.push_back(palette[static_cast<size_t>(i)].b);
        } else {
            out.push_back(0);
            out.push_back(0);
            out.push_back(0);
        }
    }

    // 4. Netscape 2.0 Application Extension (infinite loop)
    if (loopForever && frames.size() > 1) {
        const uint8_t netscapeExt[] = {
            0x21, 0xFF, 0x0B,
            'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0',
            0x03, 0x01, 0x00, 0x00, 0x00
        };
        out.insert(out.end(), std::begin(netscapeExt), std::end(netscapeExt));
    }

    // 4b. GIF89a Comment Extension
    {
        const uint8_t commentExt[] = {
            0x21, 0xFE, 0x0C,
            's', 'u', 'p', 'e', 'r', '-', 'd', 'i', 't', 'h', 'e', 'r',
            0x00
        };
        out.insert(out.end(), std::begin(commentExt), std::end(commentExt));
    }

    // 5. Encoded Frames
    const int minCodeSize = std::max(2, colorBits);
    for (const auto& fr : frames) {
        if (fr.width != W || fr.height != H || fr.indices.size() != static_cast<size_t>(W) * static_cast<size_t>(H)) {
            throw std::runtime_error("saveAnimatedGif: frame dimensions mismatch");
        }

        // Graphic Control Extension
        out.push_back(0x21);
        out.push_back(0xF9);
        out.push_back(0x04);
        out.push_back(0x04); // disposal = do not dispose (overwrite full frame)
        detail::writeLE16(out, delayCs);
        out.push_back(0x00); // transparent color index (unused)
        out.push_back(0x00);

        // Image Descriptor
        out.push_back(0x2C);
        detail::writeLE16(out, 0);
        detail::writeLE16(out, 0);
        detail::writeLE16(out, static_cast<uint16_t>(W));
        detail::writeLE16(out, static_cast<uint16_t>(H));
        out.push_back(0x00); // no local color table, not interlaced

        // LZW Image Data
        out.push_back(static_cast<uint8_t>(minCodeSize));
        auto compressed = detail::lzwEncodeGif(fr.indices, minCodeSize);
        out.insert(out.end(), compressed.begin(), compressed.end());
    }

    // 6. GIF Trailer
    out.push_back(0x3B);

    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) {
        throw std::runtime_error("saveAnimatedGif: failed to open output path: " + path);
    }
    ofs.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    if (!ofs) {
        throw std::runtime_error("saveAnimatedGif: failed writing GIF data to: " + path);
    }
}

} // namespace super_dither
