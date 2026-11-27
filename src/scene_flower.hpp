#pragma once

#include "dither.hpp"
#include "math3d.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace super_dither::flower {




enum class MaterialId : uint8_t {
    Petal = 0,
    Pistil = 1,
    StamenFilament = 2,
    StamenAnther = 3,
    Sepal = 4,
    Stem = 5,
    Leaf = 6
};

struct Vertex {
    Vec3 pos;
    Vec3 normal;
    double u = 0.0;      // longitudinal param [0, 1]
    double v = 0.0;      // transverse param [-1, 1]
    double extra = 0.0;  // whorl fraction or secondary tone hint
};

struct Triangle {
    uint32_t i0, i1, i2;
    MaterialId material;
    uint16_t partId;     // unique per petal/leaf/stamen for sharp edge separation
};

struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<Triangle> triangles;

    void clear() {
        vertices.clear();
        triangles.clear();
    }
};

struct FlowerConfig {
    uint64_t seed = 202607;
    double bloomOpenness = 1.0; // 0.8 = tighter bud, 1.0 = lush full bloom
};

class BotanicalFlowerBuilder {
public:
    explicit BotanicalFlowerBuilder(const FlowerConfig& cfg = {})
        : cfg_(cfg), rng_(cfg.seed) {}

    Mesh build() {
        Mesh mesh;
        nextPartId_ = 1;

        // Bloom orientation: centered near upper-middle, tilted gracefully toward camera (+Z)
        const Vec3 bloomCenter(0.0, 0.45, 0.0);
        const double tiltX = 0.68;   // ~39 deg tilt toward viewer
        const double yawY = -0.12;   // subtle graceful turn
        const double rollZ = -0.09;  // natural botanical lean

        auto toBloomWorld = [&](const Vec3& local) -> Vec3 {
            Vec3 p = rotateX(local, tiltX);
            p = rotateY(p, yawY);
            p = rotateZ(p, rollZ);
            return p + bloomCenter;
        };

        auto toBloomNormal = [&](const Vec3& localN) -> Vec3 {
            Vec3 n = rotateX(localN, tiltX);
            n = rotateY(n, yawY);
            n = rotateZ(n, rollZ);
            return normalize(n);
        };

        // 1. Central domed receptacle / pistil cluster
        buildPistilDome(mesh, toBloomWorld, toBloomNormal);

        // 2. Lush phyllotaxis stamen crown (filaments + bilobed anthers)
        buildStamenCrown(mesh, toBloomWorld, toBloomNormal);

        // 3. Layered whorls of sculpted, veined, organically ruffled petals
        buildPetalWhorls(mesh, toBloomWorld, toBloomNormal);

        // 4. Calyx receptacle cup & 5 graceful tapered sepals beneath the bloom
        buildCalyxAndSepals(mesh, toBloomWorld, toBloomNormal);

        // 5. S-curved organic stem & compound serrated botanical leaves
        buildStemAndLeaves(mesh, bloomCenter, toBloomWorld);

        return mesh;
    }

private:
    FlowerConfig cfg_;
    Rng rng_;
    uint16_t nextPartId_ = 1;

    // Helper: add a parametric grid patch (nu x nv) with smooth vertex normals
    template <typename EvalFn>
    void addParametricPatch(Mesh& mesh,
                            int nu,
                            int nv,
                            MaterialId mat,
                            uint16_t partId,
                            double extraVal,
                            EvalFn evalPos,
                            bool doubleSidedFix = false) {
        const uint32_t baseIdx = static_cast<uint32_t>(mesh.vertices.size());
        const int cols = nv + 1;
        const int rows = nu + 1;

        std::vector<Vec3> pts(static_cast<size_t>(rows * cols));
        std::vector<Vec2> uvs(static_cast<size_t>(rows * cols));

        for (int iu = 0; iu <= nu; ++iu) {
            double u = static_cast<double>(iu) / nu;
            for (int iv = 0; iv <= nv; ++iv) {
                double v = -1.0 + 2.0 * static_cast<double>(iv) / nv;
                size_t idx = static_cast<size_t>(iu * cols + iv);
                pts[idx] = evalPos(u, v);
                uvs[idx] = {u, v};
            }
        }

        std::vector<Vec3> normals(static_cast<size_t>(rows * cols), Vec3(0, 0, 0));
        for (int iu = 0; iu < nu; ++iu) {
            for (int iv = 0; iv < nv; ++iv) {
                size_t a = static_cast<size_t>(iu * cols + iv);
                size_t b = static_cast<size_t>((iu + 1) * cols + iv);
                size_t c = static_cast<size_t>((iu + 1) * cols + (iv + 1));
                size_t d = static_cast<size_t>(iu * cols + (iv + 1));

                Vec3 n1 = cross(pts[b] - pts[a], pts[c] - pts[a]);
                Vec3 n2 = cross(pts[c] - pts[a], pts[d] - pts[a]);
                if (doubleSidedFix) {
                    n1 = -n1;
                    n2 = -n2;
                }
                normals[a] += n1 + n2;
                normals[b] += n1;
                normals[c] += n1 + n2;
                normals[d] += n2;
            }
        }

        for (size_t i = 0; i < pts.size(); ++i) {
            Vertex vert;
            vert.pos = pts[i];
            vert.normal = normalize(normals[i]);
            vert.u = uvs[i].x;
            vert.v = uvs[i].y;
            vert.extra = extraVal;
            mesh.vertices.push_back(vert);
        }

        for (int iu = 0; iu < nu; ++iu) {
            for (int iv = 0; iv < nv; ++iv) {
                uint32_t a = baseIdx + static_cast<uint32_t>(iu * cols + iv);
                uint32_t b = baseIdx + static_cast<uint32_t>((iu + 1) * cols + iv);
                uint32_t c = baseIdx + static_cast<uint32_t>((iu + 1) * cols + (iv + 1));
                uint32_t d = baseIdx + static_cast<uint32_t>(iu * cols + (iv + 1));
                mesh.triangles.push_back({a, b, c, mat, partId});
                mesh.triangles.push_back({a, c, d, mat, partId});
            }
        }
    }

    // Helper: add a smooth 3D tube along a centerline curve
    template <typename CurveFn, typename RadiusFn>
    void addTube(Mesh& mesh,
                 int segsAlong,
                 int segsAround,
                 MaterialId mat,
                 uint16_t partId,
                 double extraVal,
                 CurveFn evalCenter,
                 RadiusFn evalRadius,
                 double ridgeAmp = 0.0,
                 int ridgeCount = 0) {
        const uint32_t baseIdx = static_cast<uint32_t>(mesh.vertices.size());
        const int ringStride = segsAround + 1;

        std::vector<Vec3> centers(static_cast<size_t>(segsAlong + 1));
        for (int i = 0; i <= segsAlong; ++i) {
            centers[static_cast<size_t>(i)] = evalCenter(static_cast<double>(i) / segsAlong);
        }

        // Parallel transport frame to prevent twisting artifacts
        Vec3 prevTangent = normalize(centers[1] - centers[0]);
        Vec3 upRef = (std::abs(prevTangent.y) < 0.92) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
        Vec3 frameN = normalize(cross(prevTangent, upRef));
        Vec3 frameB = cross(prevTangent, frameN);

        for (int i = 0; i <= segsAlong; ++i) {
            double t = static_cast<double>(i) / segsAlong;
            Vec3 tangent;
            if (i == 0) tangent = normalize(centers[1] - centers[0]);
            else if (i == segsAlong) tangent = normalize(centers[i] - centers[i - 1]);
            else tangent = normalize(centers[i + 1] - centers[i - 1]);

            if (i > 0) {
                Vec3 rotAxis = cross(prevTangent, tangent);
                double sinA = rotAxis.length();
                double cosA = std::clamp(dot(prevTangent, tangent), -1.0, 1.0);
                if (sinA > 1e-7) {
                    double angle = std::atan2(sinA, cosA);
                    frameN = normalize(rotateAroundAxis(frameN, rotAxis / sinA, angle));
                    frameB = normalize(cross(tangent, frameN));
                }
                prevTangent = tangent;
            }

            double baseR = evalRadius(t);
            for (int j = 0; j <= segsAround; ++j) {
                double phi = TWO_PI * static_cast<double>(j) / segsAround;
                double r = baseR;
                if (ridgeAmp > 0.0 && ridgeCount > 0) {
                    r *= 1.0 + ridgeAmp * std::cos(phi * ridgeCount + t * 2.5);
                }
                Vec3 radial = frameN * std::cos(phi) + frameB * std::sin(phi);
                Vertex v;
                v.pos = centers[static_cast<size_t>(i)] + radial * r;
                v.normal = normalize(radial);
                v.u = t;
                v.v = std::sin(phi);
                v.extra = extraVal;
                mesh.vertices.push_back(v);
            }
        }

        for (int i = 0; i < segsAlong; ++i) {
            for (int j = 0; j < segsAround; ++j) {
                uint32_t a = baseIdx + static_cast<uint32_t>(i * ringStride + j);
                uint32_t b = baseIdx + static_cast<uint32_t>((i + 1) * ringStride + j);
                uint32_t c = baseIdx + static_cast<uint32_t>((i + 1) * ringStride + (j + 1));
                uint32_t d = baseIdx + static_cast<uint32_t>(i * ringStride + (j + 1));
                mesh.triangles.push_back({a, b, c, mat, partId});
                mesh.triangles.push_back({a, c, d, mat, partId});
            }
        }
    }

    // Helper: add a small sculpted ellipsoid (for anthers and pistil carpels)
    void addEllipsoid(Mesh& mesh,
                      const Vec3& center,
                      const Vec3& axisU,
                      const Vec3& axisV,
                      const Vec3& axisW,
                      int latSegs,
                      int lonSegs,
                      MaterialId mat,
                      uint16_t partId,
                      double extraVal) {
        const uint32_t baseIdx = static_cast<uint32_t>(mesh.vertices.size());
        const int stride = lonSegs + 1;

        for (int i = 0; i <= latSegs; ++i) {
            double u = static_cast<double>(i) / latSegs;
            double theta = u * PI;
            double st = std::sin(theta);
            double ct = std::cos(theta);
            for (int j = 0; j <= lonSegs; ++j) {
                double phi = TWO_PI * static_cast<double>(j) / lonSegs;
                double sp = std::sin(phi);
                double cp = std::cos(phi);
                Vec3 dir = axisU * (st * cp) + axisV * ct + axisW * (st * sp);
                Vertex v;
                v.pos = center + dir;
                v.normal = normalize(dir);
                v.u = u;
                v.v = sp;
                v.extra = extraVal;
                mesh.vertices.push_back(v);
            }
        }

        for (int i = 0; i < latSegs; ++i) {
            for (int j = 0; j < lonSegs; ++j) {
                uint32_t a = baseIdx + static_cast<uint32_t>(i * stride + j);
                uint32_t b = baseIdx + static_cast<uint32_t>((i + 1) * stride + j);
                uint32_t c = baseIdx + static_cast<uint32_t>((i + 1) * stride + (j + 1));
                uint32_t d = baseIdx + static_cast<uint32_t>(i * stride + (j + 1));
                mesh.triangles.push_back({a, b, c, mat, partId});
                mesh.triangles.push_back({a, c, d, mat, partId});
            }
        }
    }

    template <typename WorldFn, typename NormFn>
    void buildPistilDome(Mesh& mesh, WorldFn toWorld, NormFn /*toNormal*/) {
        const uint16_t domeId = nextPartId_++;

        // Sculpted domed center receptacle with fine spiral bumps
        addParametricPatch(
            mesh, 20, 28, MaterialId::Pistil, domeId, 0.0,
            [&](double u, double v) -> Vec3 {
                double theta = u * PI * 0.52;
                double phi = (v + 1.0) * PI;
                double spiralBump = 0.008 * std::sin(phi * 13.0 + u * 22.0) * std::sin(theta);
                double r = (0.145 + spiralBump) * std::sin(theta);
                double y = 0.14 * std::cos(theta) + 0.03 + spiralBump * 0.6;
                return toWorld({r * std::cos(phi), y, r * std::sin(phi)});
            });

        // Cluster of small glossy carpel stigmas in golden-angle phyllotaxis on top
        const int stigmaCount = 34;
        for (int k = 0; k < stigmaCount; ++k) {
            double frac = (static_cast<double>(k) + 0.5) / stigmaCount;
            double r = 0.125 * std::sqrt(frac);
            double phi = k * GOLDEN_ANGLE;
            double y = 0.165 - 0.055 * frac + rng_.uniform(-0.004, 0.004);
            Vec3 localPos(r * std::cos(phi), y, r * std::sin(phi));
            Vec3 worldPos = toWorld(localPos);
            double rad = lerp(0.017, 0.013, frac);
            uint16_t pid = nextPartId_++;
            addEllipsoid(mesh, worldPos,
                         Vec3(rad, 0, 0), Vec3(0, rad * 1.25, 0), Vec3(0, 0, rad),
                         6, 8, MaterialId::Pistil, pid, frac);
        }
    }

    template <typename WorldFn, typename NormFn>
    void buildStamenCrown(Mesh& mesh, WorldFn toWorld, NormFn /*toNormal*/) {
        const int stamenCount = 92;
        for (int k = 0; k < stamenCount; ++k) {
            double frac = static_cast<double>(k) / stamenCount;
            double ringR = lerp(0.145, 0.255, frac) + rng_.uniform(-0.008, 0.008);
            double phi = k * GOLDEN_ANGLE + rng_.uniform(-0.05, 0.05);
            double len = lerp(0.20, 0.30, frac) + rng_.uniform(-0.025, 0.025);
            double flare = lerp(0.28, 0.72, frac) + rng_.uniform(-0.08, 0.08);
            double curlBack = rng_.uniform(0.03, 0.08);
            double wobble = rng_.uniform(-0.02, 0.02);

            Vec3 radial(std::cos(phi), 0.0, std::sin(phi));
            Vec3 tangent(-std::sin(phi), 0.0, std::cos(phi));

            auto stamenPosLocal = [=](double t) -> Vec3 {
                double s = t * len;
                double outR = ringR + s * std::sin(flare) * (0.55 + 0.45 * t)
                              - curlBack * t * t * t;
                double upY = 0.055 + s * std::cos(flare * 0.78) + 0.06 * std::sin(t * PI);
                double side = wobble * std::sin(t * PI);
                return radial * outR + Vec3(0.0, upY, 0.0) + tangent * side;
            };

            uint16_t filId = nextPartId_++;
            addTube(
                mesh, 10, 6, MaterialId::StamenFilament, filId, frac,
                [&](double t) { return toWorld(stamenPosLocal(t)); },
                [](double t) { return lerp(0.0072, 0.0042, t); });

            // Bilobed pollen anther perched on top of filament
            Vec3 tipLocal = stamenPosLocal(1.0);
            Vec3 prevLocal = stamenPosLocal(0.85);
            Vec3 tipDir = normalize(toWorld(tipLocal) - toWorld(prevLocal));
            Vec3 sideDir = normalize(cross(tipDir, Vec3(0, 1, 0.2)));
            Vec3 upDir = normalize(cross(sideDir, tipDir));

            Vec3 tipWorld = toWorld(tipLocal);
            double aLen = rng_.uniform(0.024, 0.032);
            double aRad = rng_.uniform(0.011, 0.014);
            uint16_t antherId = nextPartId_++;

            // Two closely nestled pollen lobes
            addEllipsoid(mesh, tipWorld + sideDir * (aRad * 0.55),
                         sideDir * aRad, tipDir * (aLen * 0.65), upDir * aRad,
                         6, 8, MaterialId::StamenAnther, antherId, frac);
            addEllipsoid(mesh, tipWorld - sideDir * (aRad * 0.55),
                         sideDir * aRad, tipDir * (aLen * 0.65), upDir * aRad,
                         6, 8, MaterialId::StamenAnther, antherId, frac);
        }
    }

    struct WhorlSpec {
        int count;
        double baseRadius;
        double baseY;
        double length;
        double width;
        double openAngle;    // radians from vertical (+Y)
        double archCurve;    // longitudinal outward bend
        double tipCurl;      // outward lip curl near tip
        double cupDepth;     // transverse spoon cupping
        double ruffleAmp;    // edge wave amplitude
        double notchDepth;   // subtle heart-shaped petal tip cleft
        double phaseOffset;
    };

    template <typename WorldFn, typename NormFn>
    void buildPetalWhorls(Mesh& mesh, WorldFn toWorld, NormFn /*toNormal*/) {
        // 5 botanical whorls from tight inner velvet cup to broad outer petals (39 petals total)
        const std::vector<WhorlSpec> whorls = {
            // Whorl 0: intimate inner cupped petals framing the stamen crown
            {6,  0.22,  0.03, 0.44, 0.29, 0.42, 0.30, 0.05, 0.115, 0.018, 0.025, 0.15},
            // Whorl 1: rising cupped mid-inner petals
            {7,  0.24,  0.00, 0.57, 0.38, 0.66, 0.40, 0.08, 0.125, 0.024, 0.035, 0.62},
            // Whorl 2: lush mid-bloom broad petals
            {8,  0.25, -0.04, 0.72, 0.47, 0.90, 0.48, 0.11, 0.115, 0.030, 0.045, 0.28},
            // Whorl 3: sweeping wide outer petals
            {9,  0.25, -0.08, 0.85, 0.54, 1.12, 0.54, 0.13, 0.095, 0.035, 0.050, 0.85},
            // Whorl 4: broad reflexed guard petals giving dramatic silhouette
            {9,  0.24, -0.12, 0.94, 0.58, 1.32, 0.58, 0.15, 0.070, 0.038, 0.045, 0.48},
        };

        const int totalWhorls = static_cast<int>(whorls.size());
        for (int w = 0; w < totalWhorls; ++w) {
            const auto& spec = whorls[static_cast<size_t>(w)];
            double whorlFrac = static_cast<double>(w) / (totalWhorls - 1);

            for (int p = 0; p < spec.count; ++p) {
                // Even angular spacing + subtle organic jitter & imbrication stagger
                double basePhi = spec.phaseOffset + TWO_PI * (static_cast<double>(p) / spec.count);
                double phi = basePhi + rng_.uniform(-0.09, 0.09);

                // Subtle imbrication (alternating petals tuck slightly inside/outside neighbors)
                double imbricate = ((p % 2 == 0) ? 1.0 : -1.0) * 0.035;
                double openAngle = (spec.openAngle + imbricate + rng_.uniform(-0.045, 0.045)) * cfg_.bloomOpenness;
                double length = spec.length * rng_.uniform(0.93, 1.07);
                double width = spec.width * rng_.uniform(0.93, 1.07);
                double baseR = spec.baseRadius + ((p % 2 == 0) ? 0.008 : -0.004);
                double baseY = spec.baseY - static_cast<double>(p % 2) * 0.006;

                double arch = spec.archCurve * rng_.uniform(0.88, 1.14);
                double tipCurl = spec.tipCurl * rng_.uniform(0.80, 1.25);
                double cup = spec.cupDepth * rng_.uniform(0.85, 1.15);
                double ruffle = spec.ruffleAmp * rng_.uniform(0.75, 1.30);
                double ruffleFreq = rng_.uniform(2.3, 3.6);
                double rufflePhase = rng_.uniform(0.0, TWO_PI);
                double asymTilt = rng_.uniform(-0.08, 0.08);
                double twist = rng_.uniform(-0.09, 0.09);
                double notch = spec.notchDepth * rng_.uniform(0.6, 1.35);
                uint32_t noiseSeed = static_cast<uint32_t>(rng_.nextU64() & 0xFFFF);

                uint16_t petalId = nextPartId_++;

                // High-resolution grid per petal for silky silhouettes and fine veins
                const int nu = 44;
                const int nv = 34;

                addParametricPatch(
                    mesh, nu, nv, MaterialId::Petal, petalId, whorlFrac,
                    [=](double u, double v) -> Vec3 {
                        // Obovate botanical petal outline with rounded broad tip
                        double widthProfile = 0.0;
                        if (u <= 0.64) {
                            double t = u / 0.64;
                            widthProfile = 0.14 + 0.86 * std::pow(std::sin(t * PI * 0.5), 0.74);
                        } else {
                            double t = (u - 0.64) / 0.36;
                            widthProfile = std::sqrt(std::max(0.0, 1.0 - t * t));
                        }

                        // Gentle organic asymmetry along left/right halves
                        double vMod = v * (1.0 + asymTilt * (v > 0 ? 1.0 : -1.0) * smoothstep(0.2, 0.9, u));
                        double xLocal = vMod * (width * 0.5) * widthProfile;

                        // Subtle central heart cleft + wavy upper margin
                        double cleft = -notch * std::exp(-v * v * 12.0) * smoothstep(0.58, 1.0, u);
                        double marginEdge = 0.018 * std::sin(v * PI * 2.5 + rufflePhase) * smoothstep(0.45, 1.0, u);
                        double uEff = std::max(0.0, u + cleft + marginEdge);

                        // Spine curve in petal local frame:
                        // +Z = outward radial, +Y = upward, +X = tangent
                        double theta = openAngle + arch * std::pow(uEff, 1.55)
                                       + tipCurl * std::pow(std::max(0.0, uEff - 0.62) / 0.38, 2.2);
                        // Integrate approximate spine displacement cleanly
                        double spineDist = uEff * length;
                        double avgTheta = openAngle + arch * 0.48 * std::pow(uEff, 1.55)
                                          + tipCurl * 0.32 * std::pow(std::max(0.0, uEff - 0.62) / 0.38, 2.2);

                        double zSpine = baseR + spineDist * std::sin(avgTheta);
                        double ySpine = baseY + spineDist * std::cos(avgTheta);

                        // Transverse cupping (concave inward toward flower center)
                        double cupProfile = std::sin(u * PI * 0.92);
                        double cupOffset = cup * cupProfile * (1.0 - v * v);

                        // Organic wavy edge ruffles + delicate FBM silk crinkle
                        double edgeWeight = smoothstep(0.32, 1.0, u) * (0.35 + 0.65 * v * v);
                        double wave = ruffle * edgeWeight * std::sin(v * PI * ruffleFreq + rufflePhase);
                        double silkNoise = 0.012 * smoothstep(0.15, 0.95, u) *
                                           fbm2D(u * 3.8, v * 3.2, 3, noiseSeed);

                        // Fine radiating longitudinal petal veins sculpted into mesh
                        double veinAngle = v * (11.0 + 7.0 * u);
                        double veinRidge = 0.0042 * smoothstep(0.08, 0.35, u) *
                                           smoothstep(1.0, 0.85, u) *
                                           (0.65 * std::cos(veinAngle * PI) +
                                            0.35 * std::cos(veinAngle * PI * 2.0 + 0.6));

                        // Normal direction to petal spine (pointing inward toward bloom center)
                        Vec3 inNormal(0.0, std::sin(theta), -std::cos(theta));

                        // Twist along length
                        double twistAngle = twist * u * u;
                        double cT = std::cos(twistAngle), sT = std::sin(twistAngle);
                        double rx = xLocal * cT;
                        double rn = cupOffset + wave + silkNoise + veinRidge;

                        Vec3 pLocal(
                            rx,
                            ySpine + inNormal.y * rn + xLocal * sT * 0.45,
                            zSpine + inNormal.z * rn
                        );

                        // Rotate petal around flower vertical Y axis by phi
                        Vec3 rotated = rotateY(pLocal, phi);
                        return toWorld(rotated);
                    });
            }
        }
    }

    template <typename WorldFn, typename NormFn>
    void buildCalyxAndSepals(Mesh& mesh, WorldFn toWorld, NormFn /*toNormal*/) {
        // Swollen floral hypanthium / calyx cup beneath the bloom
        uint16_t cupId = nextPartId_++;
        addTube(
            mesh, 14, 20, MaterialId::Sepal, cupId, 0.0,
            [&](double t) -> Vec3 {
                double y = lerp(-0.10, -0.35, t);
                return toWorld({0.0, y, 0.0});
            },
            [](double t) -> double {
                return 0.050 + 0.175 * std::pow(1.0 - t, 1.12) * (0.75 + 0.25 * std::sin(t * PI));
            },
            0.03, 5);

        // 5 graceful tapered botanical sepals arching gently beneath the outer petals
        const int sepalCount = 5;
        for (int s = 0; s < sepalCount; ++s) {
            double phi = 0.55 + TWO_PI * static_cast<double>(s) / sepalCount + rng_.uniform(-0.07, 0.07);
            double len = rng_.uniform(0.54, 0.66);
            double width = rng_.uniform(0.16, 0.20);
            double droop = rng_.uniform(1.68, 1.94);
            double curl = rng_.uniform(0.25, 0.42);
            uint16_t sepId = nextPartId_++;

            addParametricPatch(
                mesh, 24, 14, MaterialId::Sepal, sepId, static_cast<double>(s) / sepalCount,
                [=](double u, double v) -> Vec3 {
                    double wProf = std::sin(u * PI * 0.85 + 0.15) * std::pow(1.0 - u, 0.58);
                    double xLocal = v * (width * 0.5) * wProf;
                    double theta = droop + curl * u * u;
                    double r = 0.15 + u * len * std::sin(theta);
                    double y = -0.15 + u * len * std::cos(theta);
                    double keel = -0.015 * (1.0 - std::abs(v)) * (1.0 - u);
                    Vec3 pLocal(xLocal, y + keel, r);
                    return toWorld(rotateY(pLocal, phi));
                });
        }
    }

    template <typename WorldFn>
    void buildStemAndLeaves(Mesh& mesh, const Vec3& /*bloomCenter*/, WorldFn toWorld) {
        // Compute stem attachment seamlessly below the calyx base in world space
        Vec3 stemTop = toWorld({0.0, -0.33, 0.0});
        Vec3 stemTopTangent = normalize(toWorld({0.0, -0.46, 0.0}) - stemTop);

        // Graceful S-curved botanical stem descending toward lower center
        auto stemCurve = [=](double t) -> Vec3 {
            double y = lerp(stemTop.y, -1.78, t);
            double x = stemTop.x
                       + stemTopTangent.x * 0.30 * t * (1.0 - t)
                       - 0.17 * std::sin(t * PI * 1.15)
                       - 0.08 * t * t;
            double z = stemTop.z
                       + stemTopTangent.z * 0.24 * t * (1.0 - t)
                       - 0.16 * t;
            return {x, y, z};
        };

        uint16_t stemId = nextPartId_++;
        addTube(
            mesh, 52, 18, MaterialId::Stem, stemId, 0.0,
            stemCurve,
            [](double t) -> double {
                return lerp(0.050, 0.056, t) * (1.0 + 0.035 * std::sin(t * 14.0));
            },
            0.032, 6);

        // Clean botanical diagonal stem cut cap at bottom
        {
            Vec3 bottomPos = stemCurve(1.0);
            Vec3 bottomTan = normalize(stemCurve(1.0) - stemCurve(0.97));
            Vec3 sideA = normalize(cross(bottomTan, Vec3(0, 0, 1)));
            Vec3 sideB = normalize(cross(bottomTan, sideA));
            uint16_t capId = nextPartId_++;
            addEllipsoid(mesh, bottomPos,
                         sideA * 0.054, bottomTan * 0.014, sideB * 0.054,
                         5, 14, MaterialId::Stem, capId, 0.8);
        }

        // Helper: add a single detailed serrated botanical leaf blade starting cleanly at `bladeStart`
        auto addLeafBlade = [&](const Vec3& bladeStart,
                                const Vec3& dirWorld,
                                const Vec3& upWorld,
                                double leafLen,
                                double leafWidth,
                                double archDown,
                                double twistAngle,
                                double rollAngle) {
            Vec3 fwd = normalize(dirWorld);
            Vec3 right = normalize(cross(fwd, upWorld));
            Vec3 up = normalize(cross(right, fwd));

            Vec3 rRolled = right * std::cos(rollAngle) + up * std::sin(rollAngle);
            Vec3 uRolled = -right * std::sin(rollAngle) + up * std::cos(rollAngle);

            uint16_t leafId = nextPartId_++;
            uint32_t leafSeed = static_cast<uint32_t>(rng_.nextU64() & 0xFFFF);
            const int nu = 46;
            const int nv = 26;

            addParametricPatch(
                mesh, nu, nv, MaterialId::Leaf, leafId, 0.0,
                [=](double u, double v) -> Vec3 {
                    // Base ovate-lanceolate leaf width profile
                    double baseW = std::pow(std::sin(u * PI * 0.94 + 0.04), 0.78) *
                                   std::pow(1.0 - u, 0.30) * 1.24;

                    // Crisp botanical serration teeth along leaf margins
                    double toothZone = smoothstep(0.10, 0.22, u) * smoothstep(0.95, 0.80, u);
                    double toothCycle = u * 11.5;
                    double toothFrac = toothCycle - std::floor(toothCycle);
                    double tooth = (toothFrac < 0.72) ? (toothFrac / 0.72) : ((1.0 - toothFrac) / 0.28);
                    double serration = 1.0 + 0.12 * tooth * toothZone * smoothstep(0.62, 1.0, std::abs(v));

                    double halfW = (leafWidth * 0.5) * baseW * serration;
                    double xLocal = v * halfW;

                    double s = u * leafLen;
                    double yArch = -archDown * u * u * leafLen + 0.065 * std::sin(u * PI) * leafLen;
                    double vFold = 0.036 * std::abs(v) * std::sin(u * PI * 0.92);
                    double veinCoord = (u * 9.5 - std::abs(v) * 2.6);
                    double pinnateVein = 0.0055 * smoothstep(0.06, 0.20, u) *
                                         smoothstep(0.98, 0.82, u) *
                                         smoothstep(0.03, 0.14, std::abs(v)) *
                                         std::cos(veinCoord * TWO_PI);
                    double midrib = -0.0085 * std::exp(-v * v * 48.0) * (1.0 - 0.55 * u);
                    double organic = 0.009 * fbm2D(u * 3.0, v * 3.0, 2, leafSeed) * smoothstep(0.1, 0.9, u);

                    double tw = twistAngle * u;
                    double cT = std::cos(tw), sT = std::sin(tw);
                    Vec3 rAxis = rRolled * cT + uRolled * sT;
                    Vec3 uAxis = -rRolled * sT + uRolled * cT;

                    double upOff = yArch + vFold + pinnateVein + midrib + organic;
                    return bladeStart + fwd * s + rAxis * xLocal + uAxis * upOff;
                });
        };

        // Helper: add a true botanical compound trifoliate leaf branch with seamless rachis & petiolules
        auto addCompoundLeafTriad = [&](double stemT,
                                        double sideSign, // +1 = right, -1 = left
                                        double scaleFactor) {
            Vec3 anchor = stemCurve(stemT);
            Vec3 mainDir = normalize(Vec3(sideSign * 0.92, -0.08, 0.28));
            Vec3 upRef(0.0, 1.0, 0.18);
            double rachisLen = 0.26 * scaleFactor;

            auto rachisCurve = [=](double t) -> Vec3 {
                return anchor + mainDir * (t * rachisLen) + upRef * (0.035 * std::sin(t * PI) * scaleFactor);
            };

            // Continuous central rachis emerging straight out of stem
            uint16_t rachisId = nextPartId_++;
            addTube(
                mesh, 12, 8, MaterialId::Stem, rachisId, 0.4,
                rachisCurve,
                [=](double t) { return lerp(0.023, 0.013, t) * scaleFactor; });

            // Terminal leaflet attached smoothly to tip of rachis
            Vec3 tipNode = rachisCurve(0.96);
            addLeafBlade(tipNode, mainDir, upRef,
                         0.78 * scaleFactor, 0.39 * scaleFactor,
                         0.27, sideSign * 0.20, -sideSign * 0.30);

            // Lateral leaflet pair attached directly at exact rachis midpoint (zero gap!)
            Vec3 midNode = rachisCurve(0.50);

            // Upper lateral leaflet + short petiolule
            Vec3 upLatDir = normalize(Vec3(sideSign * 0.62, 0.44, 0.25));
            Vec3 upLatStart = midNode + upLatDir * (0.055 * scaleFactor);
            uint16_t petU = nextPartId_++;
            addTube(mesh, 6, 7, MaterialId::Stem, petU, 0.4,
                    [=](double t) { return lerp(midNode, upLatStart, t); },
                    [=](double t) { return lerp(0.015, 0.010, t) * scaleFactor; });
            addLeafBlade(upLatStart - upLatDir * 0.01, upLatDir, upRef,
                         0.52 * scaleFactor, 0.28 * scaleFactor,
                         0.22, -sideSign * 0.14, -sideSign * 0.16);

            // Lower lateral leaflet + short petiolule
            Vec3 lowLatDir = normalize(Vec3(sideSign * 0.56, -0.58, 0.30));
            Vec3 lowLatStart = midNode + lowLatDir * (0.055 * scaleFactor);
            uint16_t petL = nextPartId_++;
            addTube(mesh, 6, 7, MaterialId::Stem, petL, 0.4,
                    [=](double t) { return lerp(midNode, lowLatStart, t); },
                    [=](double t) { return lerp(0.015, 0.010, t) * scaleFactor; });
            addLeafBlade(lowLatStart - lowLatDir * 0.01, lowLatDir, upRef,
                         0.54 * scaleFactor, 0.28 * scaleFactor,
                         0.24, sideSign * 0.22, -sideSign * 0.38);
        };

        // Right-mid and Left-lower compound leaf triads for balanced museum-plate silhouette
        addCompoundLeafTriad(0.45, +1.0, 1.00);
        addCompoundLeafTriad(0.62, -1.0, 0.94);
    }
};







struct RenderOptions {
    int width = 2400;
    int height = 3000;
    bool darkBackground = false;  // true for noir palette (adjusts contour/rim cues)
    bool colorMode = false;       // true for botanical risograph multi-color tones
    double marginFraction = 0.085;
};

struct GBufferPixel {
    float z = std::numeric_limits<float>::infinity();
    float nx = 0.0f, ny = 0.0f, nz = 1.0f;
    float u = 0.0f, v = 0.0f, extra = 0.0f;
    uint16_t partId = 0;
    uint8_t material = 0;
};

class BotanicalRenderer {
public:
    RenderImage render(const Mesh& mesh, const RenderOptions& opt) {
        const int W = opt.width;
        const int H = opt.height;

        // 1. Compute mesh bounding box to frame the botanical specimen perfectly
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
        // Gentle telephoto perspective camera for authentic botanical plate proportions
        const double camDist = 6.4;
        const Vec3 camPos(center.x, center.y + 0.05, bMax.z + camDist);

        // Project all vertices to find tight screen-space bounds before final viewport scaling
        struct ProjVert {
            double sx, sy;
            double z; // camera-space distance (positive forward)
        };
        std::vector<ProjVert> proj(mesh.vertices.size());

        double minPx = 1e9, maxPx = -1e9;
        double minPy = 1e9, maxPy = -1e9;
        for (size_t i = 0; i < mesh.vertices.size(); ++i) {
            Vec3 rel = mesh.vertices[i].pos - camPos;
            double depth = -rel.z; // camera looks along -Z
            double invZ = 1.0 / std::max(0.2, depth);
            double px = rel.x * invZ;
            double py = rel.y * invZ;
            proj[i] = {px, py, depth};
            minPx = std::min(minPx, px);
            maxPx = std::max(maxPx, px);
            minPy = std::min(minPy, py);
            maxPy = std::max(maxPy, py);
        }

        double spanX = std::max(1e-5, maxPx - minPx);
        double spanY = std::max(1e-5, maxPy - minPy);
        double usableW = W * (1.0 - 2.0 * opt.marginFraction);
        double usableH = H * (1.0 - 2.0 * opt.marginFraction);
        double scale = std::min(usableW / spanX, usableH / spanY);

        double midPx = 0.5 * (minPx + maxPx);
        double midPy = 0.5 * (minPy + maxPy);
        double cx = W * 0.5;
        double cy = H * 0.5;

        for (auto& pv : proj) {
            pv.sx = cx + (pv.sx - midPx) * scale;
            pv.sy = cy - (pv.sy - midPy) * scale; // Y-up world -> Y-down image
        }

        // 2. Rasterize triangles into high-DPI G-Buffer
        std::vector<GBufferPixel> gbuf(static_cast<size_t>(W) * static_cast<size_t>(H));

        auto edgeFn = [](double ax, double ay, double bx, double by, double px, double py) -> double {
            return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
        };

        for (const auto& tri : mesh.triangles) {
            const auto& p0 = proj[tri.i0];
            const auto& p1 = proj[tri.i1];
            const auto& p2 = proj[tri.i2];

            double area = edgeFn(p0.sx, p0.sy, p1.sx, p1.sy, p2.sx, p2.sy);
            if (std::abs(area) < 1e-6) continue;

            // Ensure consistent winding (double-sided botanical surfaces)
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

            int minX = std::max(0, static_cast<int>(std::floor(std::min({q0.sx, q1.sx, q2.sx}))));
            int maxX = std::min(W - 1, static_cast<int>(std::ceil(std::max({q0.sx, q1.sx, q2.sx}))));
            int minY = std::max(0, static_cast<int>(std::floor(std::min({q0.sy, q1.sy, q2.sy}))));
            int maxY = std::min(H - 1, static_cast<int>(std::ceil(std::max({q0.sy, q1.sy, q2.sy}))));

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

                    // Perspective-correct interpolation
                    double invZ = w0 * iz0 + w1 * iz1 + w2 * iz2;
                    float z = static_cast<float>(1.0 / invZ);

                    auto& pix = gbuf[rowOff + static_cast<size_t>(x)];
                    if (z < pix.z) {
                        double c0 = (w0 * iz0) * z;
                        double c1 = (w1 * iz1) * z;
                        double c2 = (w2 * iz2) * z;

                        Vec3 n = normalize(v0.normal * c0 + v1.normal * c1 + v2.normal * c2);
                        pix.z = z;
                        pix.nx = static_cast<float>(n.x);
                        pix.ny = static_cast<float>(n.y);
                        pix.nz = static_cast<float>(n.z);
                        pix.u = static_cast<float>(v0.u * c0 + v1.u * c1 + v2.u * c2);
                        pix.v = static_cast<float>(v0.v * c0 + v1.v * c1 + v2.v * c2);
                        pix.extra = static_cast<float>(v0.extra * c0 + v1.extra * c1 + v2.extra * c2);
                        pix.partId = tri.partId;
                        pix.material = static_cast<uint8_t>(tri.material);
                    }
                }
            }
        }

        // 3. Multi-scale Screen-Space Ambient Occlusion (SSAO) for rich petal-cup shadows
        std::vector<float> ao(static_cast<size_t>(W) * static_cast<size_t>(H), 1.0f);
        const double pxScale = std::min(W, H) / 2400.0;
        const int aoSamples = 20;

        // Precompute golden-spiral offsets
        std::vector<Vec2> aoOffsets(aoSamples);
        for (int i = 0; i < aoSamples; ++i) {
            double frac = (static_cast<double>(i) + 0.5) / aoSamples;
            double rad = (6.0 + 54.0 * std::pow(frac, 1.35)) * pxScale;
            double ang = i * GOLDEN_ANGLE;
            aoOffsets[static_cast<size_t>(i)] = {std::cos(ang) * rad, std::sin(ang) * rad};
        }

        #pragma omp parallel for schedule(dynamic, 16)
        for (int y = 0; y < H; ++y) {
            size_t rowOff = static_cast<size_t>(y) * static_cast<size_t>(W);
            for (int x = 0; x < W; ++x) {
                const auto& p = gbuf[rowOff + static_cast<size_t>(x)];
                if (p.partId == 0) continue;

                // Small deterministic per-pixel rotation to eliminate banding
                double rot = hash2D(x, y, 1337) * TWO_PI;
                double cr = std::cos(rot), sr = std::sin(rot);

                double occ = 0.0;
                for (int s = 0; s < aoSamples; ++s) {
                    const auto& o = aoOffsets[static_cast<size_t>(s)];
                    int sx = x + static_cast<int>(std::round(o.x * cr - o.y * sr));
                    int sy = y + static_cast<int>(std::round(o.x * sr + o.y * cr));
                    if (sx < 0 || sx >= W || sy < 0 || sy >= H) continue;
                    const auto& q = gbuf[static_cast<size_t>(sy) * static_cast<size_t>(W) + static_cast<size_t>(sx)];
                    if (q.partId == 0) continue;

                    double dz = static_cast<double>(p.z) - static_cast<double>(q.z);
                    if (dz > 0.006 && dz < 0.72) {
                        // Closer occluder casts stronger ambient shadow; attenuate very far gaps
                        double rangeFade = smoothstep(0.72, 0.14, dz);
                        double strength = smoothstep(0.006, 0.09, dz);
                        occ += strength * rangeFade;
                    }
                }
                double aoVal = 1.0 - 0.78 * std::clamp(occ / (aoSamples * 0.62), 0.0, 1.0);
                ao[rowOff + static_cast<size_t>(x)] = static_cast<float>(aoVal);
            }
        }

        // 4. Botanical Lighting, Micro-Vein Shading & Contour Accent Pass
        RenderImage out(W, H);

        // Studio botanical lighting directions (camera looks along -Z, so +Z is toward viewer)
        const Vec3 viewDir(0.0, 0.0, 1.0);
        const Vec3 keyLight = normalize(Vec3(-0.56, 0.68, 0.58));   // crisp upper-left key
        const Vec3 fillLight = normalize(Vec3(0.65, -0.25, 0.52));  // gentle lower-right bounce
        const Vec3 rimLight = normalize(Vec3(0.25, 0.72, -0.55));   // subtle top-back translucency
        const Vec3 halfVec = normalize(keyLight + viewDir);

        const int edgeRadius = std::max(1, static_cast<int>(std::round(1.6 * pxScale)));

        #pragma omp parallel for schedule(dynamic, 16)
        for (int y = 0; y < H; ++y) {
            size_t rowOff = static_cast<size_t>(y) * static_cast<size_t>(W);
            for (int x = 0; x < W; ++x) {
                size_t idx = rowOff + static_cast<size_t>(x);
                const auto& p = gbuf[idx];

                if (p.partId == 0) {
                    // Clean background (1.0 for paper light bg, 0.0 for noir dark bg)
                    float bg = opt.darkBackground ? 0.0f : 1.0f;
                    out.rgb[idx * 3 + 0] = bg;
                    out.rgb[idx * 3 + 1] = bg;
                    out.rgb[idx * 3 + 2] = bg;
                    out.mask[idx] = 0;
                    continue;
                }

                out.mask[idx] = 1;

                // Ensure normal faces camera for thin double-sided botanical sheets
                Vec3 N(p.nx, p.ny, p.nz);
                bool backFace = false;
                if (dot(N, viewDir) < 0.0) {
                    N = -N;
                    backFace = true;
                }
                N = normalize(N);

                double u = p.u;
                double v = p.v;
                double extra = p.extra;
                double aoTerm = ao[idx];
                MaterialId mat = static_cast<MaterialId>(p.material);

                // Per-pixel botanical micro-vein perturbation (crisp detail at high DPI!)
                double veinShade = 0.0;
                if (mat == MaterialId::Petal) {
                    double fanCoord = v * (18.0 + 11.0 * u);
                    double fineVein = std::cos(fanCoord * PI);
                    double microVein = std::cos(fanCoord * PI * 2.0 + 0.7);
                    double veinMask = smoothstep(0.06, 0.30, u) * smoothstep(1.0, 0.84, u);
                    veinShade = (0.55 * fineVein + 0.25 * microVein) * veinMask;

                    // Perturb normal slightly along tangent to catch silk highlights on veins
                    Vec3 tangent = normalize(cross(N, Vec3(0.0, 1.0, 0.05)));
                    N = normalize(N + tangent * (0.095 * std::sin(fanCoord * PI) * veinMask));
                } else if (mat == MaterialId::Leaf) {
                    double veinCoord = u * 10.5 - std::abs(v) * 2.9;
                    double latVein = std::pow(0.5 + 0.5 * std::cos(veinCoord * TWO_PI), 3.0);
                    double midribMask = std::exp(-v * v * 90.0) * (1.0 - 0.55 * u);
                    veinShade = 0.55 * latVein * smoothstep(0.04, 0.16, std::abs(v)) + 0.85 * midribMask;
                }

                // Compute directional lighting terms
                double ndlKey = dot(N, keyLight);
                // Soft wrap diffuse for silky botanical petals; sharper diffuse for leaves/stem
                double wrap = (mat == MaterialId::Petal) ? 0.36 : 0.18;
                double diffKey = clamp01((ndlKey + wrap) / (1.0 + wrap));
                double diffFill = clamp01((dot(N, fillLight) + 0.25) / 1.25);
                double ndv = clamp01(dot(N, viewDir));
                double fresnel = std::pow(1.0 - ndv, 2.6);
                double spec = std::pow(clamp01(dot(N, halfVec)), (mat == MaterialId::Petal) ? 20.0 : 28.0);
                double rimTerm = clamp01(dot(N, rimLight) + 0.45) * fresnel;

                // Crisp botanical copperplate silhouette & overlapping-part contour hairline
                double contour = 0.0;
                {
                    bool hitBoundary = false;
                    double maxDz = 0.0;
                    const int dx[8] = {-1, 1, 0, 0, -1, 1, -1, 1};
                    const int dy[8] = {0, 0, -1, 1, -1, -1, 1, 1};
                    for (int k = 0; k < 8; ++k) {
                        int nx = x + dx[k] * edgeRadius;
                        int ny = y + dy[k] * edgeRadius;
                        if (nx < 0 || nx >= W || ny < 0 || ny >= H) {
                            hitBoundary = true;
                            continue;
                        }
                        const auto& q = gbuf[static_cast<size_t>(ny) * static_cast<size_t>(W) + static_cast<size_t>(nx)];
                        if (q.partId == 0) {
                            hitBoundary = true;
                        } else if (q.partId != p.partId && q.z > p.z + 0.015f) {
                            maxDz = std::max(maxDz, static_cast<double>(q.z - p.z));
                        }
                    }
                    if (hitBoundary) {
                        contour = 0.78 * lerp(1.0, 0.72, diffKey);
                    } else if (maxDz > 0.015) {
                        contour = 0.62 * smoothstep(0.015, 0.11, maxDz) * lerp(1.0, 0.58, diffKey);
                    }
                }

                // Material-specific tonal & color synthesis
                double tone = 0.5;
                Vec3 color(0.5, 0.5, 0.5);

                switch (mat) {
                    case MaterialId::Petal: {
                        // Velvet-silk petal tone: deeper near inner base, luminous toward ruffled edge
                        double baseGrad = lerp(0.50, 0.96, smoothstep(0.0, 0.58, u));
                        double edgeGlow = 0.11 * smoothstep(0.75, 1.0, u) + 0.06 * smoothstep(0.76, 1.0, std::abs(v));
                        double whorlLift = lerp(-0.04, 0.05, extra);
                        double backDim = backFace ? 0.87 : 1.0;

                        double lit = (0.14 + 0.68 * diffKey + 0.16 * diffFill + 0.13 * spec + 0.16 * rimTerm);
                        tone = (lit * baseGrad * backDim + edgeGlow + whorlLift) * lerp(0.30, 1.0, aoTerm);
                        tone += 0.052 * veinShade * (0.45 + 0.55 * diffKey);

                        // Botanical rose/camellia color (used in risograph mode)
                        Vec3 deepRose(0.50, 0.09, 0.17);
                        Vec3 midRose(0.84, 0.29, 0.37);
                        Vec3 blushCream(0.98, 0.88, 0.85);
                        double tCol = clamp01(tone * 1.08);
                        color = (tCol < 0.52)
                                    ? lerp(deepRose, midRose, tCol / 0.52)
                                    : lerp(midRose, blushCream, (tCol - 0.52) / 0.48);
                        break;
                    }
                    case MaterialId::Pistil: {
                        double lit = 0.16 + 0.74 * diffKey + 0.16 * diffFill + 0.20 * spec;
                        tone = lit * lerp(0.25, 0.92, aoTerm) * 0.76;
                        color = lerp(Vec3(0.25, 0.18, 0.06), Vec3(0.88, 0.70, 0.25), clamp01(tone * 1.25));
                        break;
                    }
                    case MaterialId::StamenFilament: {
                        double lit = 0.18 + 0.70 * diffKey + 0.18 * rimTerm;
                        tone = lit * lerp(0.32, 1.0, aoTerm) * lerp(0.55, 0.92, u);
                        color = lerp(Vec3(0.45, 0.20, 0.12), Vec3(0.95, 0.82, 0.48), clamp01(tone));
                        break;
                    }
                    case MaterialId::StamenAnther: {
                        double lit = 0.30 + 0.68 * diffKey + 0.28 * spec + 0.20 * rimTerm;
                        tone = clamp01(lit * lerp(0.55, 1.0, aoTerm) * 1.08);
                        color = lerp(Vec3(0.68, 0.44, 0.08), Vec3(0.98, 0.86, 0.40), tone);
                        break;
                    }
                    case MaterialId::Sepal: {
                        double lit = 0.14 + 0.65 * diffKey + 0.16 * diffFill + 0.12 * rimTerm;
                        tone = lit * lerp(0.28, 0.95, aoTerm) * 0.58;
                        color = lerp(Vec3(0.08, 0.20, 0.14), Vec3(0.38, 0.60, 0.44), clamp01(tone * 1.55));
                        break;
                    }
                    case MaterialId::Stem: {
                        double ridge = 0.055 * std::cos(v * PI * 6.0);
                        double lit = 0.13 + 0.68 * diffKey + 0.16 * diffFill + 0.16 * spec;
                        tone = (lit * 0.56 + ridge) * lerp(0.35, 1.0, aoTerm);
                        color = lerp(Vec3(0.09, 0.20, 0.14), Vec3(0.38, 0.58, 0.42), clamp01(tone * 1.60));
                        break;
                    }
                    case MaterialId::Leaf: {
                        // Sculpted botanical foliage with luminous engraved pinnate venation
                        double lit = 0.15 + 0.64 * diffKey + 0.17 * diffFill + 0.16 * spec + 0.15 * rimTerm;
                        double leafBase = lit * 0.62 * lerp(0.36, 1.0, aoTerm);
                        tone = leafBase + 0.20 * veinShade * (0.40 + 0.60 * diffKey);
                        color = lerp(Vec3(0.08, 0.22, 0.16), Vec3(0.46, 0.70, 0.50), clamp01(tone * 1.45));
                        break;
                    }
                }

                // Apply delicate botanical engraving contour accent
                if (!opt.darkBackground) {
                    tone = clamp01(tone * (1.0 - contour));
                    color = color * (1.0 - contour * 0.72);
                } else {
                    tone = clamp01(tone + contour * 0.22 * (0.4 + 0.6 * diffKey));
                    color = lerp(color, Vec3(1.0, 0.98, 0.94), contour * 0.20);
                }

                // Sculpted botanical contrast S-curve tuned for crisp high-DPI dithering
                // Preserves pure bright petal highlights & deep velvety petal folds
                auto contrastCurve = [](double x) -> double {
                    x = clamp01(x);
                    // Gentle filmic S-curve with clean white & deep black anchors
                    double s = x * x * (3.0 - 2.0 * x);
                    return clamp01(lerp(x, s, 0.42));
                };

                if (opt.colorMode) {
                    out.rgb[idx * 3 + 0] = static_cast<float>(clamp01(color.x));
                    out.rgb[idx * 3 + 1] = static_cast<float>(clamp01(color.y));
                    out.rgb[idx * 3 + 2] = static_cast<float>(clamp01(color.z));
                } else {
                    float tVal = static_cast<float>(contrastCurve(tone));
                    out.rgb[idx * 3 + 0] = tVal;
                    out.rgb[idx * 3 + 1] = tVal;
                    out.rgb[idx * 3 + 2] = tVal;
                }
            }
        }

        return out;
    }
};

} // 
