#include "dither.hpp"
#include "png_writer.hpp"
#include "scene_flower.hpp"
#include "scene_hell.hpp"

#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>

namespace {

enum class SceneKind {
    Flower,
    Hell
};

struct CliConfig {
    SceneKind scene = SceneKind::Flower;
    std::string sceneName = "flower";
    std::string output;
    int width = 2400;
    int height = 3000;
    int dpi = 300;
    int dotScale = 2;
    double gamma = 1.0;
    double openness = 1.0;
    std::optional<uint64_t> seed;
    super_dither::DitherMethod dither = super_dither::DitherMethod::Atkinson;
    std::optional<super_dither::PalettePreset> palette;
    std::string ditherName = "atkinson";
    std::string paletteName;
    bool serpentine = true;
    bool drawBorder = true;
};

void printUsage(const char* prog) {
    std::cout
        << "super-dither — High-DPI Procedural 3D Dithered Engraving Renderer (C++20)\n\n"
        << "Usage: " << prog << " [options]\n\n"
        << "Options:\n"
        << "  -s, --scene <name>        Scene to render: flower | hell (default: flower)\n"
        << "  -o, --output <path>       Output PNG path (default: <scene>.png)\n"
        << "  -w, --width <px>          Image width in pixels (default: 2400)\n"
        << "  -h, --height <px>         Image height in pixels (default: 3000)\n"
        << "  --dpi <n>                 PNG pHYs print DPI metadata (default: 300)\n"
        << "  --dot-scale <n>           Dither dot cell size in pixels (default: 2)\n"
        << "  --dither <mode>           atkinson | floyd | jjn | stucki | bayer8 (default: atkinson)\n"
        << "  --palette <preset>        ink | noir | cobalt | risograph |\n"
        << "                            etching | obsidian | brimstone | sanguine\n"
        << "  --gamma <val>             Pre-dither tonal gamma adjustment (default: 1.0)\n"
        << "  --openness <val>          [flower] Bloom openness 0.75-1.15 (default: 1.0)\n"
        << "  --no-border               [hell] Full-bleed render without archival plate border\n"
        << "  --seed <n>                Deterministic procedural seed\n"
        << "  --no-serpentine           Disable alternating serpentine error diffusion\n"
        << "  --help                    Show this help message\n";
}

bool parseArgs(int argc, char** argv, CliConfig& cfg) {
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto needVal = [&](const std::string& flag) -> std::string {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing value for " << flag << "\n";
                std::exit(1);
            }
            return argv[++i];
        };

        if (arg == "--help") {
            printUsage(argv[0]);
            return false;
        } else if (arg == "-s" || arg == "--scene") {
            cfg.sceneName = needVal(arg);
            if (cfg.sceneName == "flower") cfg.scene = SceneKind::Flower;
            else if (cfg.sceneName == "hell") cfg.scene = SceneKind::Hell;
            else {
                std::cerr << "Error: unknown scene '" << cfg.sceneName << "' (expected flower | hell)\n";
                std::exit(1);
            }
        } else if (arg == "-o" || arg == "--output") {
            cfg.output = needVal(arg);
        } else if (arg == "-w" || arg == "--width") {
            cfg.width = std::stoi(needVal(arg));
        } else if (arg == "-h" || arg == "--height") {
            cfg.height = std::stoi(needVal(arg));
        } else if (arg == "--dpi") {
            cfg.dpi = std::stoi(needVal(arg));
        } else if (arg == "--dot-scale") {
            cfg.dotScale = std::stoi(needVal(arg));
        } else if (arg == "--gamma") {
            cfg.gamma = std::stod(needVal(arg));
        } else if (arg == "--openness") {
            cfg.openness = std::stod(needVal(arg));
        } else if (arg == "--seed") {
            cfg.seed = std::stoull(needVal(arg));
        } else if (arg == "--no-border") {
            cfg.drawBorder = false;
        } else if (arg == "--no-serpentine") {
            cfg.serpentine = false;
        } else if (arg == "--dither") {
            cfg.ditherName = needVal(arg);
            if (cfg.ditherName == "atkinson") cfg.dither = super_dither::DitherMethod::Atkinson;
            else if (cfg.ditherName == "floyd") cfg.dither = super_dither::DitherMethod::FloydSteinberg;
            else if (cfg.ditherName == "jjn") cfg.dither = super_dither::DitherMethod::JJN;
            else if (cfg.ditherName == "stucki") cfg.dither = super_dither::DitherMethod::Stucki;
            else if (cfg.ditherName == "bayer8") cfg.dither = super_dither::DitherMethod::Bayer8;
            else {
                std::cerr << "Error: unknown dither mode '" << cfg.ditherName << "'\n";
                std::exit(1);
            }
        } else if (arg == "--palette") {
            cfg.paletteName = needVal(arg);
            if (cfg.paletteName == "ink") cfg.palette = super_dither::PalettePreset::Ink;
            else if (cfg.paletteName == "noir") cfg.palette = super_dither::PalettePreset::Noir;
            else if (cfg.paletteName == "cobalt") cfg.palette = super_dither::PalettePreset::Cobalt;
            else if (cfg.paletteName == "risograph") cfg.palette = super_dither::PalettePreset::Risograph;
            else if (cfg.paletteName == "etching") cfg.palette = super_dither::PalettePreset::Etching;
            else if (cfg.paletteName == "obsidian") cfg.palette = super_dither::PalettePreset::Obsidian;
            else if (cfg.paletteName == "brimstone") cfg.palette = super_dither::PalettePreset::Brimstone;
            else if (cfg.paletteName == "sanguine") cfg.palette = super_dither::PalettePreset::Sanguine;
            else {
                std::cerr << "Error: unknown palette '" << cfg.paletteName << "'\n";
                std::exit(1);
            }
        } else {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            printUsage(argv[0]);
            std::exit(1);
        }
    }

    if (cfg.output.empty()) {
        cfg.output = cfg.sceneName + ".png";
    }
    if (!cfg.palette.has_value()) {
        if (cfg.scene == SceneKind::Flower) {
            cfg.palette = super_dither::PalettePreset::Ink;
            cfg.paletteName = "ink";
        } else {
            cfg.palette = super_dither::PalettePreset::Etching;
            cfg.paletteName = "etching";
        }
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    CliConfig cfg;
    if (!parseArgs(argc, argv, cfg)) {
        return 0;
    }

    const auto palette = *cfg.palette;
    const bool darkBg = super_dither::isDarkBackgroundPalette(palette);
    const bool colorMode = super_dither::isMultiColorPalette(palette);

    const auto t0 = std::chrono::steady_clock::now();
    size_t vertCount = 0;
    size_t triCount = 0;
    super_dither::RenderImage continuous;
    std::chrono::steady_clock::time_point tMesh;

    if (cfg.scene == SceneKind::Flower) {
        super_dither::flower::FlowerConfig fcfg;
        fcfg.seed = cfg.seed.value_or(202607ULL);
        fcfg.bloomOpenness = cfg.openness;

        super_dither::flower::BotanicalFlowerBuilder builder(fcfg);
        auto mesh = builder.build();
        vertCount = mesh.vertices.size();
        triCount = mesh.triangles.size();
        tMesh = std::chrono::steady_clock::now();

        super_dither::flower::RenderOptions ropt;
        ropt.width = cfg.width;
        ropt.height = cfg.height;
        ropt.darkBackground = darkBg;
        ropt.colorMode = colorMode;

        super_dither::flower::BotanicalRenderer renderer;
        continuous = renderer.render(mesh, ropt);
    } else {
        super_dither::hell::HellConfig hcfg;
        hcfg.seed = cfg.seed.value_or(6662026ULL);

        super_dither::hell::InfernoSceneBuilder builder(hcfg);
        auto mesh = builder.build();
        vertCount = mesh.vertices.size();
        triCount = mesh.triangles.size();
        tMesh = std::chrono::steady_clock::now();

        super_dither::hell::RenderOptions ropt;
        ropt.width = cfg.width;
        ropt.height = cfg.height;
        ropt.colorMode = colorMode;
        ropt.lightMargin = !darkBg;
        ropt.drawBorder = cfg.drawBorder;

        super_dither::hell::InfernoRenderer renderer;
        continuous = renderer.render(mesh, ropt);
    }

    const auto tRender = std::chrono::steady_clock::now();

    super_dither::DitherOptions dopt;
    dopt.method = cfg.dither;
    dopt.palette = palette;
    dopt.dotScale = cfg.dotScale;
    dopt.serpentine = cfg.serpentine;
    dopt.gamma = cfg.gamma;

    super_dither::RgbImage8 dithered = super_dither::applyDithering(continuous, dopt);

    const auto tDither = std::chrono::steady_clock::now();

    std::string desc = "super-dither: scene=" + cfg.sceneName + ", dither=" + cfg.ditherName +
                       ", palette=" + cfg.paletteName + ", " + std::to_string(cfg.dpi) + " DPI";
    super_dither::savePngWithDpi(cfg.output, dithered, cfg.dpi, desc);

    const auto tEnd = std::chrono::steady_clock::now();

    auto ms = [](auto a, auto b) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count();
    };

    double printW = static_cast<double>(cfg.width) / cfg.dpi;
    double printH = static_cast<double>(cfg.height) / cfg.dpi;

    std::cout << "super-dither -> " << cfg.output << "\n"
              << "  Scene      : " << cfg.sceneName << "\n"
              << "  Resolution : " << cfg.width << " x " << cfg.height << " px @ " << cfg.dpi
              << " DPI (" << std::fixed << std::setprecision(2) << printW << "\" x " << printH << "\")\n"
              << "  Style      : dither=" << cfg.ditherName
              << ", palette=" << cfg.paletteName
              << ", dot-scale=" << cfg.dotScale << "px\n"
              << "  Geometry   : " << vertCount << " vertices, " << triCount << " triangles\n"
              << "  Timings    : mesh=" << ms(t0, tMesh) << "ms, render=" << ms(tMesh, tRender)
              << "ms, dither=" << ms(tRender, tDither) << "ms, png=" << ms(tDither, tEnd)
              << "ms (total " << ms(t0, tEnd) << "ms)\n";

    return 0;
}
