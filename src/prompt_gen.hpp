#pragma once

#include "dither.hpp"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace super_dither {

struct PromptGenConfig {
    std::string prompt;
    std::string outputPngPath;
    std::string provider = "auto"; // auto | gemini | openai
    std::string model;             // optional explicit model ID
    int width = 2400;
    int height = 3000;
    PalettePreset palette = PalettePreset::Marathon;
    bool rawPrompt = false;
};

namespace detail {

inline std::string pickAspectRatio(int w, int h) {
    const double r = static_cast<double>(w) / std::max(1.0, static_cast<double>(h));
    struct Choice { const char* label; double ratio; };
    static constexpr Choice choices[] = {
        {"1:1",  1.0},
        {"3:4",  0.75},
        {"4:3",  4.0 / 3.0},
        {"2:3",  2.0 / 3.0},
        {"3:2",  1.5},
        {"9:16", 9.0 / 16.0},
        {"16:9", 16.0 / 9.0}
    };
    const char* best = "3:4";
    double bestDiff = 1e9;
    for (const auto& c : choices) {
        double d = std::abs(r - c.ratio);
        if (d < bestDiff) {
            bestDiff = d;
            best = c.label;
        }
    }
    return best;
}

inline std::string pickPromptStyle(PalettePreset palette) {
    if (isMultiColorPalette(palette)) return "color";
    if (isDarkBackgroundPalette(palette)) return "chiaroscuro";
    return "monochrome";
}

inline std::string resolveGeneratorScript() {
    namespace fs = std::filesystem;
    // 1. Check relative to executable location (/proc/self/exe on Linux)
    std::error_code ec;
    fs::path exePath = fs::read_symlink("/proc/self/exe", ec);
    if (!ec && !exePath.empty()) {
        fs::path besideExe = exePath.parent_path() / "scripts" / "generate_base.py";
        if (fs::exists(besideExe, ec)) return besideExe.string();
    }
    // 2. Check current working directory
    fs::path localPath = fs::path("scripts") / "generate_base.py";
    if (fs::exists(localPath, ec)) return localPath.string();

    throw std::runtime_error("Could not locate scripts/generate_base.py next to super-dither binary");
}

} // namespace detail

inline void generatePhotorealisticBase(const PromptGenConfig& cfg) {
    const std::string scriptPath = detail::resolveGeneratorScript();
    const std::string aspect = detail::pickAspectRatio(cfg.width, cfg.height);
    const std::string style = detail::pickPromptStyle(cfg.palette);

    std::vector<std::string> args = {
        "python3",
        scriptPath,
        "--prompt", cfg.prompt,
        "--output", cfg.outputPngPath,
        "--style", style,
        "--aspect", aspect,
        "--provider", cfg.provider
    };
    if (!cfg.model.empty()) {
        args.push_back("--model");
        args.push_back(cfg.model);
    }
    if (cfg.rawPrompt) {
        args.push_back("--raw-prompt");
    }

    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (auto& s : args) argv.push_back(s.data());
    argv.push_back(nullptr);

    // Execute directly via fork/execvp with zero shell interpolation
    pid_t pid = fork();
    if (pid < 0) {
        throw std::runtime_error("fork() failed while launching prompt image generator");
    }
    if (pid == 0) {
        execvp("python3", argv.data());
        std::cerr << "Error: failed to execute python3 for --prompt mode\n";
        _exit(127);
    }

    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        throw std::runtime_error("waitpid() failed while waiting for prompt image generator");
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        int code = WIFEXITED(status) ? WEXITSTATUS(status) : 1;
        throw std::runtime_error("Photorealistic prompt generation failed (exit code " + std::to_string(code) + ")");
    }
}

} // namespace super_dither
