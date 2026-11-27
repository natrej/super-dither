# super-dither

A self-contained **C++20 high-DPI dithering & engraving engine** for generating museum-grade 1-bit archival prints, multi-color risographs, and *Marathon*-style topographic scanline halftones from **photorealistic images (`--image`)**, **external Wavefront `.obj` 3D scans (`--obj`)**, or **procedural 3D scenes (`--scene`)** — powered by one unified C++20 rasterizer/loader, serpentine error diffusion, Rutt-Etra scanline modulation, and a lossless PNG encoder with exact `pHYs` print DPI metadata.

## Gallery (2400 × 3000 px @ 300 DPI)

| Flower (Ink) | Hell (Brimstone) | Moon & Sea (Cobalt) | Dungeon Skeleton (Etching) | Dungeon Skeleton (Marathon) |
| :---: | :---: | :---: | :---: | :---: |
| ![Flower Ink](examples/flower_ink_atkinson_300dpi.png) | ![Hell Brimstone](examples/hell_brimstone_jjn_300dpi.png) | ![Moon Cobalt](examples/moon_cobalt_atkinson_300dpi.png) | ![Dungeon Etching](examples/dungeon_etching_atkinson_300dpi.png) | ![Dungeon Marathon](examples/dungeon_marathon_modulation_300dpi.png) |

## Build

Requires `g++` (C++20 with OpenMP) and `zlib` (`-lz`). Zero other third-party dependencies.

```bash
make
```

## Usage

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
| `-i, --image <path>` | — | Load any photorealistic raster image (PNG, PPM `P6`, or PGM `P5`) |
| `--obj <path.obj>` | — | Render any external Wavefront `.obj` 3D mesh |
| `-s, --scene <name>` | `flower` | Built-in procedural scene: `flower`, `hell`, `moon`, or `dungeon` |
| `-o, --output <path>` | `<subject>.png` | Output PNG filepath |
| `-w, --width <px>` | `2400` | Output image width in pixels |
| `-h, --height <px>` | `3000` | Output image height in pixels |
| `--dpi <n>` | `300` | Physical DPI written to the PNG `pHYs` chunk |
| `--dot-scale <n>` | `2` | Crisp dither dot block size in pixels (`1` = native 1px stipple) |
| `--dither <mode>` | `atkinson` | `atkinson`, `floyd`, `jjn`, `stucki`, `bayer8`, or `modulation` (Rutt-Etra scanline halftone) |
| `--palette <preset>` | subject default | `ink`, `noir`, `cobalt`, `risograph`, `moonlight`, `etching`, `obsidian`, `brimstone`, `sanguine`, `marathon` |
| `--gamma <val>` | `1.0` | Pre-dither tonal gamma curve |
| `--yaw <deg>` / `--pitch <deg>` | `0` | `[obj]` Model rotation around Y / X axes |
| `--closeup` | off | `[dungeon]` Heroic close-up screaming skull & chained dungeon bust framing |
| `--border` / `--no-border` | scene default | Enable or disable double-ruled archival plate frame |
| `--no-glitch` | off | `[modulation]` Disable geometric Marathon red edge-accent markers |
| `--openness <val>` | `1.0` | `[flower]` Petal bloom openness factor (`0.75`–`1.15`) |
| `--seed <n>` | scene default | Deterministic procedural geometry seed |
| `--no-serpentine` | off | Disable alternating scanline serpentine error diffusion |

## Architecture

One unified engine — zero new renderers needed for any subject:

- [`src/image_loader.hpp`](src/image_loader.hpp) — Zero-dependency PNG (8/16-bit, all scanline filters via `zlib`) & PPM/PGM raster loader with aspect-preserving cover resampling.
- [`src/scene.hpp`](src/scene.hpp) — Core `Mesh`, `Camera`, `Light`, `Material`, `EngravingConfig`, and `Scene` descriptors.
- [`src/renderer.hpp`](src/renderer.hpp) — Single shared software G-buffer rasterizer, OpenMP multi-scale SSAO, lighting/material evaluator, copperplate silhouette contours, and archival border framing.
- [`src/mesh_primitives.hpp`](src/mesh_primitives.hpp) — Shared procedural 3D primitives.
- [`src/obj_loader.hpp`](src/obj_loader.hpp) — Zero-dependency Wavefront `.obj` loader with automatic fan triangulation & smooth normal synthesis.
- [`src/dither.hpp`](src/dither.hpp) — Serpentine Atkinson, Floyd-Steinberg, Jarvis-Judice-Ninke, Stucki, Bayer 8×8, and topographic Rutt-Etra `modulation` scanline dithering across 10 curated palettes (including `marathon`).
- [`src/png_writer.hpp`](src/png_writer.hpp) — Standalone lossless PNG encoder (`zlib` Sub-filtered scanlines) embedding exact `pHYs` physical DPI metadata.
- [`src/math3d.hpp`](src/math3d.hpp) — 3D vector math, rotations, deterministic PRNG, value noise, FBM, and ridged multifractal noise.
- [`src/scenes/`](src/scenes/) — Modular procedural scene builders (`flower_scene.hpp`, `hell_scene.hpp`, `moon_sea_scene.hpp`, `dungeon_skeleton_scene.hpp`).
- [`src/main.cpp`](src/main.cpp) — Unified CLI entry point.
