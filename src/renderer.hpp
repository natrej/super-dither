#pragma once

#include "dither.hpp"
#include "math3d.hpp"
#include "scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace super_dither {

struct RenderOptions {
    int width = 2400;
    int height = 3000;
    bool colorMode = false;
    bool darkBackground = false;
};

struct GBufferPixel {
    float z = std::numeric_limits<float>::infinity();
    float wx = 0.0f, wy = 0.0f, wz = 0.0f;
    float nx = 0.0f, ny = 0.0f, nz = 1.0f;
    float u = 0.0f, v = 0.0f, extra = 0.0f;
    uint16_t partId = 0;
    uint16_t materialId = 0;
};

class Renderer {
public:
    RenderImage render(const Scene& scene, const RenderOptions& opt) const {
        const int W = opt.width;
        const int H = opt.height;
        const auto& eng = scene.engraving;
        const auto& mesh = scene.mesh;

        // Archival plate inner bounds
        const int marginX = eng.drawBorder ? static_cast<int>(std::round(W * eng.borderMarginX)) : 0;
        const int marginY = eng.drawBorder ? static_cast<int>(std::round(H * eng.borderMarginY)) : 0;
        const int innerX0 = marginX;
        const int innerY0 = marginY;
        const int innerX1 = W - marginX;
        const int innerY1 = H - marginY;
        const int innerW = innerX1 - innerX0;
        const int innerH = innerY1 - innerY0;

        // 1. Project mesh vertices using either AutoFrameSpecimen or LookAt camera
        struct ProjVert {
            double sx, sy;
            double z; // camera-space forward depth
            bool valid;
        };
        std::vector<ProjVert> proj(mesh.vertices.size());
        Vec3 camPos(0.0, 0.0, 6.4);

        if (scene.camera.mode == CameraMode::AutoFrameSpecimen) {
            Vec3 bMin(1e9, 1e9, 1e9);
            Vec3 bMax(-1e9, -1e9, -1e9);
            for (const auto& v : mesh.vertices) {
                bMin.x = std::min(bMin.x, v.pos.x);
                bMin.y = std::min(bMin.y, v.pos.y);
                bMin.z = std::min(bMin.z, v.pos.z);
                bMax.x = std::max(bMax.x, v.pos.x);
                bMax.y = std::max(bMax.y, v.pos.y);
                bMax.z = std::max(bMax.z, v.pos.z);
            }
            Vec3 center = (bMin + bMax) * 0.5;
            double maxExtent = std::max({bMax.x - bMin.x, bMax.y - bMin.y, bMax.z - bMin.z, 1e-4});
            double dist = std::max(scene.camera.specimenDistance, maxExtent * 2.2);
            camPos = Vec3(center.x, center.y + maxExtent * 0.015, bMax.z + dist);

            double minPx = 1e9, maxPx = -1e9;
            double minPy = 1e9, maxPy = -1e9;
            for (size_t i = 0; i < mesh.vertices.size(); ++i) {
                Vec3 rel = mesh.vertices[i].pos - camPos;
                double depth = -rel.z;
                double invZ = 1.0 / std::max(0.1, depth);
                double px = rel.x * invZ;
                double py = rel.y * invZ;
                proj[i] = {px, py, depth, depth > 0.1};
                if (depth > 0.1) {
                    minPx = std::min(minPx, px);
                    maxPx = std::max(maxPx, px);
                    minPy = std::min(minPy, py);
                    maxPy = std::max(maxPy, py);
                }
            }

            double spanX = std::max(1e-5, maxPx - minPx);
            double spanY = std::max(1e-5, maxPy - minPy);
            double usableW = innerW * (1.0 - 2.0 * scene.camera.marginFraction);
            double usableH = innerH * (1.0 - 2.0 * scene.camera.marginFraction);
            double scale = std::min(usableW / spanX, usableH / spanY);

            double midPx = 0.5 * (minPx + maxPx);
            double midPy = 0.5 * (minPy + maxPy);
            double cx = innerX0 + innerW * 0.5;
            double cy = innerY0 + innerH * 0.5;

            for (auto& pv : proj) {
                pv.sx = cx + (pv.sx - midPx) * scale;
                pv.sy = cy - (pv.sy - midPy) * scale;
            }
        } else {
            camPos = scene.camera.position;
            Vec3 camFwd = normalize(scene.camera.target - camPos);
            Vec3 camRight = normalize(cross(camFwd, scene.camera.up));
            Vec3 camUp = normalize(cross(camRight, camFwd));

            double vFovRad = scene.camera.vFovDeg * PI / 180.0;
            double focalY = (innerH * 0.5) / std::tan(vFovRad * 0.5);
            double focalX = focalY;
            double cx = innerX0 + innerW * 0.5;
            double cy = innerY0 + innerH * 0.5;

            for (size_t i = 0; i < mesh.vertices.size(); ++i) {
                Vec3 rel = mesh.vertices[i].pos - camPos;
                double cz = dot(rel, camFwd);
                double cxv = dot(rel, camRight);
                double cyv = dot(rel, camUp);
                if (cz > scene.camera.nearPlane) {
                    double invZ = 1.0 / cz;
                    proj[i] = {cx + cxv * focalX * invZ, cy - cyv * focalY * invZ, cz, true};
                } else {
                    proj[i] = {0, 0, cz, false};
                }
            }
        }

        // 2. Perspective-correct high-DPI G-Buffer rasterization
        std::vector<GBufferPixel> gbuf(static_cast<size_t>(W) * static_cast<size_t>(H));

        auto edgeFn = [](double ax, double ay, double bx, double by, double px, double py) -> double {
            return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
        };

        for (const auto& tri : mesh.triangles) {
            const auto& p0 = proj[tri.i0];
            const auto& p1 = proj[tri.i1];
            const auto& p2 = proj[tri.i2];
            if (!p0.valid || !p1.valid || !p2.valid) continue;

            double area = edgeFn(p0.sx, p0.sy, p1.sx, p1.sy, p2.sx, p2.sy);
            if (std::abs(area) < 1e-6) continue;

            uint32_t i0 = tri.i0, i1 = tri.i1, i2 = tri.i2;
            if (area < 0.0) {
                std::swap(i1, i2);
                area = -area;
            }
            const auto& q0 = proj[i0];
            const auto& q1 = proj[i1];
            const auto& q2 = proj[i2];
            const auto& v0 = mesh.vertices[i0];
            const auto& v1 = mesh.vertices[i1];
            const auto& v2 = mesh.vertices[i2];

            int minX = std::max(innerX0, static_cast<int>(std::floor(std::min({q0.sx, q1.sx, q2.sx}))));
            int maxX = std::min(innerX1 - 1, static_cast<int>(std::ceil(std::max({q0.sx, q1.sx, q2.sx}))));
            int minY = std::max(innerY0, static_cast<int>(std::floor(std::min({q0.sy, q1.sy, q2.sy}))));
            int maxY = std::min(innerY1 - 1, static_cast<int>(std::ceil(std::max({q0.sy, q1.sy, q2.sy}))));
            if (minX > maxX || minY > maxY) continue;

            double invArea = 1.0 / area;
            double iz0 = 1.0 / q0.z;
            double iz1 = 1.0 / q1.z;
            double iz2 = 1.0 / q2.z;

            for (int y = minY; y <= maxY; ++y) {
                double py = y + 0.5;
                size_t rowOff = static_cast<size_t>(y) * static_cast<size_t>(W);
                for (int x = minX; x <= maxX; ++x) {
                    double px = x + 0.5;
                    double w0 = edgeFn(q1.sx, q1.sy, q2.sx, q2.sy, px, py);
                    if (w0 < 0.0) continue;
                    double w1 = edgeFn(q2.sx, q2.sy, q0.sx, q0.sy, px, py);
                    if (w1 < 0.0) continue;
                    double w2 = edgeFn(q0.sx, q0.sy, q1.sx, q1.sy, px, py);
                    if (w2 < 0.0) continue;

                    w0 *= invArea;
                    w1 *= invArea;
                    w2 *= invArea;

                    double invZ = w0 * iz0 + w1 * iz1 + w2 * iz2;
                    float z = static_cast<float>(1.0 / invZ);

                    auto& pix = gbuf[rowOff + static_cast<size_t>(x)];
                    if (z < pix.z) {
                        double c0 = (w0 * iz0) * z;
                        double c1 = (w1 * iz1) * z;
                        double c2 = (w2 * iz2) * z;

                        Vec3 wp = v0.pos * c0 + v1.pos * c1 + v2.pos * c2;
                        Vec3 n = normalize(v0.normal * c0 + v1.normal * c1 + v2.normal * c2);
                        pix.z = z;
                        pix.wx = static_cast<float>(wp.x);
                        pix.wy = static_cast<float>(wp.y);
                        pix.wz = static_cast<float>(wp.z);
                        pix.nx = static_cast<float>(n.x);
                        pix.ny = static_cast<float>(n.y);
                        pix.nz = static_cast<float>(n.z);
                        pix.u = static_cast<float>(v0.u * c0 + v1.u * c1 + v2.u * c2);
                        pix.v = static_cast<float>(v0.v * c0 + v1.v * c1 + v2.v * c2);
                        pix.extra = static_cast<float>(v0.extra * c0 + v1.extra * c1 + v2.extra * c2);
                        pix.partId = tri.partId;
                        pix.materialId = tri.materialId;
                    }
                }
            }
        }

        // 3. Multi-scale OpenMP Screen-Space Ambient Occlusion (SSAO)
        std::vector<float> ao(static_cast<size_t>(W) * static_cast<size_t>(H), 1.0f);
        const double pxScale = std::min(W, H) / 2400.0;
        const int aoSamples = std::max(4, eng.aoSamples);

        std::vector<Vec2> aoOffsets(static_cast<size_t>(aoSamples));
        for (int i = 0; i < aoSamples; ++i) {
            double frac = (static_cast<double>(i) + 0.5) / aoSamples;
            double rad = (eng.aoRadiusMin + (eng.aoRadiusMax - eng.aoRadiusMin) * std::pow(frac, 1.35)) * pxScale;
            double ang = i * GOLDEN_ANGLE;
            aoOffsets[static_cast<size_t>(i)] = {std::cos(ang) * rad, std::sin(ang) * rad};
        }

        #pragma omp parallel for schedule(dynamic, 16)
        for (int y = innerY0; y < innerY1; ++y) {
            size_t rowOff = static_cast<size_t>(y) * static_cast<size_t>(W);
            for (int x = innerX0; x < innerX1; ++x) {
                const auto& p = gbuf[rowOff + static_cast<size_t>(x)];
                if (p.partId == 0) continue;

                double rot = hash2D(x, y, 4219) * TWO_PI;
                double cr = std::cos(rot), sr = std::sin(rot);
                double occ = 0.0;

                double minDz = eng.aoScaleWithDepth ? 0.025 : 0.006;
                double rampDz = eng.aoScaleWithDepth
                                    ? (0.027 * std::max(4.0, static_cast<double>(p.z)))
                                    : 0.09;
                double maxDz = eng.aoScaleWithDepth
                                   ? (0.15 * std::max(4.0, static_cast<double>(p.z)))
                                   : 0.72;

                for (int s = 0; s < aoSamples; ++s) {
                    const auto& o = aoOffsets[static_cast<size_t>(s)];
                    int sx = x + static_cast<int>(std::round(o.x * cr - o.y * sr));
                    int sy = y + static_cast<int>(std::round(o.x * sr + o.y * cr));
                    if (sx < innerX0 || sx >= innerX1 || sy < innerY0 || sy >= innerY1) continue;
                    const auto& q = gbuf[static_cast<size_t>(sy) * static_cast<size_t>(W) + static_cast<size_t>(sx)];
                    if (q.partId == 0) continue;

                    double dz = static_cast<double>(p.z) - static_cast<double>(q.z);
                    if (dz > minDz && dz < maxDz) {
                        double strength = smoothstep(minDz, rampDz, dz);
                        double fade = smoothstep(maxDz, rampDz * 1.4, dz);
                        occ += strength * fade;
                    }
                }
                double aoVal = 1.0 - eng.aoStrength * std::clamp(occ / (aoSamples * 0.60), 0.0, 1.0);
                ao[rowOff + static_cast<size_t>(x)] = static_cast<float>(aoVal);
            }
        }

        // 4. Unified Lighting, Engraving Contours, Sky, Atmosphere & Archival Border Pass
        RenderImage out(W, H);
        const int edgeRad = std::max(1, static_cast<int>(std::round(1.5 * pxScale)));
        const int outerRule = std::max(2, static_cast<int>(std::round(3.0 * pxScale)));
        const int innerRuleGap = std::max(4, static_cast<int>(std::round(8.0 * pxScale)));
        const int innerRule = std::max(1, static_cast<int>(std::round(1.5 * pxScale)));

        const Material fallbackMat;

        #pragma omp parallel for schedule(dynamic, 16)
        for (int y = 0; y < H; ++y) {
            size_t rowOff = static_cast<size_t>(y) * static_cast<size_t>(W);
            for (int x = 0; x < W; ++x) {
                size_t idx = rowOff + static_cast<size_t>(x);

                // Archival double-ruled engraving border & spotless outer margin
                if (eng.drawBorder && (x < innerX0 || x >= innerX1 || y < innerY0 || y >= innerY1)) {
                    out.mask[idx] = 0;
                    float bg = opt.darkBackground ? 0.0f : 1.0f;

                    int distOut = std::max({innerX0 - x, x - (innerX1 - 1), innerY0 - y, y - (innerY1 - 1)});
                    bool onInnerRule = (distOut >= 1 && distOut <= innerRule);
                    bool onOuterRule = (distOut >= innerRule + innerRuleGap &&
                                        distOut <= innerRule + innerRuleGap + outerRule);

                    if (onInnerRule || onOuterRule) {
                        float lineTone = opt.darkBackground ? 0.92f : 0.0f;
                        out.rgb[idx * 3 + 0] = lineTone;
                        out.rgb[idx * 3 + 1] = lineTone;
                        out.rgb[idx * 3 + 2] = lineTone;
                        out.mask[idx] = 1;
                    } else {
                        out.rgb[idx * 3 + 0] = bg;
                        out.rgb[idx * 3 + 1] = bg;
                        out.rgb[idx * 3 + 2] = bg;
                    }
                    continue;
                }

                double nx = (static_cast<double>(x - innerX0) / innerW) * 2.0 - 1.0;
                double ny = 1.0 - (static_cast<double>(y - innerY0) / innerH) * 2.0;

                const auto& p = gbuf[idx];

                // Background pixel
                if (p.partId == 0) {
                    if (!scene.skyShader) {
                        float bg = opt.darkBackground ? 0.0f : 1.0f;
                        out.rgb[idx * 3 + 0] = bg;
                        out.rgb[idx * 3 + 1] = bg;
                        out.rgb[idx * 3 + 2] = bg;
                        out.mask[idx] = 0;
                        continue;
                    }
                    out.mask[idx] = 1;
                    auto [skyTone, skyColor] = scene.skyShader(nx, ny, opt.colorMode, opt.darkBackground);
                    if (scene.overlayShader) {
                        std::tie(skyTone, skyColor) = scene.overlayShader(
                            nx, ny, true, 1e6, skyTone, skyColor, opt.colorMode);
                    }
                    emitFinalPixel(out, idx, skyTone, skyColor, eng, opt.colorMode);
                    continue;
                }

                out.mask[idx] = 1;

                Vec3 wp(p.wx, p.wy, p.wz);
                Vec3 viewDir = (scene.camera.mode == CameraMode::AutoFrameSpecimen)
                                   ? Vec3(0.0, 0.0, 1.0)
                                   : normalize(camPos - wp);

                Vec3 N(p.nx, p.ny, p.nz);
                bool backFace = false;
                if (dot(N, viewDir) < 0.0) {
                    N = -N;
                    backFace = true;
                }
                N = normalize(N);

                // Detect silhouette & part-overlap edges for crisp copperplate contour hairlines
                bool hitBoundary = false;
                double maxOverlapDz = 0.0;
                if (eng.contourBoundary > 0.0 || eng.contourOverlap > 0.0) {
                    const int dx[8] = {-1, 1, 0, 0, -1, 1, -1, 1};
                    const int dy[8] = {0, 0, -1, 1, -1, -1, 1, 1};
                    for (int k = 0; k < 8; ++k) {
                        int sx = x + dx[k] * edgeRad;
                        int sy = y + dy[k] * edgeRad;
                        if (sx < innerX0 || sx >= innerX1 || sy < innerY0 || sy >= innerY1) {
                            hitBoundary = true;
                            continue;
                        }
                        const auto& q = gbuf[static_cast<size_t>(sy) * static_cast<size_t>(W) + static_cast<size_t>(sx)];
                        if (q.partId == 0) {
                            hitBoundary = true;
                        } else if (q.partId != p.partId && q.z > p.z + static_cast<float>(eng.contourDepthBias)) {
                            maxOverlapDz = std::max(maxOverlapDz, static_cast<double>(q.z - p.z));
                        } else if (eng.contourSelfOverlapDz > 0.0 &&
                                   q.z > p.z + static_cast<float>(eng.contourSelfOverlapDz)) {
                            maxOverlapDz = std::max(maxOverlapDz, static_cast<double>(q.z - p.z));
                        }
                    }
                }

                const Material& mat = (p.materialId < scene.materials.size())
                                          ? scene.materials[p.materialId]
                                          : fallbackMat;

                SurfaceEvalInput in;
                in.worldPos = wp;
                in.normal = N;
                in.viewDir = viewDir;
                in.depth = static_cast<double>(p.z);
                in.u = static_cast<double>(p.u);
                in.v = static_cast<double>(p.v);
                in.extra = static_cast<double>(p.extra);
                in.ao = static_cast<double>(ao[idx]);
                in.backFace = backFace;
                in.hitBoundary = hitBoundary;
                in.overlapDz = maxOverlapDz;

                SurfaceEvalOutput res = mat.customShader
                                            ? mat.customShader(in, scene.lights)
                                            : evaluateDefaultMaterial(mat, in, scene.lights);

                // Apply engraving silhouette & overlap contours when configured
                if (eng.contourBoundary > 0.0 || eng.contourOverlap > 0.0) {
                    double keyDiff = 0.5;
                    if (!scene.lights.empty() && scene.lights[0].type == LightType::Directional) {
                        keyDiff = clamp01((dot(N, scene.lights[0].dirOrPos) + 0.3) / 1.3);
                    }
                    double contour = 0.0;
                    if (hitBoundary && eng.contourBoundary > 0.0) {
                        contour = eng.contourBoundary * lerp(1.0, 0.72, keyDiff);
                    } else if (maxOverlapDz > eng.contourDepthBias && eng.contourOverlap > 0.0) {
                        contour = eng.contourOverlap *
                                  smoothstep(eng.contourDepthBias, eng.contourDepthBias * 7.5, maxOverlapDz) *
                                  lerp(1.0, 0.58, keyDiff);
                    }
                    if (!opt.darkBackground) {
                        res.tone = clamp01(res.tone * (1.0 - contour));
                        res.color = res.color * (1.0 - contour * 0.72);
                    } else {
                        res.tone = clamp01(res.tone + contour * 0.22 * (0.4 + 0.6 * keyDiff));
                        res.color = lerp(res.color, Vec3(1.0, 0.98, 0.94), contour * 0.20);
                    }
                }

                // Optional atmospheric depth mist / perspective fog
                if (scene.atmosphereShader) {
                    std::tie(res.tone, res.color) = scene.atmosphereShader(
                        nx, ny, in.depth, wp, res.exemptFromFog, res.tone, res.color, res.heat, opt.colorMode);
                }

                // Optional foreground atmospheric overlays (embers, motes)
                if (scene.overlayShader) {
                    std::tie(res.tone, res.color) = scene.overlayShader(
                        nx, ny, false, in.depth, res.tone, res.color, opt.colorMode);
                }

                emitFinalPixel(out, idx, res.tone, res.color, eng, opt.colorMode);
            }
        }

        return out;
    }

private:
    static SurfaceEvalOutput evaluateDefaultMaterial(const Material& mat,
                                                     const SurfaceEvalInput& in,
                                                     const std::vector<Light>& lights) {
        double diffSum = 0.0;
        double specSum = 0.0;
        double heatSum = 0.0;

        for (const auto& light : lights) {
            Vec3 L;
            double atten = 1.0;
            if (light.type == LightType::Directional) {
                L = normalize(light.dirOrPos);
            } else {
                Vec3 toL = light.dirOrPos - in.worldPos;
                double d = toL.length();
                L = toL / std::max(0.15, d);
                atten = 1.0 / (1.0 + light.attenQuad * d * d);
            }

            double ndl = dot(in.normal, L);
            double diff = clamp01((ndl + light.wrap) / (1.0 + light.wrap)) * light.intensity * atten;
            diffSum += diff;
            heatSum += diff * light.heatWeight;

            if (light.specularWeight > 0.0) {
                Vec3 H = normalize(L + in.viewDir);
                double sp = std::pow(clamp01(dot(in.normal, H)), mat.specPower);
                specSum += sp * light.specularWeight * atten;
            }
        }

        double ndv = clamp01(dot(in.normal, in.viewDir));
        double fresnel = std::pow(1.0 - ndv, 2.5);
        double rim = fresnel * mat.rimStrength;

        double lit = mat.ambient + diffSum * mat.diffuseScale + specSum * mat.specStrength + rim;
        double tone = clamp01(lit * mat.baseTone * lerp(mat.aoMin, 1.0, in.ao) + mat.emissive);

        Vec3 col = (tone < 0.5)
                       ? lerp(mat.colorDark, mat.colorMid, tone * 2.0)
                       : lerp(mat.colorMid, mat.colorLight, (tone - 0.5) * 2.0);

        SurfaceEvalOutput out;
        out.tone = tone;
        out.color = col;
        out.heat = clamp01(heatSum);
        out.exemptFromFog = (mat.emissive > 0.8);
        return out;
    }

    static void emitFinalPixel(RenderImage& out,
                               size_t idx,
                               double tone,
                               const Vec3& color,
                               const EngravingConfig& eng,
                               bool colorMode) {
        double x = clamp01(tone);
        if (eng.toneGamma != 1.0) {
            x = std::pow(x, eng.toneGamma);
        }
        double s = x * x * (3.0 - 2.0 * x);
        double curved = clamp01(lerp(x, s, eng.sCurveStrength));

        if (colorMode) {
            out.rgb[idx * 3 + 0] = static_cast<float>(clamp01(color.x));
            out.rgb[idx * 3 + 1] = static_cast<float>(clamp01(color.y));
            out.rgb[idx * 3 + 2] = static_cast<float>(clamp01(color.z));
        } else {
            float v = static_cast<float>(curved);
            out.rgb[idx * 3 + 0] = v;
            out.rgb[idx * 3 + 1] = v;
            out.rgb[idx * 3 + 2] = v;
        }
    }
};

} // namespace super_dither
