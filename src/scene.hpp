#pragma once

#include "math3d.hpp"

#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace super_dither {

struct Vertex {
    Vec3 pos;
    Vec3 normal;
    double u = 0.0;
    double v = 0.0;
    double extra = 0.0; // scene-defined scalar (e.g., whorl fraction, heat hint)
};

struct Triangle {
    uint32_t i0, i1, i2;
    uint16_t materialId = 0;
    uint16_t partId = 1; // distinct IDs get crisp copperplate overlap contours
};

struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<Triangle> triangles;

    void clear() {
        vertices.clear();
        triangles.clear();
    }

    // Recompute area-weighted smooth vertex normals (useful for .obj files without normals)
    void computeSmoothNormals() {
        std::vector<Vec3> accum(vertices.size(), Vec3(0, 0, 0));
        for (const auto& t : triangles) {
            const Vec3& a = vertices[t.i0].pos;
            const Vec3& b = vertices[t.i1].pos;
            const Vec3& c = vertices[t.i2].pos;
            Vec3 n = cross(b - a, c - a);
            accum[t.i0] += n;
            accum[t.i1] += n;
            accum[t.i2] += n;
        }
        for (size_t i = 0; i < vertices.size(); ++i) {
            if (accum[i].lengthSq() > 1e-18) {
                vertices[i].normal = normalize(accum[i]);
            } else {
                vertices[i].normal = {0.0, 1.0, 0.0};
            }
        }
    }
};

enum class CameraMode {
    AutoFrameSpecimen, // Automatically frames the mesh tightly with telephoto optics
    LookAt             // Explicit 3D perspective camera
};

struct Camera {
    CameraMode mode = CameraMode::AutoFrameSpecimen;
    // LookAt parameters
    Vec3 position{0.0, 1.85, 9.2};
    Vec3 target{0.0, 0.25, -6.0};
    Vec3 up{0.0, 1.0, 0.0};
    double vFovDeg = 46.0;
    double nearPlane = 0.45;
    // AutoFrameSpecimen parameters
    double specimenDistance = 6.4;
    double marginFraction = 0.085;
};

enum class LightType {
    Directional,
    Point
};

struct Light {
    LightType type = LightType::Directional;
    Vec3 dirOrPos{0.0, 1.0, 0.0}; // Direction TO light (Directional) or world position (Point)
    double intensity = 1.0;
    double wrap = 0.25;           // Soft wrap diffuse for organic/silky surfaces
    double attenQuad = 0.02;      // Quadratic falloff for Point lights
    double specularWeight = 0.0;  // Specular contribution multiplier
    double heatWeight = 0.0;      // Heat contribution for color ramps (e.g. fire/brimstone)
};

// Fragment context passed to optional custom surface shaders
struct SurfaceEvalInput {
    Vec3 worldPos;
    Vec3 normal;
    Vec3 viewDir;
    double depth = 0.0;
    double u = 0.0;
    double v = 0.0;
    double extra = 0.0;
    double ao = 1.0;
    bool backFace = false;
    bool hitBoundary = false;
    double overlapDz = 0.0;
};

struct SurfaceEvalOutput {
    double tone = 0.5;          // Monochrome luminance [0, 1]
    Vec3 color{0.5, 0.5, 0.5};  // RGB color [0, 1] used in multi-color palettes
    double heat = 0.0;          // Optional heat factor for atmospheric color ramps
    bool exemptFromFog = false; // True for incandescent emissives (lava, furnace windows)
};

struct Material {
    std::string name;
    double baseTone = 0.72;
    double ambient = 0.14;
    double diffuseScale = 0.74;
    double specPower = 24.0;
    double specStrength = 0.16;
    double rimStrength = 0.20;
    double aoMin = 0.30;
    double emissive = 0.0;
    Vec3 colorDark{0.10, 0.10, 0.12};
    Vec3 colorMid{0.58, 0.54, 0.50};
    Vec3 colorLight{0.96, 0.94, 0.90};

    // Optional custom shader override: if set, takes full control over surface tone & color
    std::function<SurfaceEvalOutput(const SurfaceEvalInput&, const std::vector<Light>&)> customShader;
};

struct EngravingConfig {
    bool drawBorder = false;          // Double-ruled archival engraving frame
    double borderMarginX = 0.045;
    double borderMarginY = 0.042;
    double contourBoundary = 0.76;    // Outer silhouette contour strength (0 = off)
    double contourOverlap = 0.58;     // Part-overlap contour strength (0 = off)
    double contourDepthBias = 0.015;  // Depth delta threshold for part-overlap contour
    double contourSelfOverlapDz = 0.0; // Optional depth jump threshold for same-part self-overlap contours (0 = off)
    double aoRadiusMin = 6.0;         // Minimum SSAO pixel radius (at 2400px ref)
    double aoRadiusMax = 50.0;        // Maximum SSAO pixel radius (at 2400px ref)
    int aoSamples = 18;
    double aoStrength = 0.76;
    bool aoScaleWithDepth = false;    // True for deep landscape scenes, false for specimen framing
    double sCurveStrength = 0.42;     // Filmic S-curve contrast blend
    double toneGamma = 1.0;           // Pre-S-curve tone power
};

struct Scene {
    std::string name = "scene";
    Mesh mesh;
    Camera camera;
    std::vector<Light> lights;
    std::vector<Material> materials;
    EngravingConfig engraving;

    // Optional background shader: (nx, ny) in [-1, 1] -> {tone, color}
    // If empty, fills clean archival background (paper white or noir black).
    std::function<std::pair<double, Vec3>(double nx, double ny, bool colorMode, bool darkBg)> skyShader;

    // Optional atmospheric post-process on shaded foreground pixels:
    // (nx, ny, depth, worldPos, matId, exemptFromFog, tone, color, heat) -> modified {tone, color}
    std::function<std::pair<double, Vec3>(
        double nx, double ny, double depth, const Vec3& worldPos,
        bool exemptFromFog, double tone, const Vec3& color, double heat, bool colorMode)> atmosphereShader;

    // Optional foreground overlay (e.g., drifting glowing embers):
    // (nx, ny, isBackground, depth, tone, color, colorMode) -> modified {tone, color}
    std::function<std::pair<double, Vec3>(
        double nx, double ny, bool isBackground, double depth,
        double tone, const Vec3& color, bool colorMode)> overlayShader;
};

} // namespace super_dither
