# super-dither

A fast, self-contained **C++20 dithering & engraving engine** packaged in a lightweight (~3.5 MB) **Tauri v2** desktop studio for macOS, Windows, and Linux. Turn any image, Wavefront 3D `.obj` model, or text prompt into 300 DPI archival 1-bit prints, multi-color risographs, Rutt-Etra topographic scanline halftones, or seamless looping GIFs—with exact print DPI metadata (`pHYs`), drag-and-drop split comparison, and zero heavy runtime dependencies.

## Download

Grab the latest native desktop installer from **[GitHub Releases](https://github.com/natrej/super-dither/releases)**:

- **macOS**: `.dmg` (Apple Silicon & Intel, macOS 11+)
- **Windows**: `.exe` (personal) or `.msi` (enterprise)
- **Linux**: `.deb` or `.AppImage`

> **macOS first launch:** The macOS `.dmg` builds are ad-hoc signed (not Apple-notarized). If macOS warns that the app is damaged or can't be opened after dragging it to **Applications**, run:
> ```bash
> xattr -cr "/Applications/Super Dither.app"
> ```

## CLI Quick Start

Requires `g++` (C++20) and `zlib`.

```bash
make

# Dither an image at 300 DPI
./super-dither --image photo.png --dither modulation --palette marathon -o print.png

# Export a seamless looping GIF
./super-dither --image photo.png --gif --dither modulation --palette moonlight -o loop.gif

# Generate from a text prompt (requires GEMINI_API_KEY or OPENAI_API_KEY)
./super-dither --prompt "a lone lighthouse in a storm" --dither atkinson --palette ink -o lighthouse.png

# Engrave a 3D Wavefront .obj mesh
./super-dither --obj model.obj --yaw 25 --dither atkinson --palette ink --border -o model.png
```

Run `./super-dither --help` for all flags.

## Algorithms & Palettes

- **Dither modes:** `modulation`, `bluenoise`, `atkinson`, `jjn`, `floyd`, `stucki`, `bayer8`, `halftone`, `crosshatch`
- **Palettes:** `marathon`, `solar`, `moonlight`, `pastel`, `brimstone`, `risograph`, `ink`, `etching`, `obsidian`, `noir`, `cobalt`, `sanguine` (+ custom & auto-extracted palettes)

## Build Desktop App From Source

```bash
cd app
npm install
npm run build
```

Pushes to `main` automatically update the rolling `latest` pre-release; pushing a `v*` tag publishes a versioned GitHub Release.
