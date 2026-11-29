#pragma once

#include "dither.hpp"

#include <cmath>
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <zlib.h>

namespace super_dither {

namespace detail {

inline void appendBE32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
}

inline void writeChunk(std::vector<uint8_t>& out,
                       const char type[4],
                       const std::vector<uint8_t>& data) {
    appendBE32(out, static_cast<uint32_t>(data.size()));
    size_t typeOffset = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());

    uLong crc = crc32(0L, Z_NULL, 0);
    crc = crc32(crc, out.data() + typeOffset, static_cast<uInt>(4 + data.size()));
    appendBE32(out, static_cast<uint32_t>(crc));
}

inline void writeTextChunk(std::vector<uint8_t>& out,
                           const std::string& key,
                           const std::string& val) {
    std::vector<uint8_t> data;
    data.reserve(key.size() + 1 + val.size());
    data.insert(data.end(), key.begin(), key.end());
    data.push_back(0);
    data.insert(data.end(), val.begin(), val.end());
    writeChunk(out, "tEXt", data);
}

} // namespace detail

inline void savePngWithDpi(const std::string& filepath,
                           const RgbImage8& img,
                           int dpi,
                           const std::string& description = "") {
    if (img.width <= 0 || img.height <= 0 ||
        img.pixels.size() != static_cast<size_t>(img.width) * static_cast<size_t>(img.height) * 3) {
        throw std::runtime_error("Invalid image dimensions or pixel buffer");
    }

    std::vector<uint8_t> png;
    static constexpr uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    png.insert(png.end(), sig, sig + 8);

    {
        std::vector<uint8_t> ihdr;
        detail::appendBE32(ihdr, static_cast<uint32_t>(img.width));
        detail::appendBE32(ihdr, static_cast<uint32_t>(img.height));
        ihdr.push_back(8);
        ihdr.push_back(2);
        ihdr.push_back(0);
        ihdr.push_back(0);
        ihdr.push_back(0);
        detail::writeChunk(png, "IHDR", ihdr);
    }

    {
        const uint32_t ppm = static_cast<uint32_t>(std::llround(static_cast<double>(dpi) / 0.0254));
        std::vector<uint8_t> phys;
        detail::appendBE32(phys, ppm);
        detail::appendBE32(phys, ppm);
        phys.push_back(1);
        detail::writeChunk(png, "pHYs", phys);
    }

    detail::writeTextChunk(png, "Software", "super-dither (C++20)");
    detail::writeTextChunk(png, "Author", "jertan");
    detail::writeTextChunk(png, "Copyright", "jertan");
    detail::writeTextChunk(png, "Origin", "jertan");
    if (!description.empty()) {
        detail::writeTextChunk(png, "Description", description);
    }

    const size_t stride = static_cast<size_t>(img.width) * 3;
    std::vector<uint8_t> raw(static_cast<size_t>(img.height) * (stride + 1));

    for (int y = 0; y < img.height; ++y) {
        size_t dstRow = static_cast<size_t>(y) * (stride + 1);
        size_t srcRow = static_cast<size_t>(y) * stride;
        raw[dstRow] = 1; // PNG Sub filter
        for (size_t i = 0; i < stride; ++i) {
            uint8_t cur = img.pixels[srcRow + i];
            uint8_t left = (i >= 3) ? img.pixels[srcRow + i - 3] : 0;
            raw[dstRow + 1 + i] = static_cast<uint8_t>(cur - left);
        }
    }

    uLongf compSize = compressBound(static_cast<uLong>(raw.size()));
    std::vector<uint8_t> compressed(compSize);
    int zret = compress2(compressed.data(), &compSize, raw.data(),
                         static_cast<uLong>(raw.size()), Z_BEST_COMPRESSION);
    if (zret != Z_OK) {
        throw std::runtime_error("zlib compress2 failed with code " + std::to_string(zret));
    }
    compressed.resize(compSize);

    detail::writeChunk(png, "IDAT", compressed);
    detail::writeChunk(png, "IEND", {});

    std::ofstream ofs(filepath, std::ios::binary);
    if (!ofs) {
        throw std::runtime_error("Failed to open output file: " + filepath);
    }
    ofs.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    if (!ofs) {
        throw std::runtime_error("Failed while writing PNG file: " + filepath);
    }
}

} // namespace super_dither
