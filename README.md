# super-dither

A self-contained **C++20 high-DPI dithering & engraving engine** for generating museum-grade 1-bit archival prints, multi-color risographs, and *Marathon*-style topographic scanline halftones from **photorealistic text prompts (`--prompt`)**, **photorealistic images (`--image`)**, **external Wavefront `.obj` 3D scans (`--obj`)**, or **procedural 3D scenes (`--scene`)** — powered by one unified engine, serpentine error diffusion, Rutt-Etra scanline modulation, and a lossless PNG encoder with exact `pHYs` print DPI metadata.

## Gallery (2400 × 3000 px @ 300 DPI)

| Flower (Ink) | Hell (Brimstone) | Moon & Sea (Cobalt) | Dungeon Skeleton (Etching) | Dungeon Skeleton (Marathon) |
| :---: | :---: | :---: | :---: | :---: |
| ![Flower Ink](examples/flower_ink_atkinson_300dpi.png) | ![Hell Brimstone](examples/hell_brimstone_jjn_300dpi.png) | ![Moon Cobalt](examples/moon_cobalt_atkinson_300dpi.png) | ![Dungeon Etching](examples/dungeon_etching_atkinson_300dpi.png) | ![Dungeon Marathon](examples/dungeon_marathon_modulation_300dpi.png) |

## Build (CLI)

Requires `g++` (C++20 with OpenMP) and `zlib` (`-lz`). Zero other third-party C++ dependencies (`--prompt` uses Python 3 standard library).

```bash
make
```

## Desktop App (macOS / Windows / Linux)

`app/` packages the native C++20 `super-dither` engine inside a lightweight **Tauri v2** desktop studio with drag-and-drop image/OBJ support, split before/after comparison, live preview across all 12 palettes & 6 dither modes, looping GIF export, and local API key management for `--prompt`:

```bash
# 1. Native desktop app bundle (.dmg / .msi / .exe / .AppImage / .deb)
cd app
npm install
npm run build

# 2. Or launch the zero-dependency local studio UI immediately in a browser
make && node app/dev-server.mjs
```

Pre-built macOS (Apple Silicon & Intel), Windows, and Linux installers are built and published automatically to **GitHub Releases** via [`.github/workflows/build-desktop.yml`](.github/workflows/build-desktop.yml):
- Every push to `main` automatically updates the rolling **`latest`** pre-release with fresh `.dmg`, `.exe`, `.msi`, `.AppImage`, `.deb`, and `SHA256SUMS.txt` installers.
- Pushing any version tag (`git tag v1.0.0 && git push origin v1.0.0`) automatically syncs the app version and publishes an official GitHub Release.

## Usage

### Generate Photorealistic Subjects From Text (`--prompt`)

Set either `GEMINI_API_KEY` (Google AI Studio — recommended) or `OPENAI_API_KEY`, then describe any subject. `super-dither` automatically frames it as a photorealistic chiaroscuro/studio photograph tailored to your palette, downloads the base plate, and dithers it at 300 DPI:

```bash
export GEMINI_API_KEY="your-key-here"   # or OPENAI_API_KEY="sk-..."

# Marathon red topographic scanline modulation (auto-selects --palette marathon)
./super-dither --prompt "a chained skeleton in a dark gothic dungeon" \
  --dither modulation --no-border -o dungeon_marathon.png

# 1-bit archival ink engraving + keep the photorealistic base plate
./super-dither --prompt "a wolf standing in a misty pine forest" \
  --dither atkinson --palette ink --border --save-base wolf_base.png -o wolf_300dpi.png

# 7-color Brimstone risograph using OpenAI explicitly
./super-dither --prompt "an ancient knight in a burning cathedral" \
  --provider openai --dither jjn --palette brimstone -o knight_brimstone.png
```

### Dither Any Photorealistic Image (`--image`)

Feed any photorealistic PNG/PPM/PGM photograph, studio chiaroscuro render, or generated plate straight through all dithering algorithms and print palettes at 300 DPI:

```bash
# Photorealistic Dungeon Skeleton — Marathon topographic scanline modulation (crimson/red/white)
./super-dither --image assets/dungeon_skeleton_photo.png -o dungeon_marathon.png \
  --dither modulation --palette marathon --no-border --dpi 300 --dot-scale 2

# Photorealistic Dungeon Skeleton — 1-bit archival woodcut etching (Atkinson)
./super-dither --image assets/dungeon_skeleton_photo.png -o dungeon_etching.png \
  --dither atkinson --palette etching --border --dpi 300 --dot-scale 2
```

### Animated CRT / Modulation GIFs (`--gif`)

Pass `--gif` (or any `-o *.gif` output path) to generate a seamless looping animated GIF with scrolling Rutt-Etra scanlines, breathing topographic relief, shimmering ocean/CRT waves, and flickering HUD edge brackets — powered by a zero-dependency C++20 GIF89a LZW encoder:

```bash
# Seamless looping Moonlight ocean topographic modulation GIF (720x900, 24 frames @ 12 FPS)
./super-dither --image assets/moonlight_sea_photo.png \
  --gif --frames 24 --fps 12 --dither modulation --palette moonlight --no-border \
  -o examples/moonlight_sea_modulation.gif

# Generate directly from a prompt into a looping Marathon GIF
./super-dither --prompt "a full moon over crashing dark waves" \
  --gif --dither modulation --palette moonlight --no-border -o moonlight.gif
```

### Render Any External `.obj` 3D Model (`--obj`)

`super-dither` automatically centers, normalizes, computes smooth normals (if missing), auto-frames with telephoto perspective, applies multi-scale SSAO + copperplate contours, and dithers any Wavefront `.obj`:

```bash
./super-dither --obj statue.obj -o statue_300dpi.png --yaw 25 --pitch 10 --dither atkinson --palette ink --border
```

### Built-in Procedural 3D Scenes (`--scene`)

```bash
# Botanical Flower — 300 DPI archival ink (Atkinson dithering)
./super-dither --scene flower -o flower.png --dither atkinson --palette ink --dpi 300 --dot-scale 2

# Hell / Inferno — 7-color Brimstone risograph (Jarvis-Judice-Ninke)
./super-dither --scene hell -o hell_brimstone.png --dither jjn --palette brimstone --dpi 300 --dot-scale 2

# Moon Over the Sea — Prussian blue cobalt engraving (Atkinson)
./super-dither --scene moon -o moon_cobalt.png --dither atkinson --palette cobalt --dpi 300 --dot-scale 2
```

### CLI Options

| Flag | Default | Description |
| --- | --- | --- |
| `-p, --prompt "<text>"` | — | Generate a photorealistic studio base plate from text (`GEMINI_API_KEY` or `OPENAI_API_KEY`) |
| `--provider <name>` | `auto` | `[prompt]` Image API provider: `auto`, `gemini`, or `openai` (`SUPER_DITHER_API_BASE` supported) |
| `--model <id>` | provider default | `[prompt]` Override image generation model ID (or set `SUPER_DITHER_MODEL`) |
| `--save-base <path.png>` | temp file | `[prompt]` Keep the generated photorealistic base PNG instead of deleting after dithering |
| `--raw-prompt` | off | `[prompt]` Send prompt verbatim without the automatic photorealistic chiaroscuro lighting enhancer |
| `--gif` | auto on `*.gif` | Output a seamless infinite-loop animated GIF (defaults `720×900`, `dot-scale=1`) |
| `--frames <n>` | `24` | `[gif]` Number of frames in the seamless animation loop |
| `--fps <n>` | `12` | `[gif]` Playback frame rate in frames per second (`1`–`50`) |
| `-i, --image <path>` | — | Load any photorealistic raster image (PNG, PPM `P6`, or PGM `P5`) |
| `--obj <path.obj>` | — | Render any external Wavefront `.obj` 3D mesh |
| `-s, --scene <name>` | `flower` | Built-in procedural scene: `flower`, `hell`, `moon`, or `dungeon` |
| `-o, --output <path>` | `<subject>.png` | Output PNG or GIF filepath |
| `-w, --width <px>` | `2400` (`720` GIF) | Output image width in pixels |
| `-h, --height <px>` | `3000` (`900` GIF) | Output image height in pixels |
| `--dpi <n>` | `300` | Physical DPI written to the PNG `pHYs` chunk |
| `--dot-scale <n>` | `2` (`1` GIF) | Crisp dither dot block size in pixels (`1` = native 1px stipple) |
| `--dither <mode>` | `atkinson` | `atkinson`, `floyd`, `jjn`, `stucki`, `bayer8`, or `modulation` (Rutt-Etra scanline halftone) |
| `--palette <preset>` | subject default | `ink`, `noir`, `cobalt`, `risograph`, `moonlight`, `etching`, `obsidian`, `brimstone`, `sanguine`, `marathon`, `solar`, `pastel` |
| `--gamma <val>` | `1.0` | Pre-dither tonal gamma curve |
| `--yaw <deg>` / `--pitch <deg>` | `0` | `[obj]` Model rotation around Y / X axes |
| `--closeup` | off | `[dungeon]` Heroic close-up screaming skull & chained dungeon bust framing |
| `--border` / `--no-border` | scene default | Enable or disable double-ruled archival plate frame |
| `--no-glitch` | off | `[modulation]` Disable geometric HUD edge-accent markers |
| `--openness <val>` | `1.0` | `[flower]` Petal bloom openness factor (`0.75`–`1.15`) |
| `--seed <n>` | scene default | Deterministic procedural geometry seed |
| `--no-serpentine` | off | Disable alternating scanline serpentine error diffusion |

## Architecture

One unified engine — zero new renderers needed for any subject:

- [`src/prompt_gen.hpp`](src/prompt_gen.hpp) & [`scripts/generate_base.py`](scripts/generate_base.py) — Safe `fork`/`execvp` bridge + stdlib-only photorealistic image generator supporting Google Gemini/Imagen and OpenAI APIs.
- [`src/image_loader.hpp`](src/image_loader.hpp) — Zero-dependency PNG (8/16-bit, all scanline filters via `zlib`) & PPM/PGM raster loader with aspect-preserving cover resampling.
- [`src/gif_writer.hpp`](src/gif_writer.hpp) — Standalone pure C++20 animated GIF89a LZW encoder with exact Global Color Table & Netscape 2.0 infinite loop.
- [`src/scene.hpp`](src/scene.hpp) — Core `Mesh`, `Camera`, `Light`, `Material`, `EngravingConfig`, and `Scene` descriptors.
- [`src/renderer.hpp`](src/renderer.hpp) — Single shared software G-buffer rasterizer, OpenMP multi-scale SSAO, lighting/material evaluator, copperplate silhouette contours, and archival border framing.
- [`src/mesh_primitives.hpp`](src/mesh_primitives.hpp) — Shared procedural 3D primitives.
- [`src/obj_loader.hpp`](src/obj_loader.hpp) — Zero-dependency Wavefront `.obj` loader with automatic fan triangulation & smooth normal synthesis.
- [`src/dither.hpp`](src/dither.hpp) — Serpentine Atkinson, Floyd-Steinberg, Jarvis-Judice-Ninke, Stucki, Bayer 8×8, and animated topographic Rutt-Etra `modulation` scanline dithering across 10 curated palettes (including `marathon` & `moonlight`).
- [`src/png_writer.hpp`](src/png_writer.hpp) — Standalone lossless PNG encoder (`zlib` Sub-filtered scanlines) embedding exact `pHYs` physical DPI metadata.
- [`src/math3d.hpp`](src/math3d.hpp) — 3D vector math, rotations, deterministic PRNG, value noise, FBM, and ridged multifractal noise.
- [`src/scenes/`](src/scenes/) — Modular procedural scene builders (`flower_scene.hpp`, `hell_scene.hpp`, `moon_sea_scene.hpp`, `dungeon_skeleton_scene.hpp`).
- [`src/main.cpp`](src/main.cpp) — Unified CLI entry point.
