#pragma once

#include "dither.hpp"
#include "tone.hpp"
#include "watermark_core.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace super_dither {

// Writes a clean, plotter/laser-ready vector SVG with exact physical print dimensions.
// - In Modulation mode, emits true continuous luminance-displaced scanline paths (ideal for AxiDraw).
// - In all other dither modes, coalesces horizontal runs per ink layer into optimized <path> layers.
inline void saveVectorSvg(
    const std::string& filepath,
    const RenderImage& src,
    const IndexedImage8& indexed,
    const std::vector<RGB8>& palette,
    const DitherOptions& opt,
    int dpi
) {
    if (palette.empty() || indexed.width <= 0 || indexed.height <= 0) {
        throw std::runtime_error("Cannot write SVG: empty image or palette");
    }

    const int W = indexed.width;
    const int H = indexed.height;
    const double physW = static_cast<double>(W) / std::max(36, dpi);
    const double physH = static_cast<double>(H) / std::max(36, dpi);

    // Pick background index matching the active palette polarity
    auto lumaOf = [](const RGB8& c) { return 0.299 * c.r + 0.587 * c.g + 0.114 * c.b; };
    size_t bgIdx = 0;
    const bool darkBg = opt.customPalette.empty()
        ? isDarkBackgroundPalette(opt.palette)
        : (lumaOf(palette.front()) < 48.0 && lumaOf(palette.back()) > 160.0 && opt.method == DitherMethod::Modulation);
    if (!darkBg) {
        double maxL = -1.0;
        for (size_t i = 0; i < palette.size(); ++i) {
            double l = lumaOf(palette[i]);
            if (l > maxL) { maxL = l; bgIdx = i; }
        }
    } else {
        double minL = 1e9;
        for (size_t i = 0; i < palette.size(); ++i) {
            double l = lumaOf(palette[i]);
            if (l < minL) { minL = l; bgIdx = i; }
        }
    }

    std::ofstream out(filepath, std::ios::binary);
    if (!out) {
        throw std::runtime_error("Failed to open SVG output file: " + filepath);
    }

    out << std::fixed << std::setprecision(2);
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<svg xmlns=\"http://www.w3.org/2000/svg\" "
        << "width=\"" << physW << "in\" height=\"" << physH << "in\" "
        << "viewBox=\"0 0 " << W << " " << H << "\">\n"
        << "  <title>super-dither vector plate</title>\n"
        << "  <metadata data-origin=\"super-dither\">super-dither</metadata>\n"
        << "  <rect width=\"100%\" height=\"100%\" fill=\"" << rgbToHex(palette[bgIdx]) << "\"/>\n";

    if (opt.method == DitherMethod::Modulation) {
        // Plotter-grade continuous Rutt-Etra topographic scanline polylines
        const int dot = std::max(1, opt.dotScale);
        const double pitch = std::max(4.0, static_cast<double>(H) / 145.0) * std::max(1.0, dot * 0.65);
        const double maxAmp = pitch * 1.45;
        const int xStep = std::max(2, W / 360);

        // Choose primary stroke ink (brightest non-bg color or mid accent)
        size_t hiIdx = 0;
        double bestDist = -1.0;
        for (size_t i = 0; i < palette.size(); ++i) {
            if (i == bgIdx) continue;
            double d = std::abs(lumaOf(palette[i]) - lumaOf(palette[bgIdx]));
            if (d > bestDist) { bestDist = d; hiIdx = i; }
        }
        size_t midIdx = hiIdx;
        if (palette.size() >= 3) {
            midIdx = (palette.size() / 2 == bgIdx) ? hiIdx : (palette.size() / 2);
        }

        out << "  <g id=\"modulation-scanlines\" fill=\"none\" stroke-linecap=\"round\" stroke-linejoin=\"round\">\n";
        std::ostringstream primaryPath;
        std::ostringstream highlightPath;
        primaryPath << std::fixed << std::setprecision(1);
        highlightPath << std::fixed << std::setprecision(1);

        for (double baseY = pitch * 0.8; baseY < H - pitch * 0.4; baseY += pitch) {
            int sy = std::clamp(static_cast<int>(std::round(baseY)), 0, H - 1);
            bool inPrim = false;
            bool inHi = false;

            for (int x = 0; x < W; x += xStep) {
                size_t idx = static_cast<size_t>(sy) * static_cast<size_t>(W) + static_cast<size_t>(x);
                if (src.mask[idx] == 0) {
                    inPrim = false;
                    inHi = false;
                    continue;
                }
                float r = src.rgb[idx * 3 + 0];
                float g = src.rgb[idx * 3 + 1];
                float b = src.rgb[idx * 3 + 2];
                double l = std::clamp(0.299 * r + 0.587 * g + 0.114 * b, 0.0, 1.0);
                if (opt.gamma != 1.0) l = std::pow(l, opt.gamma);
                l = std::clamp(l + static_cast<double>(wm_detail::sampleWatermarkDelta(
                    static_cast<double>(x) + 0.5, static_cast<double>(sy) + 0.5, W, H, static_cast<float>(l)
                )), 0.0, 1.0);

                double py = baseY - l * maxAmp;
                if (l > 0.10) {
                    primaryPath << (inPrim ? " L" : " M") << x << ' ' << py;
                    inPrim = true;
                } else {
                    inPrim = false;
                }

                if (l > 0.62) {
                    highlightPath << (inHi ? " L" : " M") << x << ' ' << (py - pitch * 0.18);
                    inHi = true;
                } else {
                    inHi = false;
                }
            }
        }

        double sw1 = std::max(0.8, pitch * 0.24);
        double sw2 = std::max(0.6, pitch * 0.16);
        std::string pStr = primaryPath.str();
        std::string hStr = highlightPath.str();
        if (!pStr.empty()) {
            out << "    <path stroke=\"" << rgbToHex(palette[midIdx]) << "\" stroke-width=\"" << sw1
                << "\" d=\"" << pStr << "\"/>\n";
        }
        if (!hStr.empty() && hiIdx != midIdx) {
            out << "    <path stroke=\"" << rgbToHex(palette[hiIdx]) << "\" stroke-width=\"" << sw2
                << "\" d=\"" << hStr << "\"/>\n";
        }
        out << "  </g>\n</svg>\n";
        return;
    }

    // Coalesce horizontal ink runs per palette layer into crisp <path> vectors
    const int dot = std::max(1, opt.dotScale);
    const int gw = (W + dot - 1) / dot;
    const int gh = (H + dot - 1) / dot;

    std::vector<std::ostringstream> layerPaths(palette.size());
    for (int gy = 0; gy < gh; ++gy) {
        int y = gy * dot;
        int h = std::min(dot, H - y);
        int gx = 0;
        while (gx < gw) {
            int x = gx * dot;
            uint8_t c = indexed.indices[static_cast<size_t>(y) * static_cast<size_t>(W) + static_cast<size_t>(x)];
            int runEnd = gx + 1;
            while (runEnd < gw) {
                int nx = runEnd * dot;
                if (indexed.indices[static_cast<size_t>(y) * static_cast<size_t>(W) + static_cast<size_t>(nx)] != c) break;
                ++runEnd;
            }
            if (c != bgIdx && c < palette.size()) {
                int rw = std::min(W - x, (runEnd - gx) * dot);
                layerPaths[c] << 'M' << x << ' ' << y << 'h' << rw << 'v' << h << 'h' << -rw << 'z';
            }
            gx = runEnd;
        }
    }

    for (size_t i = 0; i < palette.size(); ++i) {
        if (i == bgIdx) continue;
        std::string d = layerPaths[i].str();
        if (d.empty()) continue;
        out << "  <g id=\"ink-" << i << "\" fill=\"" << rgbToHex(palette[i]) << "\" shape-rendering=\"crispEdges\">\n"
            << "    <path d=\"" << d << "\"/>\n"
            << "  </g>\n";
    }

    out << "</svg>\n";
}

} // namespace super_dither
