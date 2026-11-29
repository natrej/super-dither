#include "dither.hpp"
#include "gif_writer.hpp"
#include "image_loader.hpp"
#include "obj_loader.hpp"
#include "png_writer.hpp"
#include "prompt_gen.hpp"
#include "renderer.hpp"
#include "scene.hpp"
#include "svg_writer.hpp"
#include "tone.hpp"
#include "watermark.hpp"
#include "scenes/flower_scene.hpp"
#include "scenes/hell_scene.hpp"
#include "scenes/moon_sea_scene.hpp"
#include "scenes/dungeon_skeleton_scene.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace {

struct CliConfig {
    std::string sceneName = "flower";
    std::string objPath;
    std::string imagePath;
    std::string framesDir;
    std::string promptText;
    std::string provider = "auto";
    std::string model;
    std::string saveBasePath;
    std::string output;
    int width = 2400;
    int height = 3000;
    int dpi = 300;
    int dotScale = 2;
    bool widthSet = false;
    bool heightSet = false;
    bool dotScaleSet = false;
    bool gifMode = false;
    bool svgMode = false;
    int gifFrames = 24;
    int gifFps = 12;
    double gamma = 1.0;
    double openness = 1.0;
    double yawDeg = 0.0;
    double pitchDeg = 0.0;
    double cropX = 0.0;
    double cropY = 0.0;
    super_dither::ToneOptions tone;
    std::vector<super_dither::RGB8> customColors;
    int extractPaletteCount = 0;
    std::string verifyWatermarkPath;
    bool jsonOutput = false;
    std::optional<uint64_t> seed;
    std::optional<bool> drawBorder;
    super_dither::DitherMethod dither = super_dither::DitherMethod::Atkinson;
    std::optional<super_dither::PalettePreset> palette;
    std::string ditherName = "atkinson";
    std::string paletteName;
    bool serpentine = true;
    bool glitchAccents = true;
    bool closeup = false;
    bool rawPrompt = false;
};

std::string slugifyPrompt(const std::string& text) {
    std::string out;
    bool prevUs = false;
    for (unsigned char ch : text) {
        if (std::isalnum(ch)) {
            out.push_back(static_cast<char>(std::tolower(ch)));
            prevUs = false;
        } else if (!out.empty() && !prevUs) {
            out.push_back('_');
            prevUs = true;
        }
        if (out.size() >= 44) break;
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out.empty() ? "prompt_output" : out;
}

void printUsage(const char* prog) {
    std::cout
        << "super-dither — Unified High-DPI Image, Video, Prompt, OBJ, GIF & SVG Dithering Engine (C++20)\n\n"
        << "Usage: " << prog << " [options]\n\n"
        << "Subject Selection:\n"
        << "  -i, --image <path.png>    Load any raster image (PNG / PPM / PGM)\n"
        << "  --frames-dir <dir>        Dither a sorted folder of PNG frames into a looping GIF\n"
        << "  -p, --prompt \"<text>\"     Generate a photorealistic base plate from text\n"
        << "  --obj <path.obj>          Render any Wavefront .obj 3D mesh (+ 360° turntable with --gif)\n"
        << "  -s, --scene <name>        Built-in procedural scene: flower | hell | moon | dungeon\n\n"
        << "Output & Formats:\n"
        << "  -o, --output <path>       Output path (.png, .gif, or .svg)\n"
        << "  --gif                     Output animated GIF (auto-enabled on *.gif)\n"
        << "  --svg                     Output plotter/laser vector SVG (auto-enabled on *.svg)\n"
        << "  --frames <n>              Number of frames for GIF/turntable loops (default: 24)\n"
        << "  --fps <n>                 GIF playback frame rate (default: 12)\n"
        << "  -w, --width <px>          Output width in pixels (default: 2400, or 720 for GIF)\n"
        << "  -h, --height <px>         Output height in pixels (default: 3000, or 900 for GIF)\n"
        << "  --dpi <n>                 Physical print DPI metadata (default: 300)\n"
        << "  --dot-scale <n>           Dither dot block size in pixels (default: 2, or 1 for GIF)\n\n"
        << "Dither, Palette & Tone Lab:\n"
        << "  --dither <mode>           atkinson | floyd | jjn | stucki | bayer8 | modulation |\n"
        << "                            bluenoise | halftone | crosshatch\n"
        << "  --palette <preset>        ink | noir | cobalt | risograph | moonlight | etching |\n"
        << "                            obsidian | brimstone | sanguine | marathon | solar | pastel\n"
        << "  --colors \"#hex,#hex,...\"  Custom 2-16 ink hex palette (overrides --palette)\n"
        << "  --extract-palette <n>     Extract n dominant hex colors from --image and print JSON\n"
        << "  --gamma <val>             Pre-dither tonal gamma (default: 1.0)\n"
        << "  --exposure <ev>           Exposure adjustment in EV stops [-2.0..+2.0]\n"
        << "  --contrast <val>          Contrast multiplier around midpoint [0.2..2.5]\n"
        << "  --shadows <val>           Lift/crush shadow tones [-1.0..+1.0]\n"
        << "  --highlights <val>        Boost/recover highlights [-1.0..+1.0]\n"
        << "  --sharpen <val>           Pre-dither unsharp mask strength [0.0..2.0]\n"
        << "  --invert                  Invert tones before dithering\n"
        << "  --crop-x / --crop-y <v>   Cover-crop pan offset [-1.0..+1.0]\n"
        << "  --yaw / --pitch <deg>     [obj] Initial rotation in degrees\n"
        << "  --border / --no-border    Toggle archival double-ruled border\n"
        << "  --no-serpentine           Disable serpentine scanline alternation\n"
        << "  --no-glitch               Disable HUD edge accents in modulation mode\n"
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
                std::cerr << "Error: unknown scene '" << cfg.sceneName << "'\n";
                std::exit(1);
            }
        } else if (arg == "--obj") {
            cfg.objPath = needVal(arg);
        } else if (arg == "-i" || arg == "--image") {
            cfg.imagePath = needVal(arg);
        } else if (arg == "--frames-dir") {
            cfg.framesDir = needVal(arg);
            cfg.gifMode = true;
        } else if (arg == "-p" || arg == "--prompt") {
            cfg.promptText = needVal(arg);
        } else if (arg == "--provider") {
            cfg.provider = needVal(arg);
        } else if (arg == "--model") {
            cfg.model = needVal(arg);
        } else if (arg == "--save-base") {
            cfg.saveBasePath = needVal(arg);
        } else if (arg == "--raw-prompt") {
            cfg.rawPrompt = true;
        } else if (arg == "--gif") {
            cfg.gifMode = true;
        } else if (arg == "--svg") {
            cfg.svgMode = true;
        } else if (arg == "--frames") {
            cfg.gifFrames = std::max(2, std::stoi(needVal(arg)));
        } else if (arg == "--fps") {
            cfg.gifFps = std::clamp(std::stoi(needVal(arg)), 1, 50);
        } else if (arg == "-o" || arg == "--output") {
            cfg.output = needVal(arg);
        } else if (arg == "-w" || arg == "--width") {
            cfg.width = std::stoi(needVal(arg));
            cfg.widthSet = true;
        } else if (arg == "-h" || arg == "--height") {
            cfg.height = std::stoi(needVal(arg));
            cfg.heightSet = true;
        } else if (arg == "--dpi") {
            cfg.dpi = std::stoi(needVal(arg));
        } else if (arg == "--dot-scale") {
            cfg.dotScale = std::stoi(needVal(arg));
            cfg.dotScaleSet = true;
        } else if (arg == "--gamma") {
            cfg.gamma = std::stod(needVal(arg));
        } else if (arg == "--exposure") {
            cfg.tone.exposure = std::stod(needVal(arg));
        } else if (arg == "--contrast") {
            cfg.tone.contrast = std::stod(needVal(arg));
        } else if (arg == "--shadows") {
            cfg.tone.shadows = std::stod(needVal(arg));
        } else if (arg == "--highlights") {
            cfg.tone.highlights = std::stod(needVal(arg));
        } else if (arg == "--sharpen") {
            cfg.tone.sharpen = std::stod(needVal(arg));
        } else if (arg == "--invert") {
            cfg.tone.invert = true;
        } else if (arg == "--crop-x") {
            cfg.cropX = std::stod(needVal(arg));
        } else if (arg == "--crop-y") {
            cfg.cropY = std::stod(needVal(arg));
        } else if (arg == "--colors") {
            cfg.customColors = super_dither::parseHexPalette(needVal(arg));
            cfg.paletteName = "custom";
        } else if (arg == "--extract-palette") {
            cfg.extractPaletteCount = std::clamp(std::stoi(needVal(arg)), 2, 16);
        } else if (arg == "--verify-watermark") {
            cfg.verifyWatermarkPath = needVal(arg);
        } else if (arg == "--json") {
            cfg.jsonOutput = true;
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
            else if (cfg.ditherName == "bluenoise") cfg.dither = super_dither::DitherMethod::BlueNoise;
            else if (cfg.ditherName == "halftone") cfg.dither = super_dither::DitherMethod::Halftone;
            else if (cfg.ditherName == "crosshatch") cfg.dither = super_dither::DitherMethod::Crosshatch;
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
            else if (cfg.paletteName == "solar") cfg.palette = super_dither::PalettePreset::Solar;
            else if (cfg.paletteName == "pastel") cfg.palette = super_dither::PalettePreset::Pastel;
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
    const bool isPrompt = !cfg.promptText.empty();
    const bool isFrames = !cfg.framesDir.empty();

    if (!cfg.output.empty()) {
        std::string ext = std::filesystem::path(cfg.output).extension().string();
        for (auto& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (ext == ".gif") cfg.gifMode = true;
        if (ext == ".svg") cfg.svgMode = true;
    }

    if (cfg.gifMode && !cfg.svgMode) {
        if (!cfg.widthSet) cfg.width = 720;
        if (!cfg.heightSet) cfg.height = 900;
        if (!cfg.dotScaleSet) cfg.dotScale = 1;
    }

    const std::string defaultExt = cfg.svgMode ? ".svg" : (cfg.gifMode ? ".gif" : ".png");
    if (cfg.output.empty()) {
        if (isPrompt) {
            cfg.output = slugifyPrompt(cfg.promptText) + defaultExt;
        } else if (isImg) {
            cfg.output = std::filesystem::path(cfg.imagePath).stem().string() + "_dithered" + defaultExt;
        } else if (isFrames) {
            cfg.output = "video_dithered.gif";
        } else if (isObj) {
            cfg.output = std::filesystem::path(cfg.objPath).stem().string() + defaultExt;
        } else {
            cfg.output = cfg.sceneName + defaultExt;
        }
    }
    if (!cfg.palette.has_value()) {
        if (cfg.dither == super_dither::DitherMethod::Modulation) {
            cfg.palette = super_dither::PalettePreset::Marathon;
            if (cfg.paletteName.empty()) cfg.paletteName = "marathon";
        } else if (!isObj && !isImg && !isPrompt && !isFrames && (cfg.sceneName == "hell" || cfg.sceneName == "dungeon")) {
            cfg.palette = super_dither::PalettePreset::Etching;
            if (cfg.paletteName.empty()) cfg.paletteName = "etching";
        } else if (!isObj && !isImg && !isPrompt && !isFrames && cfg.sceneName == "moon") {
            cfg.palette = super_dither::PalettePreset::Cobalt;
            if (cfg.paletteName.empty()) cfg.paletteName = "cobalt";
        } else {
            cfg.palette = super_dither::PalettePreset::Ink;
            if (cfg.paletteName.empty()) cfg.paletteName = "ink";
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

    // Fast utility mode: verify hidden origin watermark in PNG / GIF / SVG
    if (!cfg.verifyWatermarkPath.empty()) {
        try {
            auto res = super_dither::verifyWatermarkFile(cfg.verifyWatermarkPath);
            if (cfg.jsonOutput) {
                std::cout << super_dither::watermarkResultToJson(res) << "\n";
                return 0;
            }
            std::cout << "Watermark Verification: " << (res.verified ? "VERIFIED" : "NOT FOUND") << "\n";
            if (res.verified) {
                std::cout << "  Origin         : " << res.origin << "\n";
            }
            std::cout << "  File           : " << cfg.verifyWatermarkPath << " (" << res.fileFormat;
            if (res.width > 0 && res.height > 0) {
                std::cout << ", " << res.width << "x" << res.height;
            }
            std::cout << ")\n";
            std::cout << std::fixed << std::setprecision(2);
            std::cout << "  Layer 1 (Meta) : " << (res.metadata.detected ? ("MATCH — " + res.metadata.detail) : "none") << "\n";
            std::cout << "  Layer 2 (Scale): "
                      << (res.globalVisual.detected ? ("MATCH — " + res.globalVisual.detail) : "no match")
                      << " (z=" << res.globalVisual.zScore << "σ"
                      << (res.globalVisual.inverted ? ", inverted" : "") << ")\n";
            std::cout << "  Layer 3 (Tiled): "
                      << (res.tiledVisual.detected ? ("MATCH — " + res.tiledVisual.detail) : "no match")
                      << " (z=" << res.tiledVisual.zScore << "σ"
                      << (res.tiledVisual.inverted ? ", inverted" : "") << ")\n";
            return res.verified ? 0 : 2;
        } catch (const std::exception& e) {
            std::cerr << "Watermark verification error: " << e.what() << "\n";
            return 1;
        }
    }

    // Fast utility mode: extract dominant hex palette from an image and print JSON array
    if (cfg.extractPaletteCount > 0) {
        if (cfg.imagePath.empty()) {
            std::cerr << "Error: --extract-palette requires --image <path>\n";
            return 1;
        }
        try {
            super_dither::ImageInputConfig icfg;
            icfg.width = 480;
            icfg.height = 480;
            icfg.drawBorder = false;
            auto img = super_dither::loadRasterImage(cfg.imagePath, icfg);
            auto colors = super_dither::extractDominantPalette(img, cfg.extractPaletteCount);
            std::cout << "[";
            for (size_t i = 0; i < colors.size(); ++i) {
                if (i > 0) std::cout << ",";
                std::cout << "\"" << super_dither::rgbToHex(colors[i]) << "\"";
            }
            std::cout << "]\n";
            return 0;
        } catch (const std::exception& e) {
            std::cerr << "Palette extraction error: " << e.what() << "\n";
            return 1;
        }
    }

    const auto palette = *cfg.palette;
    const auto t0 = std::chrono::steady_clock::now();

    super_dither::DitherOptions dopt;
    dopt.method = cfg.dither;
    dopt.palette = palette;
    dopt.customPalette = cfg.customColors;
    dopt.dotScale = cfg.dotScale;
    dopt.serpentine = cfg.serpentine;
    dopt.gamma = cfg.gamma;
    dopt.glitchAccents = cfg.glitchAccents;

    const auto palColors = super_dither::resolvePaletteColors(dopt);

    // ------------------------------------------------------------------------
    // Mode A: Multi-frame video / sequence directory -> temporally stable GIF
    // ------------------------------------------------------------------------
    if (!cfg.framesDir.empty()) {
        std::vector<std::filesystem::path> framePaths;
        for (const auto& entry : std::filesystem::directory_iterator(cfg.framesDir)) {
            if (!entry.is_regular_file()) continue;
            std::string ext = entry.path().extension().string();
            for (auto& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (ext == ".png" || ext == ".ppm" || ext == ".pgm") {
                framePaths.push_back(entry.path());
            }
        }
        std::sort(framePaths.begin(), framePaths.end());
        if (framePaths.empty()) {
            std::cerr << "Error: no PNG/PPM frames found in " << cfg.framesDir << "\n";
            return 1;
        }
        if (static_cast<int>(framePaths.size()) > cfg.gifFrames && cfg.gifFrames >= 2) {
            // Evenly subsample to requested max frame count
            std::vector<std::filesystem::path> sub;
            sub.reserve(static_cast<size_t>(cfg.gifFrames));
            for (int i = 0; i < cfg.gifFrames; ++i) {
                size_t idx = static_cast<size_t>(
                    (static_cast<double>(i) * static_cast<double>(framePaths.size() - 1)) /
                    std::max(1.0, static_cast<double>(cfg.gifFrames - 1))
                );
                sub.push_back(framePaths[idx]);
            }
            framePaths = std::move(sub);
        }

        const int nFrames = static_cast<int>(framePaths.size());
        std::vector<super_dither::GifFrame> frames(static_cast<size_t>(nFrames));

        super_dither::ImageInputConfig icfg;
        icfg.width = cfg.width;
        icfg.height = cfg.height;
        icfg.drawBorder = cfg.drawBorder.value_or(false);
        icfg.darkBackground = cfg.customColors.empty() && super_dither::isDarkBackgroundPalette(palette);
        icfg.cropX = cfg.cropX;
        icfg.cropY = cfg.cropY;

        #pragma omp parallel for schedule(dynamic, 1)
        for (int f = 0; f < nFrames; ++f) {
            auto img = super_dither::loadRasterImage(framePaths[static_cast<size_t>(f)].string(), icfg);
            super_dither::applyToneAdjustments(img, cfg.tone);
            super_dither::embedWatermark(img);
            super_dither::DitherOptions fopt = dopt;
            fopt.animated = false; // temporally stable thresholds prevent static background shimmer
            auto idx = super_dither::applyDitheringIndexed(img, fopt);
            frames[static_cast<size_t>(f)] = {idx.width, idx.height, std::move(idx.indices)};
        }

        super_dither::saveAnimatedGif(cfg.output, frames, palColors, cfg.gifFps, true);
        std::cout << "super-dither -> " << cfg.output << " (" << nFrames << " video frames @ " << cfg.gifFps << " FPS)\n";
        return 0;
    }

    // ------------------------------------------------------------------------
    // Mode B: 3D OBJ + GIF -> Seamless 360-degree rotating turntable GIF
    // ------------------------------------------------------------------------
    if (!cfg.objPath.empty() && cfg.gifMode && !cfg.svgMode) {
        const int nFrames = std::max(4, cfg.gifFrames);
        std::vector<super_dither::GifFrame> frames(static_cast<size_t>(nFrames));

        #pragma omp parallel for schedule(dynamic, 1)
        for (int f = 0; f < nFrames; ++f) {
            super_dither::ObjSceneConfig ocfg;
            ocfg.yawDeg = cfg.yawDeg + (360.0 * static_cast<double>(f)) / static_cast<double>(nFrames);
            ocfg.pitchDeg = cfg.pitchDeg;
            ocfg.drawBorder = cfg.drawBorder.value_or(false);
            auto scene = super_dither::loadObjScene(cfg.objPath, ocfg);

            super_dither::RenderOptions ropt;
            ropt.width = cfg.width;
            ropt.height = cfg.height;
            ropt.darkBackground = cfg.customColors.empty() && super_dither::isDarkBackgroundPalette(palette);
            ropt.colorMode = !cfg.customColors.empty() || super_dither::isMultiColorPalette(palette);

            super_dither::Renderer renderer;
            auto img = renderer.render(scene, ropt);
            super_dither::applyToneAdjustments(img, cfg.tone);
            super_dither::embedWatermark(img);

            super_dither::DitherOptions fopt = dopt;
            fopt.animated = (dopt.method == super_dither::DitherMethod::Modulation);
            fopt.animPhase = static_cast<double>(f) / static_cast<double>(nFrames);
            fopt.animFrame = f;
            auto idx = super_dither::applyDitheringIndexed(img, fopt);
            frames[static_cast<size_t>(f)] = {idx.width, idx.height, std::move(idx.indices)};
        }

        super_dither::saveAnimatedGif(cfg.output, frames, palColors, cfg.gifFps, true);
        std::cout << "super-dither -> " << cfg.output << " (360° OBJ turntable, " << nFrames << " frames @ " << cfg.gifFps << " FPS)\n";
        return 0;
    }

    super_dither::RenderImage continuous;
    std::string subjectLabel;
    size_t numVerts = 0;
    size_t numTris = 0;
    std::chrono::steady_clock::time_point tScene, tRender;

    if (!cfg.promptText.empty()) {
        subjectLabel = "prompt:\"" + cfg.promptText + "\"";
        const bool keepBase = !cfg.saveBasePath.empty();
        const std::string basePath = keepBase
            ? cfg.saveBasePath
            : (std::filesystem::temp_directory_path() /
               ("super_dither_base_" + std::to_string(super_dither::currentProcessId()) + ".png")).string();

        super_dither::PromptGenConfig pcfg;
        pcfg.prompt = cfg.promptText;
        pcfg.outputPngPath = basePath;
        pcfg.provider = cfg.provider;
        pcfg.model = cfg.model;
        pcfg.width = cfg.width;
        pcfg.height = cfg.height;
        pcfg.palette = palette;
        pcfg.rawPrompt = cfg.rawPrompt;

        try {
            super_dither::generatePhotorealisticBase(pcfg);
        } catch (const std::exception& e) {
            std::cerr << e.what() << "\n";
            return 1;
        }
        tScene = std::chrono::steady_clock::now();

        super_dither::ImageInputConfig icfg;
        icfg.width = cfg.width;
        icfg.height = cfg.height;
        icfg.drawBorder = cfg.drawBorder.value_or(false);
        icfg.darkBackground = cfg.customColors.empty() && super_dither::isDarkBackgroundPalette(palette);
        icfg.cropX = cfg.cropX;
        icfg.cropY = cfg.cropY;
        continuous = super_dither::loadRasterImage(basePath, icfg);

        if (!keepBase) {
            std::error_code ec;
            std::filesystem::remove(basePath, ec);
        }
        tRender = std::chrono::steady_clock::now();
    } else if (!cfg.imagePath.empty()) {
        subjectLabel = std::filesystem::path(cfg.imagePath).filename().string();
        tScene = std::chrono::steady_clock::now();

        super_dither::ImageInputConfig icfg;
        icfg.width = cfg.width;
        icfg.height = cfg.height;
        icfg.drawBorder = cfg.drawBorder.value_or(false);
        icfg.darkBackground = cfg.customColors.empty() && super_dither::isDarkBackgroundPalette(palette);
        icfg.cropX = cfg.cropX;
        icfg.cropY = cfg.cropY;
        continuous = super_dither::loadRasterImage(cfg.imagePath, icfg);

        tRender = std::chrono::steady_clock::now();
    } else {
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

        super_dither::RenderOptions ropt;
        ropt.width = cfg.width;
        ropt.height = cfg.height;
        ropt.darkBackground = cfg.customColors.empty() && super_dither::isDarkBackgroundPalette(palette);
        ropt.colorMode = !cfg.customColors.empty() || super_dither::isMultiColorPalette(palette);

        super_dither::Renderer renderer;
        continuous = renderer.render(scene, ropt);
        tRender = std::chrono::steady_clock::now();
    }

    // Apply pre-dither Tone Lab adjustments (exposure, contrast, shadows/highlights, sharpen, invert)
    super_dither::applyToneAdjustments(continuous, cfg.tone);
    // Always-on invisible multi-layer origin watermark ("jertan")
    super_dither::embedWatermark(continuous);

    std::chrono::steady_clock::time_point tDither, tEnd;

    if (cfg.svgMode) {
        auto idx = super_dither::applyDitheringIndexed(continuous, dopt);
        tDither = std::chrono::steady_clock::now();
        super_dither::saveVectorSvg(cfg.output, continuous, idx, palColors, dopt, cfg.dpi);
        tEnd = std::chrono::steady_clock::now();
    } else if (cfg.gifMode) {
        const int nFrames = std::max(2, cfg.gifFrames);
        std::vector<super_dither::GifFrame> frames(static_cast<size_t>(nFrames));

        #pragma omp parallel for schedule(dynamic, 1)
        for (int f = 0; f < nFrames; ++f) {
            super_dither::DitherOptions fopt = dopt;
            fopt.animated = true;
            fopt.animPhase = static_cast<double>(f) / static_cast<double>(nFrames);
            fopt.animFrame = f;

            if (fopt.method != super_dither::DitherMethod::Modulation) {
                double th = 6.283185307179586 * fopt.animPhase;
                fopt.gamma = cfg.gamma * (1.0 + 0.06 * std::sin(th));
            }

            auto idx = super_dither::applyDitheringIndexed(continuous, fopt);
            frames[static_cast<size_t>(f)] = {idx.width, idx.height, std::move(idx.indices)};
        }

        tDither = std::chrono::steady_clock::now();
        super_dither::saveAnimatedGif(cfg.output, frames, palColors, cfg.gifFps, true);
        tEnd = std::chrono::steady_clock::now();
    } else {
        auto dithered = super_dither::applyDithering(continuous, dopt);
        tDither = std::chrono::steady_clock::now();

        std::string desc = "super-dither: subject=" + subjectLabel + ", dither=" + cfg.ditherName +
                           ", palette=" + cfg.paletteName + ", " + std::to_string(cfg.dpi) + " DPI";
        super_dither::savePngWithDpi(cfg.output, dithered, cfg.dpi, desc);
        tEnd = std::chrono::steady_clock::now();
    }

    auto ms = [](auto a, auto b) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(b - a).count();
    };

    double printW = static_cast<double>(cfg.width) / cfg.dpi;
    double printH = static_cast<double>(cfg.height) / cfg.dpi;

    std::cout << "super-dither -> " << cfg.output << "\n"
              << "  Subject    : " << subjectLabel << "\n";
    if (cfg.svgMode) {
        std::cout << "  Vector SVG : " << cfg.width << " x " << cfg.height << " viewBox ("
                  << std::fixed << std::setprecision(2) << printW << "\" x " << printH << "\")\n";
    } else if (cfg.gifMode) {
        std::cout << "  Animation  : " << cfg.width << " x " << cfg.height << " px, "
                  << cfg.gifFrames << " frames @ " << cfg.gifFps << " FPS (seamless infinite loop)\n";
    } else {
        std::cout << "  Resolution : " << cfg.width << " x " << cfg.height << " px @ " << cfg.dpi
                  << " DPI (" << std::fixed << std::setprecision(2) << printW << "\" x " << printH << "\")\n";
    }
    std::cout << "  Style      : dither=" << cfg.ditherName
              << ", palette=" << cfg.paletteName
              << ", dot-scale=" << cfg.dotScale << "px\n";
    if (cfg.imagePath.empty() && cfg.promptText.empty()) {
        std::cout << "  Geometry   : " << numVerts << " vertices, " << numTris << " triangles\n";
    }
    std::cout << "  Timings    : " << ms(t0, tEnd) << "ms\n";
    return 0;
}
