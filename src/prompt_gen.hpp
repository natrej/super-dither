#pragma once

#include "dither.hpp"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <process.h>
#  include <windows.h>
#elif defined(__APPLE__)
#  include <mach-o/dyld.h>
#  include <sys/types.h>
#  include <sys/wait.h>
#  include <unistd.h>
#else
#  include <sys/types.h>
#  include <sys/wait.h>
#  include <unistd.h>
#endif

namespace super_dither {

inline int currentProcessId() {
#if defined(_WIN32)
    return static_cast<int>(_getpid());
#else
    return static_cast<int>(getpid());
#endif
}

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

inline std::filesystem::path currentExecutablePath() {
    namespace fs = std::filesystem;
    std::error_code ec;
#if defined(_WIN32)
    char buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameA(nullptr, buf, static_cast<DWORD>(sizeof(buf)));
    if (n > 0 && n < sizeof(buf)) return fs::path(std::string(buf, n));
#elif defined(__APPLE__)
    uint32_t sz = 0;
    _NSGetExecutablePath(nullptr, &sz);
    if (sz > 0) {
        std::string buf(sz, '\0');
        if (_NSGetExecutablePath(buf.data(), &sz) == 0) {
            fs::path p(buf.c_str());
            fs::path canon = fs::weakly_canonical(p, ec);
            return ec ? p : canon;
        }
    }
#else
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    if (!ec && !p.empty()) return p;
#endif
    return {};
}

inline std::string resolveGeneratorScript() {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (const char* envScript = std::getenv("SUPER_DITHER_SCRIPT")) {
        if (*envScript != '\0' && fs::exists(fs::path(envScript), ec)) {
            return std::string(envScript);
        }
    }
    fs::path exePath = currentExecutablePath();
    if (!exePath.empty()) {
        fs::path exeDir = exePath.parent_path();
        // Check directly beside binary, inside Tauri/macOS bundle resources, and parent directories
        const fs::path candidates[] = {
            exeDir / "scripts" / "generate_base.py",
            exeDir / "resources" / "scripts" / "generate_base.py",
            exeDir / "generate_base.py",
            exeDir / ".." / "Resources" / "resources" / "scripts" / "generate_base.py",
            exeDir / ".." / "Resources" / "scripts" / "generate_base.py",
            exeDir / ".." / "Resources" / "generate_base.py",
            exeDir / ".." / "scripts" / "generate_base.py"
        };
        for (const auto& c : candidates) {
            if (fs::exists(c, ec)) return c.string();
        }
    }
    fs::path localPath = fs::path("scripts") / "generate_base.py";
    if (fs::exists(localPath, ec)) return localPath.string();

    throw std::runtime_error("Could not locate scripts/generate_base.py next to super-dither binary");
}

} // namespace detail

inline void generatePhotorealisticBase(const PromptGenConfig& cfg) {
    const std::string scriptPath = detail::resolveGeneratorScript();
    const std::string aspect = detail::pickAspectRatio(cfg.width, cfg.height);
    const std::string style = detail::pickPromptStyle(cfg.palette);

#if defined(_WIN32)
    const std::string pyBin = "python";
#else
    const std::string pyBin = "python3";
#endif

    std::vector<std::string> args = {
        pyBin,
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

#if defined(_WIN32)
    // Escape each argument for Windows CreateProcess command-line rules via _spawnvp
    std::vector<std::string> quoted;
    quoted.reserve(args.size());
    for (const auto& a : args) {
        std::string q = "\"";
        for (char ch : a) {
            if (ch == '"') q += "\\\"";
            else q += ch;
        }
        q += "\"";
        quoted.push_back(std::move(q));
    }
    std::vector<const char*> argv;
    argv.reserve(quoted.size() + 1);
    for (const auto& s : quoted) argv.push_back(s.c_str());
    argv.push_back(nullptr);

    intptr_t rc = _spawnvp(_P_WAIT, pyBin.c_str(), argv.data());
    if (rc != 0) {
        throw std::runtime_error("Photorealistic prompt generation failed (exit code " + std::to_string(rc) + ")");
    }
#else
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
        execvp(pyBin.c_str(), argv.data());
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
#endif
}

} // namespace super_dither
