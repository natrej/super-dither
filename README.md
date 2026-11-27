# super-dither

A self-contained **C++20 high-DPI procedural 3D software renderer & dithering engine** for generating museum-grade 1-bit archival engravings and multi-color risograph prints directly from procedural 3D triangle meshes — complete with multi-scale Screen-Space Ambient Occlusion (SSAO), custom engraving shaders, serpentine error diffusion, and lossless PNG output with exact `pHYs` print DPI metadata.

## Gallery (2400 × 3000 px @ 300 DPI)

| Botanical Flower (Atkinson / Ink) | Botanical Flower (JJN / Risograph) | Hell / Inferno (Atkinson / Etching) | Hell / Inferno (JJN / Brimstone) |
| :---: | :---: | :---: | :---: |
| ![Flower Ink](examples/flower_ink_atkinson_300dpi.png) | ![Flower Risograph](examples/flower_risograph_jjn_300dpi.png) | ![Hell Etching](examples/hell_etching_atkinson_300dpi.png) | ![Hell Brimstone](examples/hell_brimstone_jjn_300dpi.png) |

## Build

Requires `g++` (C++20 with OpenMP) and `zlib` (`-lz`). Zero other third-party dependencies.

```bash
make
```

## Usage

```bash
# Botanical Flower — 300 DPI archival ink (Atkinson dithering)
./super-dither --scene flower -o flower.png --dither atkinson --palette ink --dpi 300 --dot-scale 2

# Botanical Flower — 7-color botanical risograph (Jarvis-Judice-Ninke)
./super-dither --scene flower -o flower_riso.png --dither jjn --palette risograph --dpi 300 --dot-scale 2

# Hell / Inferno — 7-color Brimstone risograph (Jarvis-Judice-Ninke)
./super-dither --scene hell -o hell_brimstone.png --dither jjn --palette brimstone --dpi 300 --dot-scale 2

# Hell / Inferno — 1-bit Gustave Doré archival etching (Atkinson)
./super-dither --scene hell -o hell_etching.png --dither atkinson --palette etching --dpi 300 --dot-scale 2

# Ultra-fine 600 DPI print with native 1px micro-stipple
./super-dither --scene flower -o flower_600dpi.png -w 3600 -h 4500 --dpi 600 --dot-scale 1 --dither jjn

# Regenerate all 6 showcase examples
make examples
```

### CLI Options

| Flag | Default | Description |
| --- | --- | --- |
| `-s, --scene <name>` | `flower` | Procedural 3D scene: `flower` or `hell` |
| `-o, --output <path>` | `<scene>.png` | Output PNG filepath |
| `-w, --width <px>` | `2400` | Output image width in pixels |
| `-h, --height <px>` | `3000` | Output image height in pixels |
| `--dpi <n>` | `300` | Physical DPI written to the PNG `pHYs` chunk |
| `--dot-scale <n>` | `2` | Crisp dither dot block size in pixels (`1` = native 1px dots) |
| `--dither <mode>` | `atkinson` | `atkinson`, `floyd`, `jjn`, `stucki`, or `bayer8` |
| `--palette <preset>` | scene default | `ink`, `noir`, `cobalt`, `risograph`, `etching`, `obsidian`, `brimstone`, `sanguine` |
| `--gamma <val>` | `1.0` | Pre-dither tonal gamma curve |
| `--openness <val>` | `1.0` | `[flower]` Petal bloom openness factor (`0.75`–`1.15`) |
| `--no-border` | off | `[hell]` Full-bleed render without double-ruled archival frame |
| `--seed <n>` | scene default | Deterministic procedural geometry seed |
| `--no-serpentine` | off | Disable alternating scanline serpentine error diffusion |

## Architecture

- [`src/math3d.hpp`](src/math3d.hpp) — 3D vector math, rotations, deterministic PRNG, value noise, FBM, and ridged multifractal noise.
- [`src/dither.hpp`](src/dither.hpp) — High-DPI dithering engine implementing serpentine Atkinson, Floyd-Steinberg, Jarvis-Judice-Ninke, Stucki, and Bayer 8×8 algorithms across 8 curated 1-bit and 7-color palettes.
- [`src/png_writer.hpp`](src/png_writer.hpp) — Standalone lossless PNG encoder (`zlib` Sub-filtered scanlines) writing exact `pHYs` physical print DPI chunks and `tEXt` metadata.
- [`src/scene_flower.hpp`](src/scene_flower.hpp) — Procedural 170,780-triangle botanical flower generator (golden-angle pistil dome, 92 stamens with bilobed anthers, 5 layered whorls of veined/ruffled petals, calyx sepals, fluted stem, and serrated trifoliate leaves) + studio botanical G-buffer renderer with SSAO and copperplate contour hairlines.
- [`src/scene_hell.hpp`](src/scene_hell.hpp) — Procedural 103,732-triangle Inferno scene generator (fractured basalt cliffs, molten lava river with obsidian crags, pointed Gothic ogive viaduct bridge with cloaked pilgrims, Pandemonium cathedral towers and rose-window archway, interlocking 3D catenary chains, gnarled dead thorn trees, and circling bat-winged silhouettes) + Doré chiaroscuro volumetric renderer.
- [`src/main.cpp`](src/main.cpp) — Unified CLI entry point.
