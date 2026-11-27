#include "dither.hpp"
#include "image_loader.hpp"
#include "obj_loader.hpp"
#include "png_writer.hpp"
#include "renderer.hpp"
#include "scene.hpp"
#include "scenes/flower_scene.hpp"
#include "scenes/hell_scene.hpp"
#include "scenes/moon_sea_scene.hpp"
#include "scenes/dungeon_skeleton_scene.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>

namespace {

struct CliConfig {
    std::string sceneName = "flower";
    std::string objPath;
    std::string imagePath;
    std::string output;
    int width = 2400;
    int height = 3000;
    int dpi = 300;
    int dotScale = 2;
    double gamma = 1.0;
    double openness = 1.0;
    double yawDeg = 0.0;
    double pitchDeg = 0.0;
    std::optional<uint64_t> seed;
    std::optional<bool> drawBorder;
    super_dither::DitherMethod dither = super_dither::DitherMethod::Atkinson;
    std::optional<super_dither::PalettePreset> palette;
    std::string ditherName = "atkinson";
    std::string paletteName;
    bool serpentine = true;
    bool glitchAccents = true;
    bool closeup = false;
};

void printUsage(const char* prog) {
    std::cout
        << "super-dither — Unified High-DPI Procedural 3D, OBJ & Photorealistic Image Dithering Engine (C++20)\n\n"
        << "Usage: " << prog << " [options]\n\n"
        << "Subject Selection:\n"
        << "  -s, --scene <name>        Built-in procedural scene: flower | hell | moon | dungeon (default: flower)\n"
        << "  --obj <path.obj>          Load any external Wavefront .obj 3D model\n"
        << "  -i, --image <path.png>    Load any photorealistic raster image (PNG / PPM / PGM)\n\n"
        << "Output & Dithering:\n"
        << "  -o, --output <path>       Output PNG path (default: <subject>.png)\n"
        << "  -w, --width <px>          Image width in pixels (default: 2400)\n"
        << "  -h, --height <px>         Image height in pixels (default: 3000)\n"
        << "  --dpi <n>                 PNG pHYs print DPI metadata (default: 300)\n"
        << "  --dot-scale <n>           Dither dot block size in pixels (default: 2)\n"
        << "  --dither <mode>           atkinson | floyd | jjn | stucki | bayer8 | modulation (default: atkinson)\n"
        << "  --palette <preset>        ink | noir | cobalt | risograph | moonlight |\n"
        << "                            etching | obsidian | brimstone | sanguine | marathon\n"
        << "  --gamma <val>             Pre-dither tonal gamma adjustment (default: 1.0)\n"
        << "  --no-serpentine           Disable alternating serpentine error diffusion\n"
        << "  --no-glitch               Disable geometric red HUD accent blocks in marathon modulation mode\n\n"
        << "Scene & Framing Controls:\n"
        << "  --yaw <deg>               [obj] Rotate model around vertical Y axis in degrees\n"
        << "  --pitch <deg>             [obj] Tilt model around horizontal X axis in degrees\n"
        << "  --closeup                 [dungeon] Heroic dramatic close-up bust & skull framing\n"
        << "  --border / --no-border    Force archival double-ruled engraving plate border on/off\n"
        << "  --openness <val>          [flower] Bloom openness 0.75-1.15 (default: 1.0)\n"
        << "  --seed <n>                Deterministic procedural geometry seed\n"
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
            if (cfg.sceneName != "flower" && cfg.sceneName != "hell" &&
                cfg.sceneName != "moon" && cfg.sceneName != "dungeon") {
                std::cerr << "Error: unknown scene '" << cfg.sceneName << "' (expected flower | hell | moon | dungeon)\n";
                std::exit(1);
            }
        } else if (arg == "--obj") {
            cfg.objPath = needVal(arg);
        } else if (arg == "-i" || arg == "--image") {
            cfg.imagePath = needVal(arg);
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
        } else if (arg == "--yaw") {
            cfg.yawDeg = std::stod(needVal(arg));
        } else if (arg == "--pitch") {
            cfg.pitchDeg = std::stod(needVal(arg));
        } else if (arg == "--seed") {
            cfg.seed = std::stoull(needVal(arg));
        } else if (arg == "--border") {
            cfg.drawBorder = true;
        } else if (arg == "--no-border") {
            cfg.drawBorder = false;
        } else if (arg == "--no-serpentine") {
            cfg.serpentine = false;
        } else if (arg == "--no-glitch") {
            cfg.glitchAccents = false;
        } else if (arg == "--closeup") {
            cfg.closeup = true;
        } else if (arg == "--dither") {
            cfg.ditherName = needVal(arg);
            if (cfg.ditherName == "atkinson") cfg.dither = super_dither::DitherMethod::Atkinson;
            else if (cfg.ditherName == "floyd") cfg.dither = super_dither::DitherMethod::FloydSteinberg;
            else if (cfg.ditherName == "jjn") cfg.dither = super_dither::DitherMethod::JJN;
            else if (cfg.ditherName == "stucki") cfg.dither = super_dither::DitherMethod::Stucki;
            else if (cfg.ditherName == "bayer8") cfg.dither = super_dither::DitherMethod::Bayer8;
            else if (cfg.ditherName == "modulation") cfg.dither = super_dither::DitherMethod::Modulation;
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
            else if (cfg.paletteName == "moonlight") cfg.palette = super_dither::PalettePreset::Moonlight;
            else if (cfg.paletteName == "marathon") cfg.palette = super_dither::PalettePreset::Marathon;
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

    const bool isObj = !cfg.objPath.empty();
    const bool isImg = !cfg.imagePath.empty();
    if (cfg.output.empty()) {
        if (isImg) {
            cfg.output = std::filesystem::path(cfg.imagePath).stem().string() + "_dithered.png";
        } else if (isObj) {
            cfg.output = std::filesystem::path(cfg.objPath).stem().string() + ".png";
        } else {
            cfg.output = cfg.sceneName + ".png";
        }
    }
    if (!cfg.palette.has_value()) {
        if (!isObj && !isImg && (cfg.sceneName == "hell" || cfg.sceneName == "dungeon")) {
            cfg.palette = super_dither::PalettePreset::Etching;
            cfg.paletteName = "etching";
        } else if (!isObj && !isImg && cfg.sceneName == "moon") {
            cfg.palette = super_dither::PalettePreset::Cobalt;
            cfg.paletteName = "cobalt";
        } else {
            cfg.palette = super_dither::PalettePreset::Ink;
            cfg.paletteName = "ink";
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
    const auto t0 = std::chrono::steady_clock::now();

    super_dither::RenderImage continuous;
    std::string subjectLabel;
    size_t numVerts = 0;
    size_t numTris = 0;
    std::chrono::steady_clock::time_point tScene, tRender;

    if (!cfg.imagePath.empty()) {
        subjectLabel = std::filesystem::path(cfg.imagePath).filename().string();
        tScene = std::chrono::steady_clock::now();

        super_dither::ImageInputConfig icfg;
        icfg.width = cfg.width;
        icfg.height = cfg.height;
        icfg.drawBorder = cfg.drawBorder.value_or(false);
        icfg.darkBackground = super_dither::isDarkBackgroundPalette(palette);
        continuous = super_dither::loadRasterImage(cfg.imagePath, icfg);

        tRender = std::chrono::steady_clock::now();
    } else {
        // 1. Build or load the unified Scene descriptor
        super_dither::Scene scene;
        if (!cfg.objPath.empty()) {
            super_dither::ObjSceneConfig ocfg;
            ocfg.yawDeg = cfg.yawDeg;
            ocfg.pitchDeg = cfg.pitchDeg;
            ocfg.drawBorder = cfg.drawBorder.value_or(false);
            scene = super_dither::loadObjScene(cfg.objPath, ocfg);
        } else if (cfg.sceneName == "flower") {
            super_dither::scenes::FlowerConfig fcfg;
            fcfg.seed = cfg.seed.value_or(202607ULL);
            fcfg.bloomOpenness = cfg.openness;
            fcfg.drawBorder = cfg.drawBorder.value_or(false);
            scene = super_dither::scenes::buildFlowerScene(fcfg);
        } else if (cfg.sceneName == "hell") {
            super_dither::scenes::HellConfig hcfg;
            hcfg.seed = cfg.seed.value_or(6662026ULL);
            hcfg.drawBorder = cfg.drawBorder.value_or(true);
            scene = super_dither::scenes::buildHellScene(hcfg);
        } else if (cfg.sceneName == "moon") {
            super_dither::scenes::MoonSeaConfig mcfg;
            mcfg.seed = cfg.seed.value_or(18182026ULL);
            mcfg.drawBorder = cfg.drawBorder.value_or(true);
            scene = super_dither::scenes::buildMoonSeaScene(mcfg);
        } else {
            super_dither::scenes::DungeonConfig dcfg;
            dcfg.seed = cfg.seed.value_or(13472026ULL);
            dcfg.drawBorder = cfg.drawBorder.value_or(true);
            dcfg.closeup = cfg.closeup;
            scene = super_dither::scenes::buildDungeonSkeletonScene(dcfg);
        }

        subjectLabel = scene.name;
        numVerts = scene.mesh.vertices.size();
        numTris = scene.mesh.triangles.size();
        tScene = std::chrono::steady_clock::now();

        // 2. Render through the single unified high-DPI Renderer
        super_dither::RenderOptions ropt;
        ropt.width = cfg.width;
        ropt.height = cfg.height;
        ropt.darkBackground = super_dither::isDarkBackgroundPalette(palette);
        ropt.colorMode = super_dither::isMultiColorPalette(palette);

        super_dither::Renderer renderer;
        continuous = renderer.render(scene, ropt);
        tRender = std::chrono::steady_clock::now();
    }

    // 3. Apply high-DPI dithering
    super_dither::DitherOptions dopt;
    dopt.method = cfg.dither;
    dopt.palette = palette;
    dopt.dotScale = cfg.dotScale;
    dopt.serpentine = cfg.serpentine;
    dopt.gamma = cfg.gamma;
    dopt.glitchAccents = cfg.glitchAccents;

    super_dither::RgbImage8 dithered = super_dither::applyDithering(continuous, dopt);

    const auto tDither = std::chrono::steady_clock::now();

    // 4. Write lossless PNG with exact pHYs DPI metadata
    std::string desc = "super-dither: subject=" + subjectLabel + ", dither=" + cfg.ditherName +
                       ", palette=" + cfg.paletteName + ", " + std::to_string(cfg.dpi) + " DPI";
    super_dither::savePngWithDpi(cfg.output, dithered, cfg.dpi, desc);

    const auto tEnd = std::chrono::steady_clock::now();

    auto ms = [](auto a, auto b) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count();
    };

    double printW = static_cast<double>(cfg.width) / cfg.dpi;
    double printH = static_cast<double>(cfg.height) / cfg.dpi;

    std::cout << "super-dither -> " << cfg.output << "\n"
              << "  Subject    : " << subjectLabel << "\n"
              << "  Resolution : " << cfg.width << " x " << cfg.height << " px @ " << cfg.dpi
              << " DPI (" << std::fixed << std::setprecision(2) << printW << "\" x " << printH << "\")\n"
              << "  Style      : dither=" << cfg.ditherName
              << ", palette=" << cfg.paletteName
              << ", dot-scale=" << cfg.dotScale << "px\n";
    if (cfg.imagePath.empty()) {
        std::cout << "  Geometry   : " << numVerts << " vertices, " << numTris << " triangles\n";
    }
    std::cout << "  Timings    : scene=" << ms(t0, tScene) << "ms, render=" << ms(tScene, tRender)
              << "ms, dither=" << ms(tRender, tDither) << "ms, png=" << ms(tDither, tEnd)
              << "ms (total " << ms(t0, tEnd) << "ms)\n";

    return 0;
}
