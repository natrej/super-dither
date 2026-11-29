#pragma once

#include "math3d.hpp"
#include "renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <zlib.h>

namespace super_dither {

struct ImageInputConfig {
    int width = 2400;
    int height = 3000;
    bool drawBorder = false;
    bool darkBackground = true;
    double contrast = 1.0; // subtle tonal S-curve / contrast boost if desired
    double cropX = 0.0;    // horizontal cover-crop pan offset [-1.0, +1.0]
    double cropY = 0.0;    // vertical cover-crop pan offset [-1.0, +1.0]
};

namespace detail {

inline uint32_t readBE32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
           static_cast<uint32_t>(p[3]);
}

inline uint8_t paethPredictor(int a, int b, int c) {
    int p = a + b - c;
    int pa = std::abs(p - a);
    int pb = std::abs(p - b);
    int pc = std::abs(p - c);
    if (pa <= pb && pa <= pc) return static_cast<uint8_t>(a);
    if (pb <= pc) return static_cast<uint8_t>(b);
    return static_cast<uint8_t>(c);
}

struct RawRgbFloat {
    int width = 0;
    int height = 0;
    std::vector<float> rgb; // 3 floats per pixel in [0, 1]
};

inline RawRgbFloat decodePngBytes(const std::vector<uint8_t>& data) {
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (data.size() < 33 || std::memcmp(data.data(), sig, 8) != 0) {
        throw std::runtime_error("Invalid PNG signature");
    }

    int w = 0, h = 0;
    uint8_t bitDepth = 0, colorType = 0, interlace = 0;
    std::vector<uint8_t> palette;
    std::vector<uint8_t> idat;

    size_t pos = 8;
    while (pos + 12 <= data.size()) {
        uint32_t len = readBE32(data.data() + pos);
        const char* type = reinterpret_cast<const char*>(data.data() + pos + 4);
        pos += 8;
        if (pos + len + 4 > data.size()) break;

        if (std::memcmp(type, "IHDR", 4) == 0 && len >= 13) {
            w = static_cast<int>(readBE32(data.data() + pos));
            h = static_cast<int>(readBE32(data.data() + pos + 4));
            bitDepth = data[pos + 8];
            colorType = data[pos + 9];
            interlace = data[pos + 12];
        } else if (std::memcmp(type, "PLTE", 4) == 0) {
            palette.assign(data.begin() + static_cast<std::ptrdiff_t>(pos),
                           data.begin() + static_cast<std::ptrdiff_t>(pos + len));
        } else if (std::memcmp(type, "IDAT", 4) == 0) {
            idat.insert(idat.end(),
                        data.begin() + static_cast<std::ptrdiff_t>(pos),
                        data.begin() + static_cast<std::ptrdiff_t>(pos + len));
        } else if (std::memcmp(type, "IEND", 4) == 0) {
            break;
        }
        pos += len + 4;
    }

    if (w <= 0 || h <= 0 || idat.empty()) {
        throw std::runtime_error("Malformed PNG: missing IHDR or IDAT");
    }
    if (interlace != 0) {
        throw std::runtime_error("Interlaced (Adam7) PNGs are not supported; save as non-interlaced PNG");
    }
    if (bitDepth != 8 && bitDepth != 16) {
        throw std::runtime_error("Only 8-bit and 16-bit PNGs are supported");
    }

    int channels = 0;
    switch (colorType) {
        case 0: channels = 1; break; // Grayscale
        case 2: channels = 3; break; // RGB
        case 3: channels = 1; break; // Indexed
        case 4: channels = 2; break; // Gray + Alpha
        case 6: channels = 4; break; // RGBA
        default: throw std::runtime_error("Unsupported PNG color type");
    }

    const int bytesPerSample = (bitDepth == 16) ? 2 : 1;
    const int bpp = channels * bytesPerSample;
    const size_t rowBytes = static_cast<size_t>(w) * static_cast<size_t>(bpp);
    const size_t rawSize = static_cast<size_t>(h) * (rowBytes + 1);

    std::vector<uint8_t> raw(rawSize, 0);
    z_stream zs{};
    if (inflateInit(&zs) != Z_OK) {
        throw std::runtime_error("zlib inflateInit failed");
    }
    zs.next_in = idat.data();
    zs.avail_in = static_cast<uInt>(idat.size());
    zs.next_out = raw.data();
    zs.avail_out = static_cast<uInt>(raw.size());

    int zret = inflate(&zs, Z_FINISH);
    inflateEnd(&zs);
    if (zret != Z_STREAM_END && zret != Z_OK) {
        throw std::runtime_error("zlib PNG decompression failed");
    }

    // Unfilter PNG scanlines (None, Sub, Up, Average, Paeth)
    std::vector<uint8_t> recon(static_cast<size_t>(h) * rowBytes, 0);
    for (int y = 0; y < h; ++y) {
        const uint8_t* srcRow = raw.data() + static_cast<size_t>(y) * (rowBytes + 1);
        uint8_t filter = srcRow[0];
        const uint8_t* in = srcRow + 1;
        uint8_t* out = recon.data() + static_cast<size_t>(y) * rowBytes;
        const uint8_t* prev = (y > 0) ? (recon.data() + static_cast<size_t>(y - 1) * rowBytes) : nullptr;

        for (size_t i = 0; i < rowBytes; ++i) {
            int a = (i >= static_cast<size_t>(bpp)) ? out[i - static_cast<size_t>(bpp)] : 0;
            int b = prev ? prev[i] : 0;
            int c = (prev && i >= static_cast<size_t>(bpp)) ? prev[i - static_cast<size_t>(bpp)] : 0;
            int val = in[i];
            switch (filter) {
                case 0: break;
                case 1: val = (val + a) & 0xFF; break;
                case 2: val = (val + b) & 0xFF; break;
                case 3: val = (val + ((a + b) >> 1)) & 0xFF; break;
                case 4: val = (val + paethPredictor(a, b, c)) & 0xFF; break;
                default: throw std::runtime_error("Unknown PNG scanline filter type");
            }
            out[i] = static_cast<uint8_t>(val);
        }
    }

    RawRgbFloat img;
    img.width = w;
    img.height = h;
    img.rgb.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 3, 0.0f);

    auto readCh = [&](const uint8_t* p, int ch) -> float {
        if (bytesPerSample == 1) return p[ch] / 255.0f;
        uint16_t v = static_cast<uint16_t>((static_cast<uint16_t>(p[ch * 2]) << 8) | p[ch * 2 + 1]);
        return v / 65535.0f;
    };

    for (int y = 0; y < h; ++y) {
        const uint8_t* row = recon.data() + static_cast<size_t>(y) * rowBytes;
        for (int x = 0; x < w; ++x) {
            const uint8_t* px = row + static_cast<size_t>(x) * static_cast<size_t>(bpp);
            float r = 0.0f, g = 0.0f, b = 0.0f;
            if (colorType == 0) {
                r = g = b = readCh(px, 0);
            } else if (colorType == 2) {
                r = readCh(px, 0); g = readCh(px, 1); b = readCh(px, 2);
            } else if (colorType == 3) {
                size_t pidx = static_cast<size_t>(px[0]) * 3;
                if (pidx + 2 < palette.size()) {
                    r = palette[pidx] / 255.0f;
                    g = palette[pidx + 1] / 255.0f;
                    b = palette[pidx + 2] / 255.0f;
                }
            } else if (colorType == 4) {
                float v = readCh(px, 0), a = readCh(px, 1);
                r = g = b = v * a;
            } else if (colorType == 6) {
                float a = readCh(px, 3);
                r = readCh(px, 0) * a;
                g = readCh(px, 1) * a;
                b = readCh(px, 2) * a;
            }
            size_t outIdx = (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 3;
            img.rgb[outIdx + 0] = r;
            img.rgb[outIdx + 1] = g;
            img.rgb[outIdx + 2] = b;
        }
    }
    return img;
}

inline RawRgbFloat decodePnmBytes(const std::vector<uint8_t>& data) {
    size_t pos = 0;
    auto skipWsAndComments = [&]() {
        while (pos < data.size()) {
            if (data[pos] == '#') {
                while (pos < data.size() && data[pos] != '\n') ++pos;
            } else if (data[pos] == ' ' || data[pos] == '\t' || data[pos] == '\r' || data[pos] == '\n') {
                ++pos;
            } else {
                break;
            }
        }
    };
    auto readToken = [&]() -> std::string {
        skipWsAndComments();
        std::string tok;
        while (pos < data.size() && data[pos] > ' ' && data[pos] != '#') {
            tok.push_back(static_cast<char>(data[pos++]));
        }
        return tok;
    };

    std::string magic = readToken();
    if (magic != "P6" && magic != "P5") {
        throw std::runtime_error("Unsupported PNM format (expected P5 or P6)");
    }
    int w = std::stoi(readToken());
    int h = std::stoi(readToken());
    int maxv = std::stoi(readToken());
    if (pos < data.size()) ++pos; // single whitespace byte after header

    const int ch = (magic == "P6") ? 3 : 1;
    const size_t needed = static_cast<size_t>(w) * static_cast<size_t>(h) * static_cast<size_t>(ch);
    if (pos + needed > data.size() || maxv <= 0) {
        throw std::runtime_error("Truncated PNM pixel payload");
    }

    RawRgbFloat img;
    img.width = w;
    img.height = h;
    img.rgb.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 3, 0.0f);
    float inv = 1.0f / static_cast<float>(maxv);
    for (size_t i = 0; i < static_cast<size_t>(w) * static_cast<size_t>(h); ++i) {
        if (ch == 3) {
            img.rgb[i * 3 + 0] = data[pos + i * 3 + 0] * inv;
            img.rgb[i * 3 + 1] = data[pos + i * 3 + 1] * inv;
            img.rgb[i * 3 + 2] = data[pos + i * 3 + 2] * inv;
        } else {
            float v = data[pos + i] * inv;
            img.rgb[i * 3 + 0] = img.rgb[i * 3 + 1] = img.rgb[i * 3 + 2] = v;
        }
    }
    return img;
}

} // namespace detail

inline RenderImage loadRasterImage(const std::string& path, const ImageInputConfig& cfg) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        throw std::runtime_error("Failed to open input image: " + path);
    }
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    if (bytes.size() < 8) {
        throw std::runtime_error("Input image is too small: " + path);
    }

    detail::RawRgbFloat src;
    if (bytes[0] == 137 && bytes[1] == 80 && bytes[2] == 78 && bytes[3] == 71) {
        src = detail::decodePngBytes(bytes);
    } else if (bytes[0] == 'P' && (bytes[1] == '5' || bytes[1] == '6')) {
        src = detail::decodePnmBytes(bytes);
    } else {
        throw std::runtime_error("Unsupported image format (expected PNG, PPM P6, or PGM P5): " + path);
    }

    const int W = cfg.width;
    const int H = cfg.height;
    RenderImage out;
    out.width = W;
    out.height = H;
    out.rgb.assign(static_cast<size_t>(W) * static_cast<size_t>(H) * 3, cfg.darkBackground ? 0.0f : 1.0f);
    out.mask.assign(static_cast<size_t>(W) * static_cast<size_t>(H), 255);

    const int margin = cfg.drawBorder ? std::max(16, static_cast<int>(std::round(std::min(W, H) * 0.042))) : 0;
    const int innerX0 = margin, innerY0 = margin;
    const int innerX1 = W - margin, innerY1 = H - margin;
    const int innerW = innerX1 - innerX0;
    const int innerH = innerY1 - innerY0;

    // Aspect-preserving cover-crop resampling with pan offset [-1, +1]
    const double srcAspect = static_cast<double>(src.width) / static_cast<double>(src.height);
    const double dstAspect = static_cast<double>(innerW) / static_cast<double>(innerH);
    const double panX = std::clamp(cfg.cropX, -1.0, 1.0);
    const double panY = std::clamp(cfg.cropY, -1.0, 1.0);
    double cropX0 = 0.0, cropY0 = 0.0, cropW = src.width, cropH = src.height;
    if (srcAspect > dstAspect) {
        cropW = src.height * dstAspect;
        cropX0 = 0.5 * (src.width - cropW) * (1.0 + panX);
    } else {
        cropH = src.width / dstAspect;
        cropY0 = 0.5 * (src.height - cropH) * (1.0 + panY);
    }

    auto sampleSrc = [&](double sx, double sy, int ch) -> float {
        sx = std::clamp(sx, 0.0, static_cast<double>(src.width - 1));
        sy = std::clamp(sy, 0.0, static_cast<double>(src.height - 1));
        int x0 = static_cast<int>(std::floor(sx));
        int y0 = static_cast<int>(std::floor(sy));
        int x1 = std::min(src.width - 1, x0 + 1);
        int y1 = std::min(src.height - 1, y0 + 1);
        double fx = sx - x0;
        double fy = sy - y0;
        float v00 = src.rgb[(static_cast<size_t>(y0) * static_cast<size_t>(src.width) + static_cast<size_t>(x0)) * 3 + ch];
        float v10 = src.rgb[(static_cast<size_t>(y0) * static_cast<size_t>(src.width) + static_cast<size_t>(x1)) * 3 + ch];
        float v01 = src.rgb[(static_cast<size_t>(y1) * static_cast<size_t>(src.width) + static_cast<size_t>(x0)) * 3 + ch];
        float v11 = src.rgb[(static_cast<size_t>(y1) * static_cast<size_t>(src.width) + static_cast<size_t>(x1)) * 3 + ch];
        double top = v00 + (v10 - v00) * fx;
        double bot = v01 + (v11 - v01) * fx;
        return static_cast<float>(top + (bot - top) * fy);
    };

    #pragma omp parallel for schedule(static)
    for (int y = innerY0; y < innerY1; ++y) {
        double v = (static_cast<double>(y - innerY0) + 0.5) / static_cast<double>(innerH);
        double sy = cropY0 + v * cropH - 0.5;
        for (int x = innerX0; x < innerX1; ++x) {
            double u = (static_cast<double>(x - innerX0) + 0.5) / static_cast<double>(innerW);
            double sx = cropX0 + u * cropW - 0.5;
            size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(W) + static_cast<size_t>(x)) * 3;
            out.rgb[idx + 0] = sampleSrc(sx, sy, 0);
            out.rgb[idx + 1] = sampleSrc(sx, sy, 1);
            out.rgb[idx + 2] = sampleSrc(sx, sy, 2);
        }
    }

    if (cfg.drawBorder) {
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                if (x < innerX0 || x >= innerX1 || y < innerY0 || y >= innerY1) {
                    out.mask[static_cast<size_t>(y) * static_cast<size_t>(W) + static_cast<size_t>(x)] = 0;
                }
            }
        }
    }

    return out;
}

} // namespace super_dither
