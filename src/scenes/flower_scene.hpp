#pragma once

#include "../math3d.hpp"
#include "../mesh_primitives.hpp"
#include "../scene.hpp"

#include <cmath>
#include <cstdint>
#include <vector>

namespace super_dither::scenes {

struct FlowerConfig {
    uint64_t seed = 202607;
    double bloomOpenness = 1.0;
    bool drawBorder = false;
};

inline Scene buildFlowerScene(const FlowerConfig& cfg = {}) {
    enum MatIdx : uint16_t {
        MAT_PETAL = 0,
        MAT_PISTIL = 1,
        MAT_STAMEN_FILAMENT = 2,
        MAT_STAMEN_ANTHER = 3,
        MAT_SEPAL = 4,
        MAT_STEM = 5,
        MAT_LEAF = 6
    };

    Scene scene;
    scene.name = "flower";

    Rng rng(cfg.seed);
    uint16_t nextPartId = 1;
    Mesh& mesh = scene.mesh;

    const Vec3 bloomCenter(0.0, 0.45, 0.0);
    const double tiltX = 0.68;
    const double yawY = -0.12;
    const double rollZ = -0.09;

    auto toWorld = [&](const Vec3& local) -> Vec3 {
        Vec3 p = rotateX(local, tiltX);
        p = rotateY(p, yawY);
        p = rotateZ(p, rollZ);
        return p + bloomCenter;
    };

    // 1. Central domed receptacle & carpel stigmas
    {
        const uint16_t domeId = nextPartId++;
        prim::addParametricPatch(
            mesh, 20, 28, MAT_PISTIL, domeId, 0.0,
            [&](double u, double v) -> Vec3 {
                double theta = u * PI * 0.52;
                double phi = (v + 1.0) * PI;
                double spiralBump = 0.008 * std::sin(phi * 13.0 + u * 22.0) * std::sin(theta);
                double r = (0.145 + spiralBump) * std::sin(theta);
                double y = 0.14 * std::cos(theta) + 0.03 + spiralBump * 0.6;
                return toWorld({r * std::cos(phi), y, r * std::sin(phi)});
            },
            true);

        const int stigmaCount = 34;
        for (int k = 0; k < stigmaCount; ++k) {
            double frac = (static_cast<double>(k) + 0.5) / stigmaCount;
            double r = 0.125 * std::sqrt(frac);
            double phi = k * GOLDEN_ANGLE;
            double y = 0.165 - 0.055 * frac + rng.uniform(-0.004, 0.004);
            Vec3 worldPos = toWorld({r * std::cos(phi), y, r * std::sin(phi)});
            double rad = lerp(0.017, 0.013, frac);
            prim::addEllipsoid(mesh, worldPos,
                               Vec3(rad, 0, 0), Vec3(0, rad * 1.25, 0), Vec3(0, 0, rad),
                               6, 8, MAT_PISTIL, nextPartId++, frac);
        }
    }

    // 2. Lush phyllotaxis stamen crown (92 curved filaments + bilobed anthers)
    {
        const int stamenCount = 92;
        for (int k = 0; k < stamenCount; ++k) {
            double frac = static_cast<double>(k) / stamenCount;
            double ringR = lerp(0.145, 0.255, frac) + rng.uniform(-0.008, 0.008);
            double phi = k * GOLDEN_ANGLE + rng.uniform(-0.05, 0.05);
            double len = lerp(0.20, 0.30, frac) + rng.uniform(-0.025, 0.025);
            double flare = lerp(0.28, 0.72, frac) + rng.uniform(-0.08, 0.08);
            double curlBack = rng.uniform(0.03, 0.08);
            double wobble = rng.uniform(-0.02, 0.02);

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

            prim::addTube(
                mesh, 10, 6, MAT_STAMEN_FILAMENT, nextPartId++, frac,
                [&](double t) { return toWorld(stamenPosLocal(t)); },
                [](double t) { return lerp(0.0072, 0.0042, t); });

            Vec3 tipLocal = stamenPosLocal(1.0);
            Vec3 prevLocal = stamenPosLocal(0.85);
            Vec3 tipDir = normalize(toWorld(tipLocal) - toWorld(prevLocal));
            Vec3 sideDir = normalize(cross(tipDir, Vec3(0, 1, 0.2)));
            Vec3 upDir = normalize(cross(sideDir, tipDir));

            Vec3 tipWorld = toWorld(tipLocal);
            double aLen = rng.uniform(0.024, 0.032);
            double aRad = rng.uniform(0.011, 0.014);
            uint16_t antherId = nextPartId++;

            prim::addEllipsoid(mesh, tipWorld + sideDir * (aRad * 0.55),
                               sideDir * aRad, tipDir * (aLen * 0.65), upDir * aRad,
                               6, 8, MAT_STAMEN_ANTHER, antherId, frac);
            prim::addEllipsoid(mesh, tipWorld - sideDir * (aRad * 0.55),
                               sideDir * aRad, tipDir * (aLen * 0.65), upDir * aRad,
                               6, 8, MAT_STAMEN_ANTHER, antherId, frac);
        }
    }

    // 3. Layered whorls of sculpted, veined, organically ruffled petals (39 petals)
    {
        struct WhorlSpec {
            int count;
            double baseRadius, baseY, length, width;
            double openAngle, archCurve, tipCurl, cupDepth;
            double ruffleAmp, notchDepth, phaseOffset;
        };
        const std::vector<WhorlSpec> whorls = {
            {6, 0.22,  0.03, 0.44, 0.29, 0.42, 0.30, 0.05, 0.115, 0.018, 0.025, 0.15},
            {7, 0.24,  0.00, 0.57, 0.38, 0.66, 0.40, 0.08, 0.125, 0.024, 0.035, 0.62},
            {8, 0.25, -0.04, 0.72, 0.47, 0.90, 0.48, 0.11, 0.115, 0.030, 0.045, 0.28},
            {9, 0.25, -0.08, 0.85, 0.54, 1.12, 0.54, 0.13, 0.095, 0.035, 0.050, 0.85},
            {9, 0.24, -0.12, 0.94, 0.58, 1.32, 0.58, 0.15, 0.070, 0.038, 0.045, 0.48},
        };

        const int totalWhorls = static_cast<int>(whorls.size());
        for (int w = 0; w < totalWhorls; ++w) {
            const auto& spec = whorls[static_cast<size_t>(w)];
            double whorlFrac = static_cast<double>(w) / (totalWhorls - 1);

            for (int p = 0; p < spec.count; ++p) {
                double basePhi = spec.phaseOffset + TWO_PI * (static_cast<double>(p) / spec.count);
                double phi = basePhi + rng.uniform(-0.09, 0.09);
                double imbricate = ((p % 2 == 0) ? 1.0 : -1.0) * 0.035;
                double openAngle = (spec.openAngle + imbricate + rng.uniform(-0.045, 0.045)) * cfg.bloomOpenness;
                double length = spec.length * rng.uniform(0.93, 1.07);
                double width = spec.width * rng.uniform(0.93, 1.07);
                double baseR = spec.baseRadius + ((p % 2 == 0) ? 0.008 : -0.004);
                double baseY = spec.baseY - static_cast<double>(p % 2) * 0.006;

                double arch = spec.archCurve * rng.uniform(0.88, 1.14);
                double tipCurl = spec.tipCurl * rng.uniform(0.80, 1.25);
                double cup = spec.cupDepth * rng.uniform(0.85, 1.15);
                double ruffle = spec.ruffleAmp * rng.uniform(0.75, 1.30);
                double ruffleFreq = rng.uniform(2.3, 3.6);
                double rufflePhase = rng.uniform(0.0, TWO_PI);
                double asymTilt = rng.uniform(-0.08, 0.08);
                double twist = rng.uniform(-0.09, 0.09);
                double notch = spec.notchDepth * rng.uniform(0.6, 1.35);
                uint32_t noiseSeed = static_cast<uint32_t>(rng.nextU64() & 0xFFFF);

                prim::addParametricPatch(
                    mesh, 44, 34, MAT_PETAL, nextPartId++, whorlFrac,
                    [=](double u, double v) -> Vec3 {
                        double widthProfile = 0.0;
                        if (u <= 0.64) {
                            double t = u / 0.64;
                            widthProfile = 0.14 + 0.86 * std::pow(std::sin(t * PI * 0.5), 0.74);
                        } else {
                            double t = (u - 0.64) / 0.36;
                            widthProfile = std::sqrt(std::max(0.0, 1.0 - t * t));
                        }

                        double vMod = v * (1.0 + asymTilt * (v > 0 ? 1.0 : -1.0) * smoothstep(0.2, 0.9, u));
                        double xLocal = vMod * (width * 0.5) * widthProfile;

                        double cleft = -notch * std::exp(-v * v * 12.0) * smoothstep(0.58, 1.0, u);
                        double marginEdge = 0.018 * std::sin(v * PI * 2.5 + rufflePhase) * smoothstep(0.45, 1.0, u);
                        double uEff = std::max(0.0, u + cleft + marginEdge);

                        double theta = openAngle + arch * std::pow(uEff, 1.55)
                                       + tipCurl * std::pow(std::max(0.0, uEff - 0.62) / 0.38, 2.2);
                        double spineDist = uEff * length;
                        double avgTheta = openAngle + arch * 0.48 * std::pow(uEff, 1.55)
                                          + tipCurl * 0.32 * std::pow(std::max(0.0, uEff - 0.62) / 0.38, 2.2);

                        double zSpine = baseR + spineDist * std::sin(avgTheta);
                        double ySpine = baseY + spineDist * std::cos(avgTheta);

                        double cupOffset = cup * std::sin(u * PI * 0.92) * (1.0 - v * v);
                        double edgeWeight = smoothstep(0.32, 1.0, u) * (0.35 + 0.65 * v * v);
                        double wave = ruffle * edgeWeight * std::sin(v * PI * ruffleFreq + rufflePhase);
                        double silkNoise = 0.012 * smoothstep(0.15, 0.95, u) *
                                           fbm2D(u * 3.8, v * 3.2, 3, noiseSeed);

                        double veinAngle = v * (11.0 + 7.0 * u);
                        double veinRidge = 0.0042 * smoothstep(0.08, 0.35, u) *
                                           smoothstep(1.0, 0.85, u) *
                                           (0.65 * std::cos(veinAngle * PI) +
                                            0.35 * std::cos(veinAngle * PI * 2.0 + 0.6));

                        Vec3 inNormal(0.0, std::sin(theta), -std::cos(theta));
                        double twistAngle = twist * u * u;
                        double cT = std::cos(twistAngle), sT = std::sin(twistAngle);
                        double rx = xLocal * cT;
                        double rn = cupOffset + wave + silkNoise + veinRidge;

                        Vec3 pLocal(rx, ySpine + inNormal.y * rn + xLocal * sT * 0.45, zSpine + inNormal.z * rn);
                        return toWorld(rotateY(pLocal, phi));
                    },
                    true);
            }
        }
    }

    // 4. Calyx cup & 5 graceful tapered sepals
    {
        prim::addTube(
            mesh, 14, 20, MAT_SEPAL, nextPartId++, 0.0,
            [&](double t) { return toWorld({0.0, lerp(-0.10, -0.35, t), 0.0}); },
            [](double t) { return 0.050 + 0.175 * std::pow(1.0 - t, 1.12) * (0.75 + 0.25 * std::sin(t * PI)); },
            0.03, 5);

        for (int s = 0; s < 5; ++s) {
            double phi = 0.55 + TWO_PI * static_cast<double>(s) / 5.0 + rng.uniform(-0.07, 0.07);
            double len = rng.uniform(0.54, 0.66);
            double width = rng.uniform(0.16, 0.20);
            double droop = rng.uniform(1.68, 1.94);
            double curl = rng.uniform(0.25, 0.42);
            prim::addParametricPatch(
                mesh, 24, 14, MAT_SEPAL, nextPartId++, static_cast<double>(s) / 5.0,
                [=](double u, double v) -> Vec3 {
                    double wProf = std::sin(u * PI * 0.85 + 0.15) * std::pow(1.0 - u, 0.58);
                    double xLocal = v * (width * 0.5) * wProf;
                    double theta = droop + curl * u * u;
                    double r = 0.15 + u * len * std::sin(theta);
                    double y = -0.15 + u * len * std::cos(theta);
                    double keel = -0.015 * (1.0 - std::abs(v)) * (1.0 - u);
                    return toWorld(rotateY({xLocal, y + keel, r}, phi));
                },
                true);
        }
    }

    // 5. Graceful S-curved fluted stem & trifoliate compound serrated leaves
    {
        Vec3 stemTop = toWorld({0.0, -0.33, 0.0});
        Vec3 stemTopTangent = normalize(toWorld({0.0, -0.46, 0.0}) - stemTop);

        auto stemCurve = [=](double t) -> Vec3 {
            double y = lerp(stemTop.y, -1.78, t);
            double x = stemTop.x + stemTopTangent.x * 0.30 * t * (1.0 - t)
                       - 0.17 * std::sin(t * PI * 1.15) - 0.08 * t * t;
            double z = stemTop.z + stemTopTangent.z * 0.24 * t * (1.0 - t) - 0.16 * t;
            return {x, y, z};
        };

        prim::addTube(
            mesh, 52, 18, MAT_STEM, nextPartId++, 0.0,
            stemCurve,
            [](double t) { return lerp(0.050, 0.056, t) * (1.0 + 0.035 * std::sin(t * 14.0)); },
            0.032, 6);

        // Clean botanical diagonal stem cut cap
        {
            Vec3 bottomPos = stemCurve(1.0);
            Vec3 bottomTan = normalize(stemCurve(1.0) - stemCurve(0.97));
            Vec3 sideA = normalize(cross(bottomTan, Vec3(0, 0, 1)));
            Vec3 sideB = normalize(cross(bottomTan, sideA));
            prim::addEllipsoid(mesh, bottomPos,
                               sideA * 0.054, bottomTan * 0.014, sideB * 0.054,
                               5, 14, MAT_STEM, nextPartId++, 0.8);
        }

        auto addLeafBlade = [&](const Vec3& bladeStart, const Vec3& dirWorld, const Vec3& upWorld,
                                double leafLen, double leafWidth, double archDown,
                                double twistAngle, double rollAngle) {
            Vec3 fwd = normalize(dirWorld);
            Vec3 right = normalize(cross(fwd, upWorld));
            Vec3 up = normalize(cross(right, fwd));
            Vec3 rRolled = right * std::cos(rollAngle) + up * std::sin(rollAngle);
            Vec3 uRolled = -right * std::sin(rollAngle) + up * std::cos(rollAngle);
            uint32_t leafSeed = static_cast<uint32_t>(rng.nextU64() & 0xFFFF);

            prim::addParametricPatch(
                mesh, 46, 26, MAT_LEAF, nextPartId++, 0.0,
                [=](double u, double v) -> Vec3 {
                    double baseW = std::pow(std::sin(u * PI * 0.94 + 0.04), 0.78) *
                                   std::pow(1.0 - u, 0.30) * 1.24;
                    double toothZone = smoothstep(0.10, 0.22, u) * smoothstep(0.95, 0.80, u);
                    double toothCycle = u * 11.5;
                    double toothFrac = toothCycle - std::floor(toothCycle);
                    double tooth = (toothFrac < 0.72) ? (toothFrac / 0.72) : ((1.0 - toothFrac) / 0.28);
                    double serration = 1.0 + 0.12 * tooth * toothZone * smoothstep(0.62, 1.0, std::abs(v));

                    double xLocal = v * (leafWidth * 0.5) * baseW * serration;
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
                    return bladeStart + fwd * s + rAxis * xLocal + uAxis * (yArch + vFold + pinnateVein + midrib + organic);
                },
                true);
        };

        auto addCompoundLeafTriad = [&](double stemT, double sideSign, double scaleFactor) {
            Vec3 anchor = stemCurve(stemT);
            Vec3 mainDir = normalize(Vec3(sideSign * 0.92, -0.08, 0.28));
            Vec3 upRef(0.0, 1.0, 0.18);
            double rachisLen = 0.26 * scaleFactor;
            auto rachisCurve = [=](double t) -> Vec3 {
                return anchor + mainDir * (t * rachisLen) + upRef * (0.035 * std::sin(t * PI) * scaleFactor);
            };

            prim::addTube(mesh, 12, 8, MAT_STEM, nextPartId++, 0.4, rachisCurve,
                          [=](double t) { return lerp(0.023, 0.013, t) * scaleFactor; });

            addLeafBlade(rachisCurve(0.96), mainDir, upRef,
                         0.78 * scaleFactor, 0.39 * scaleFactor,
                         0.27, sideSign * 0.20, -sideSign * 0.30);

            Vec3 midNode = rachisCurve(0.50);

            Vec3 upLatDir = normalize(Vec3(sideSign * 0.62, 0.44, 0.25));
            Vec3 upLatStart = midNode + upLatDir * (0.055 * scaleFactor);
            prim::addTube(mesh, 6, 7, MAT_STEM, nextPartId++, 0.4,
                          [=](double t) { return lerp(midNode, upLatStart, t); },
                          [=](double t) { return lerp(0.015, 0.010, t) * scaleFactor; });
            addLeafBlade(upLatStart - upLatDir * 0.01, upLatDir, upRef,
                         0.52 * scaleFactor, 0.28 * scaleFactor,
                         0.22, -sideSign * 0.14, -sideSign * 0.16);

            Vec3 lowLatDir = normalize(Vec3(sideSign * 0.56, -0.58, 0.30));
            Vec3 lowLatStart = midNode + lowLatDir * (0.055 * scaleFactor);
            prim::addTube(mesh, 6, 7, MAT_STEM, nextPartId++, 0.4,
                          [=](double t) { return lerp(midNode, lowLatStart, t); },
                          [=](double t) { return lerp(0.015, 0.010, t) * scaleFactor; });
            addLeafBlade(lowLatStart - lowLatDir * 0.01, lowLatDir, upRef,
                         0.54 * scaleFactor, 0.28 * scaleFactor,
                         0.24, sideSign * 0.22, -sideSign * 0.38);
        };

        addCompoundLeafTriad(0.45, +1.0, 1.00);
        addCompoundLeafTriad(0.62, -1.0, 0.94);
    }

    // 6. Camera, Botanical Studio Lighting, and Engraving Configuration
    scene.camera.mode = CameraMode::AutoFrameSpecimen;
    scene.camera.specimenDistance = 6.4;
    scene.camera.marginFraction = 0.085;

    const Vec3 keyLight = normalize(Vec3(-0.56, 0.68, 0.58));
    const Vec3 fillLight = normalize(Vec3(0.65, -0.25, 0.52));
    const Vec3 rimLight = normalize(Vec3(0.25, 0.72, -0.55));
    const Vec3 halfVec = normalize(keyLight + Vec3(0.0, 0.0, 1.0));

    scene.lights = {
        {LightType::Directional, keyLight,  0.72, 0.30, 0.0, 0.20, 0.0},
        {LightType::Directional, fillLight, 0.18, 0.25, 0.0, 0.0,  0.0},
        {LightType::Directional, rimLight,  0.18, 0.45, 0.0, 0.0,  0.0}
    };

    scene.engraving.drawBorder = cfg.drawBorder;
    scene.engraving.contourBoundary = 0.78;
    scene.engraving.contourOverlap = 0.62;
    scene.engraving.contourDepthBias = 0.015;
    scene.engraving.aoRadiusMin = 6.0;
    scene.engraving.aoRadiusMax = 60.0;
    scene.engraving.aoSamples = 20;
    scene.engraving.aoStrength = 0.78;
    scene.engraving.aoScaleWithDepth = false;
    scene.engraving.sCurveStrength = 0.42;

    // 7. Botanical Materials (micro-vein silk petals, glowing pollen, veined serrated leaves)
    scene.materials.resize(7);

    scene.materials[MAT_PETAL].name = "petal";
    scene.materials[MAT_PETAL].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        Vec3 N = in.normal;
        double fanCoord = in.v * (18.0 + 11.0 * in.u);
        double veinMask = smoothstep(0.06, 0.30, in.u) * smoothstep(1.0, 0.84, in.u);
        double veinShade = (0.55 * std::cos(fanCoord * PI) + 0.25 * std::cos(fanCoord * PI * 2.0 + 0.7)) * veinMask;
        Vec3 tangent = normalize(cross(N, Vec3(0.0, 1.0, 0.05)));
        N = normalize(N + tangent * (0.095 * std::sin(fanCoord * PI) * veinMask));

        double diffKey = clamp01((dot(N, keyLight) + 0.36) / 1.36);
        double diffFill = clamp01((dot(N, fillLight) + 0.25) / 1.25);
        double fresnel = std::pow(1.0 - clamp01(dot(N, in.viewDir)), 2.6);
        double spec = std::pow(clamp01(dot(N, halfVec)), 20.0);
        double rimTerm = clamp01(dot(N, rimLight) + 0.45) * fresnel;

        double baseGrad = lerp(0.50, 0.96, smoothstep(0.0, 0.58, in.u));
        double edgeGlow = 0.11 * smoothstep(0.75, 1.0, in.u) + 0.06 * smoothstep(0.76, 1.0, std::abs(in.v));
        double whorlLift = lerp(-0.04, 0.05, in.extra);
        double backDim = in.backFace ? 0.87 : 1.0;

        double lit = 0.14 + 0.68 * diffKey + 0.16 * diffFill + 0.13 * spec + 0.16 * rimTerm;
        double tone = (lit * baseGrad * backDim + edgeGlow + whorlLift) * lerp(0.30, 1.0, in.ao);
        tone += 0.052 * veinShade * (0.45 + 0.55 * diffKey);

        Vec3 deepRose(0.50, 0.09, 0.17);
        Vec3 midRose(0.84, 0.29, 0.37);
        Vec3 blushCream(0.98, 0.88, 0.85);
        double tCol = clamp01(tone * 1.08);
        Vec3 col = (tCol < 0.52) ? lerp(deepRose, midRose, tCol / 0.52)
                                 : lerp(midRose, blushCream, (tCol - 0.52) / 0.48);
        return SurfaceEvalOutput{tone, col, 0.0, false};
    };

    scene.materials[MAT_PISTIL].name = "pistil";
    scene.materials[MAT_PISTIL].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double diffKey = clamp01((dot(in.normal, keyLight) + 0.18) / 1.18);
        double diffFill = clamp01((dot(in.normal, fillLight) + 0.25) / 1.25);
        double spec = std::pow(clamp01(dot(in.normal, halfVec)), 28.0);
        double tone = (0.16 + 0.74 * diffKey + 0.16 * diffFill + 0.20 * spec) * lerp(0.25, 0.92, in.ao) * 0.76;
        Vec3 col = lerp(Vec3(0.25, 0.18, 0.06), Vec3(0.88, 0.70, 0.25), clamp01(tone * 1.25));
        return SurfaceEvalOutput{tone, col, 0.0, false};
    };

    scene.materials[MAT_STAMEN_FILAMENT].name = "stamen_filament";
    scene.materials[MAT_STAMEN_FILAMENT].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double diffKey = clamp01((dot(in.normal, keyLight) + 0.18) / 1.18);
        double fresnel = std::pow(1.0 - clamp01(dot(in.normal, in.viewDir)), 2.6);
        double rimTerm = clamp01(dot(in.normal, rimLight) + 0.45) * fresnel;
        double tone = (0.18 + 0.70 * diffKey + 0.18 * rimTerm) * lerp(0.32, 1.0, in.ao) * lerp(0.55, 0.92, in.u);
        Vec3 col = lerp(Vec3(0.45, 0.20, 0.12), Vec3(0.95, 0.82, 0.48), clamp01(tone));
        return SurfaceEvalOutput{tone, col, 0.0, false};
    };

    scene.materials[MAT_STAMEN_ANTHER].name = "stamen_anther";
    scene.materials[MAT_STAMEN_ANTHER].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double diffKey = clamp01((dot(in.normal, keyLight) + 0.18) / 1.18);
        double fresnel = std::pow(1.0 - clamp01(dot(in.normal, in.viewDir)), 2.6);
        double spec = std::pow(clamp01(dot(in.normal, halfVec)), 28.0);
        double rimTerm = clamp01(dot(in.normal, rimLight) + 0.45) * fresnel;
        double tone = clamp01((0.30 + 0.68 * diffKey + 0.28 * spec + 0.20 * rimTerm) * lerp(0.55, 1.0, in.ao) * 1.08);
        Vec3 col = lerp(Vec3(0.68, 0.44, 0.08), Vec3(0.98, 0.86, 0.40), tone);
        return SurfaceEvalOutput{tone, col, 0.0, false};
    };

    scene.materials[MAT_SEPAL].name = "sepal";
    scene.materials[MAT_SEPAL].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double diffKey = clamp01((dot(in.normal, keyLight) + 0.18) / 1.18);
        double diffFill = clamp01((dot(in.normal, fillLight) + 0.25) / 1.25);
        double fresnel = std::pow(1.0 - clamp01(dot(in.normal, in.viewDir)), 2.6);
        double rimTerm = clamp01(dot(in.normal, rimLight) + 0.45) * fresnel;
        double tone = (0.14 + 0.65 * diffKey + 0.16 * diffFill + 0.12 * rimTerm) * lerp(0.28, 0.95, in.ao) * 0.58;
        Vec3 col = lerp(Vec3(0.08, 0.20, 0.14), Vec3(0.38, 0.60, 0.44), clamp01(tone * 1.55));
        return SurfaceEvalOutput{tone, col, 0.0, false};
    };

    scene.materials[MAT_STEM].name = "stem";
    scene.materials[MAT_STEM].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double diffKey = clamp01((dot(in.normal, keyLight) + 0.18) / 1.18);
        double diffFill = clamp01((dot(in.normal, fillLight) + 0.25) / 1.25);
        double spec = std::pow(clamp01(dot(in.normal, halfVec)), 28.0);
        double ridge = 0.055 * std::cos(in.v * PI * 6.0);
        double tone = ((0.13 + 0.68 * diffKey + 0.16 * diffFill + 0.16 * spec) * 0.56 + ridge) * lerp(0.35, 1.0, in.ao);
        Vec3 col = lerp(Vec3(0.09, 0.20, 0.14), Vec3(0.38, 0.58, 0.42), clamp01(tone * 1.60));
        return SurfaceEvalOutput{tone, col, 0.0, false};
    };

    scene.materials[MAT_LEAF].name = "leaf";
    scene.materials[MAT_LEAF].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double diffKey = clamp01((dot(in.normal, keyLight) + 0.18) / 1.18);
        double diffFill = clamp01((dot(in.normal, fillLight) + 0.25) / 1.25);
        double fresnel = std::pow(1.0 - clamp01(dot(in.normal, in.viewDir)), 2.6);
        double spec = std::pow(clamp01(dot(in.normal, halfVec)), 28.0);
        double rimTerm = clamp01(dot(in.normal, rimLight) + 0.45) * fresnel;

        double veinCoord = in.u * 10.5 - std::abs(in.v) * 2.9;
        double latVein = std::pow(0.5 + 0.5 * std::cos(veinCoord * TWO_PI), 3.0);
        double midribMask = std::exp(-in.v * in.v * 90.0) * (1.0 - 0.55 * in.u);
        double veinShade = 0.55 * latVein * smoothstep(0.04, 0.16, std::abs(in.v)) + 0.85 * midribMask;

        double leafBase = (0.15 + 0.64 * diffKey + 0.17 * diffFill + 0.16 * spec + 0.15 * rimTerm) * 0.62 * lerp(0.36, 1.0, in.ao);
        double tone = leafBase + 0.20 * veinShade * (0.40 + 0.60 * diffKey);
        Vec3 col = lerp(Vec3(0.08, 0.22, 0.16), Vec3(0.46, 0.70, 0.50), clamp01(tone * 1.45));
        return SurfaceEvalOutput{tone, col, 0.0, false};
    };

    return scene;
}

} // namespace super_dither::scenes
