#pragma once

#include "../math3d.hpp"
#include "../mesh_primitives.hpp"
#include "../scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace super_dither::scenes {

struct HellConfig {
    uint64_t seed = 6662026;
    bool drawBorder = true;
};

inline Scene buildHellScene(const HellConfig& cfg = {}) {
    enum MatIdx : uint16_t {
        MAT_BASALT = 0,
        MAT_GOTHIC_STONE = 1,
        MAT_IRON_CHAIN = 2,
        MAT_LAVA = 3,
        MAT_DEAD_WOOD = 4,
        MAT_FIGURE = 5,
        MAT_FIRE_WINDOW = 6
    };

    Scene scene;
    scene.name = "hell";

    Rng rng(cfg.seed);
    uint16_t nextPartId = 1;
    Mesh& mesh = scene.mesh;

    // Gothic pointed ogive helpers
    auto evalGothicOgive = [](double t, double side, double halfSpan, double archHeight, double pointiness = 0.55) -> Vec2 {
        double c = halfSpan * pointiness;
        double R = halfSpan + c;
        double alphaMax = std::acos(std::clamp(c / R, -0.99, 0.99));
        double sinMax = std::max(1e-5, std::sin(alphaMax));
        double ang = t * alphaMax;
        return {side * (R * std::cos(ang) - c), archHeight * (std::sin(ang) / sinMax)};
    };

    auto evalGothicOgiveYAtX = [](double absX, double halfSpan, double archHeight, double pointiness = 0.55) -> double {
        if (absX >= halfSpan) return 0.0;
        double c = halfSpan * pointiness;
        double R = halfSpan + c;
        double sinMax = std::sqrt(std::max(1e-6, 1.0 - (c / R) * (c / R)));
        double cosAng = std::clamp((absX + c) / R, -1.0, 1.0);
        return archHeight * (std::sqrt(std::max(0.0, 1.0 - cosAng * cosAng)) / sinMax);
    };

    auto addPointedGothicArch = [&](const Vec3& centerBase, double halfSpan, double archHeight,
                                    double ribThickness, double depthZ, double yaw,
                                    uint16_t matId, uint16_t partId, bool brokenTop = false, double pointiness = 0.58) {
        const int segs = 32;
        for (int side = -1; side <= 1; side += 2) {
            double maxT = brokenTop ? ((side < 0) ? 0.85 : 0.74) : 1.0;
            const int n = std::max(4, static_cast<int>(segs * maxT));

            for (int i = 0; i < n; ++i) {
                double t0 = maxT * static_cast<double>(i) / n;
                double t1 = maxT * static_cast<double>(i + 1) / n;
                Vec2 p0 = evalGothicOgive(t0, side, halfSpan, archHeight, pointiness);
                Vec2 p1 = evalGothicOgive(t1, side, halfSpan, archHeight, pointiness);

                auto outwardN = [&](double t) -> Vec2 {
                    double dt = 0.002;
                    Vec2 qa = evalGothicOgive(std::max(0.0, t - dt), side, halfSpan, archHeight, pointiness);
                    Vec2 qb = evalGothicOgive(std::min(1.0, t + dt), side, halfSpan, archHeight, pointiness);
                    Vec2 tg = qb - qa;
                    double l = std::hypot(tg.x, tg.y);
                    if (l < 1e-8) return {static_cast<double>(side), 0.0};
                    return {side * tg.y / l, -side * tg.x / l};
                };

                Vec2 n0 = outwardN(t0);
                Vec2 n1 = outwardN(t1);
                Vec2 a0 = p0, b0 = p0 + n0 * ribThickness;
                Vec2 a1 = p1, b1 = p1 + n1 * ribThickness;

                if (!brokenTop && i == n - 1) {
                    b1.x = 0.0;
                    b1.y = archHeight + ribThickness * 1.18;
                }

                auto toW = [&](const Vec2& q, double dz) -> Vec3 {
                    return centerBase + rotateY({q.x, q.y, dz}, yaw);
                };

                double hz = depthZ * 0.5;
                Vec3 f0 = toW(a0,  hz), f1 = toW(b0,  hz), f2 = toW(b1,  hz), f3 = toW(a1,  hz);
                Vec3 k0 = toW(a0, -hz), k1 = toW(b0, -hz), k2 = toW(b1, -hz), k3 = toW(a1, -hz);

                auto emitQuad = [&](const Vec3& q0, const Vec3& q1, const Vec3& q2, const Vec3& q3) {
                    Vec3 nrm = normalize(cross(q1 - q0, q2 - q0));
                    uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
                    mesh.vertices.push_back({q0, nrm, 0, t0, 0.2});
                    mesh.vertices.push_back({q1, nrm, 1, t0, 0.2});
                    mesh.vertices.push_back({q2, nrm, 1, t1, 0.2});
                    mesh.vertices.push_back({q3, nrm, 0, t1, 0.2});
                    mesh.triangles.push_back({base, base + 1, base + 2, matId, partId});
                    mesh.triangles.push_back({base, base + 2, base + 3, matId, partId});
                };

                emitQuad(f0, f1, f2, f3);
                emitQuad(k1, k0, k3, k2);
                emitQuad(k0, f0, f3, k3);
                emitQuad(f1, k1, k2, f2);
            }
        }
    };

    auto addArchSpandrelWall = [&](double xCenter, double springY, double halfSpan, double archHeight,
                                   double deckYBase, double deckLiftScale, double zCenter, double depthZ,
                                   uint16_t matId, uint16_t partId, double pointiness = 0.58) {
        const int segs = 36;
        const double hz = depthZ * 0.5;
        for (int i = 0; i < segs; ++i) {
            double u0 = static_cast<double>(i) / segs;
            double u1 = static_cast<double>(i + 1) / segs;
            double lx0 = lerp(-halfSpan, halfSpan, u0);
            double lx1 = lerp(-halfSpan, halfSpan, u1);
            double yBot0 = springY + evalGothicOgiveYAtX(std::abs(lx0), halfSpan, archHeight, pointiness);
            double yBot1 = springY + evalGothicOgiveYAtX(std::abs(lx1), halfSpan, archHeight, pointiness);
            double wx0 = xCenter + lx0, wx1 = xCenter + lx1;
            double yTop0 = std::max(yBot0 + 0.08, deckYBase + deckLiftScale * std::cos(std::clamp(wx0 / 4.8, -1.0, 1.0) * PI * 0.44));
            double yTop1 = std::max(yBot1 + 0.08, deckYBase + deckLiftScale * std::cos(std::clamp(wx1 / 4.8, -1.0, 1.0) * PI * 0.44));

            auto emitQuad = [&](const Vec3& q0, const Vec3& q1, const Vec3& q2, const Vec3& q3) {
                Vec3 nrm = normalize(cross(q1 - q0, q2 - q0));
                uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
                mesh.vertices.push_back({q0, nrm, u0, 0, 0.1});
                mesh.vertices.push_back({q1, nrm, u1, 0, 0.1});
                mesh.vertices.push_back({q2, nrm, u1, 1, 0.1});
                mesh.vertices.push_back({q3, nrm, u0, 1, 0.1});
                mesh.triangles.push_back({base, base + 1, base + 2, matId, partId});
                mesh.triangles.push_back({base, base + 2, base + 3, matId, partId});
            };

            emitQuad({wx0, yBot0, zCenter + hz}, {wx1, yBot1, zCenter + hz},
                     {wx1, yTop1, zCenter + hz}, {wx0, yTop0, zCenter + hz});
            emitQuad({wx1, yBot1, zCenter - hz}, {wx0, yBot0, zCenter - hz},
                     {wx0, yTop0, zCenter - hz}, {wx1, yTop1, zCenter - hz});
            emitQuad({wx0, yBot0, zCenter - hz}, {wx1, yBot1, zCenter - hz},
                     {wx1, yBot1, zCenter + hz}, {wx0, yBot0, zCenter + hz});
        }
    };

    // 1. Fractured Basalt Canyon Walls & Concentric Terraces
    {
        for (int side = -1; side <= 1; side += 2) {
            uint32_t seed = (side < 0) ? 101 : 202;
            prim::addParametricPatch(
                mesh, 120, 80, MAT_BASALT, nextPartId++, (side < 0 ? 0.0 : 1.0),
                [=](double u, double v) -> Vec3 {
                    double z = lerp(4.2, -16.8, u);
                    double yBase = lerp(-5.0, 4.3, v);
                    double canyonHalfW = lerp(1.65, 5.2, std::pow(u, 0.72));
                    canyonHalfW -= 0.72 * std::exp(-std::pow((u - 0.31) / 0.13, 2.0));
                    double terrace = std::floor(v * 5.0) * 0.24 + 0.12 * std::sin(v * PI * 10.0);
                    double wallSlope = std::pow(v, 1.38) * 1.75 + terrace;
                    double crag = ridgedFbm2D(z * 0.42, yBase * 0.48, 5, seed) * 1.25;
                    double fineCrag = ridgedFbm2D(z * 1.15, yBase * 1.35, 3, seed + 41) * 0.32;
                    double strata = 0.20 * fbm2D(z * 0.25, yBase * 2.1, 3, seed + 17);
                    double basaltCol = 0.15 * std::sin(z * 4.2 + fbm2D(z * 0.5, yBase * 0.3, 2, seed) * 2.0);
                    double rimSpike = smoothstep(0.76, 1.0, v) * (1.30 * ridgedFbm2D(z * 0.58, 1.2, 4, seed + 55) - 0.20);
                    double xMag = canyonHalfW + wallSlope - crag * 0.80 - fineCrag + strata + basaltCol + smoothstep(0.64, 1.0, v) * 1.05;
                    double y = yBase + rimSpike * 1.35 + 0.20 * fbm2D(z * 0.45, v * 4.0, 3, seed + 9);
                    return {side * xMag, y, z};
                },
                false, (side > 0));
        }

        for (int side = -1; side <= 1; side += 2) {
            uint32_t seed = (side < 0) ? 707 : 808;
            prim::addParametricPatch(
                mesh, 56, 56, MAT_BASALT, nextPartId++, 0.5,
                [=](double u, double v) -> Vec3 {
                    double z = lerp(5.0, 0.8, v);
                    double xEdge = (side < 0) ? lerp(-0.65, -3.5, u) : lerp(0.75, 3.6, u);
                    double crag = ridgedFbm2D(xEdge * 1.25, z * 1.05, 5, seed);
                    double detail = 0.18 * ridgedFbm2D(xEdge * 3.1, z * 2.8, 3, seed + 33);
                    double y = -2.28 + 1.32 * smoothstep(0.0, 0.55, u) + 0.62 * crag + detail - 0.48 * (1.0 - v);
                    return {xEdge, y, z};
                },
                false, (side > 0));
        }

        prim::addParametricPatch(
            mesh, 96, 28, MAT_BASALT, nextPartId++, 0.9,
            [=](double u, double v) -> Vec3 {
                double x = lerp(-13.0, 13.0, u);
                double centerValley = 1.0 - 0.72 * std::exp(-x * x / 17.0);
                double peak = (2.6 + 4.8 * ridgedFbm2D(x * 0.30, 3.1, 5, 999)) * centerValley;
                double y = lerp(-4.2, -4.2 + peak, v);
                double z = -16.8 - 2.2 * std::abs(u - 0.5) + 0.9 * fbm2D(x * 0.4, y * 0.4, 3, 991);
                return {x, y, z};
            });
    }

    // 2. Molten River of Fire (Phlegethon), Obsidian Crags & Lava Cascades
    {
        prim::addParametricPatch(
            mesh, 90, 56, MAT_LAVA, nextPartId++, 1.0,
            [=](double u, double v) -> Vec3 {
                double z = lerp(4.0, -15.5, u);
                double width = lerp(2.2, 7.2, std::pow(u, 0.75));
                double x = 0.55 * std::sin(u * PI * 2.4) + (v - 0.5) * 2.0 * width;
                double y = lerp(-3.75, -4.35, u) + 0.09 * fbm2D(x * 1.1, z * 0.85, 3, 444);
                return {x, y, z};
            });

        auto addCraggyBoulder = [&](const Vec3& center, double rx, double ry, double rz, uint32_t seed) {
            prim::addParametricPatch(
                mesh, 16, 22, MAT_BASALT, nextPartId++, 0.15,
                [=](double u, double v) -> Vec3 {
                    double theta = u * PI * 0.62, phi = v * TWO_PI;
                    double crag = 0.55 + 0.65 * ridgedFbm2D(std::cos(phi) * 1.9 + seed * 0.1,
                                                            std::sin(phi) * 1.9 + u * 2.4, 4, seed);
                    return {
                        center.x + rx * std::sin(theta) * std::cos(phi) * crag,
                        center.y + ry * std::cos(theta) * crag,
                        center.z + rz * std::sin(theta) * std::sin(phi) * crag
                    };
                });
        };
        addCraggyBoulder({-0.82, -4.05, -3.9}, 0.55, 0.42, 0.48, 511);
        addCraggyBoulder({ 0.78, -4.08, -4.7}, 0.62, 0.48, 0.52, 613);
        addCraggyBoulder({-0.18, -4.22, -7.2}, 0.75, 0.55, 0.62, 719);

        auto addLavaFall = [&](double xCliff, double zPos, double yTop, double yBot, double width, double sideSign) {
            prim::addParametricPatch(
                mesh, 30, 12, MAT_LAVA, nextPartId++, 0.82,
                [=](double u, double v) -> Vec3 {
                    double y = lerp(yTop, yBot, u);
                    double xOut = xCliff - sideSign * (0.45 * std::pow(u, 0.65) + 0.10 * std::sin(u * 14.0));
                    return {xOut, y, zPos + (v - 0.5) * width * lerp(0.55, 1.45, u)};
                });
        };
        addLavaFall(-2.80, -5.2, -0.4, -4.25, 0.40, -1.0);
        addLavaFall( 3.20, -6.3,  0.2, -4.25, 0.46,  1.0);
    }

    // 3. Monumental Pointed Gothic Viaduct Bridge of Dis & Cloaked Pilgrims
    {
        const double zBridge = -2.4, deckBaseY = -1.05, deckLift = 0.36;
        uint16_t bridgeId = nextPartId++;

        addArchSpandrelWall(0.0, -3.65, 1.92, 2.55, deckBaseY, deckLift, zBridge, 0.96, MAT_GOTHIC_STONE, bridgeId, 0.58);
        addPointedGothicArch({0.0, -3.65, zBridge}, 1.92, 2.55, 0.22, 1.12, 0.0, MAT_GOTHIC_STONE, nextPartId++, false, 0.58);

        for (int side = -1; side <= 1; side += 2) {
            addArchSpandrelWall(side * 3.42, -3.60, 1.05, 2.15, deckBaseY, deckLift, zBridge, 0.92, MAT_GOTHIC_STONE, bridgeId, 0.62);
            addPointedGothicArch({side * 3.42, -3.60, zBridge}, 1.05, 2.15, 0.18, 1.04, 0.0, MAT_GOTHIC_STONE, nextPartId++, false, 0.62);
        }

        for (int s = 0; s < 36; ++s) {
            double u = (static_cast<double>(s) + 0.5) / 36.0;
            double x = lerp(-4.5, 4.5, u);
            double yDeck = deckBaseY + deckLift * std::cos(std::clamp(x / 4.8, -1.0, 1.0) * PI * 0.44);
            double segW = 9.0 / 36.0 + 0.02;
            prim::addBox(mesh, {x, yDeck + 0.04, zBridge}, {segW, 0.14, 1.12}, 0.0, MAT_GOTHIC_STONE, bridgeId, 1.0, 0.2);
            prim::addBox(mesh, {x, yDeck + 0.14, zBridge + 0.46}, {segW, 0.12, 0.10}, 0.0, MAT_GOTHIC_STONE, bridgeId, 1.0, 0.2);
            if ((s % 2 == 0) && std::abs(x) > 0.48) {
                prim::addBox(mesh, {x, yDeck + 0.24, zBridge + 0.46}, {segW * 0.65, 0.16, 0.11}, 0.0, MAT_GOTHIC_STONE, nextPartId++, 0.85, 0.25);
            }
        }

        for (int side = -1; side <= 1; side += 2) {
            uint16_t pierId = nextPartId++;
            double px = side * 2.12;
            prim::addBox(mesh, {px, -2.55, zBridge}, {0.62, 3.8, 1.16}, 0.0, MAT_GOTHIC_STONE, pierId, 0.82, 0.15);
            prim::addBox(mesh, {px, -2.55, zBridge + 0.56}, {0.38, 3.6, 0.38}, PI * 0.25, MAT_GOTHIC_STONE, pierId, 0.78, 0.15);

            uint16_t turretId = nextPartId++;
            prim::addBox(mesh, {px, -0.35, zBridge + 0.34}, {0.34, 0.96, 0.34}, 0.0, MAT_GOTHIC_STONE, turretId, 0.86, 0.25);
            prim::addBox(mesh, {px, -0.32, zBridge + 0.52}, {0.07, 0.34, 0.05}, 0.0, MAT_FIRE_WINDOW, nextPartId++, 0.6, 1.0);
            prim::addSpire(mesh, {px, 0.12, zBridge + 0.34}, 0.20, 0.88, 6, MAT_GOTHIC_STONE, turretId, 0.35);
        }

        auto addCloakedFigure = [&](const Vec3& feetPos, double height, double leanX) {
            uint16_t figId = nextPartId++;
            prim::addTube(mesh, 10, 10, MAT_FIGURE, figId, 0.0,
                          [=](double t) { return feetPos + Vec3(leanX * t, height * 0.80 * t, 0.0); },
                          [=](double t) { return lerp(height * 0.22, height * 0.095, std::pow(t, 0.75)); });
            prim::addSpire(mesh, feetPos + Vec3(leanX * 0.85, height * 0.76, 0.0),
                           height * 0.10, height * 0.24, 8, MAT_FIGURE, figId, 0.0);
        };
        addCloakedFigure({-0.20, -0.58, -2.36}, 0.42,  0.03);
        addCloakedFigure({ 0.16, -0.58, -2.42}, 0.39, -0.02);
    }

    // 4. The Citadel of Pandemonium — Cathedral Archway, Rose Oculus & Spires
    {
        auto addGothicTower = [&](const Vec3& basePos, double width, double shaftHeight,
                                  double spireHeight, double yaw, bool hasFieryWindows) {
            uint16_t towerId = nextPartId++;
            double lowerH = shaftHeight * 0.44, upperH = shaftHeight * 0.56;
            prim::addBox(mesh, basePos + Vec3(0, lowerH * 0.5, 0), {width * 1.16, lowerH, width * 1.16}, yaw, MAT_GOTHIC_STONE, towerId, 0.88, 0.1);
            prim::addBox(mesh, basePos + Vec3(0, lowerH + upperH * 0.5, 0), {width * 0.92, upperH, width * 0.92}, yaw, MAT_GOTHIC_STONE, towerId, 0.92, 0.2);
            prim::addBox(mesh, basePos + Vec3(0, lowerH, 0), {width * 1.12, 0.16, width * 1.12}, yaw, MAT_GOTHIC_STONE, towerId, 1.0, 0.25);
            prim::addBox(mesh, basePos + Vec3(0, shaftHeight, 0), {width * 1.04, 0.18, width * 1.04}, yaw, MAT_GOTHIC_STONE, towerId, 1.0, 0.25);

            double cornerOff = width * 0.49;
            for (int cx = -1; cx <= 1; cx += 2) {
                for (int cz = -1; cz <= 1; cz += 2) {
                    Vec3 wOff = rotateY({cx * cornerOff, 0, cz * cornerOff}, yaw);
                    prim::addBox(mesh, basePos + wOff + Vec3(0, shaftHeight * 0.52, 0),
                                 {width * 0.21, shaftHeight * 1.04, width * 0.21}, yaw, MAT_GOTHIC_STONE, towerId, 0.72, 0.25);
                    prim::addSpire(mesh, basePos + wOff + Vec3(0, shaftHeight * 1.03, 0),
                                   width * 0.115, spireHeight * 0.42, 6, MAT_GOTHIC_STONE, towerId, 0.35);
                }
            }

            if (hasFieryWindows) {
                uint16_t winId = nextPartId++;
                Vec3 frontOff = rotateY({0.0, 0.0, width * 0.47}, yaw);
                for (int w = -1; w <= 1; w += 2) {
                    Vec3 sideOff = rotateY({w * width * 0.19, 0.0, 0.0}, yaw);
                    prim::addBox(mesh, basePos + frontOff + sideOff + Vec3(0, lowerH + upperH * 0.54, 0),
                                 {width * 0.11, upperH * 0.50, 0.08}, yaw, MAT_FIRE_WINDOW, winId, 0.38, 1.0);
                }
                prim::addBox(mesh, basePos + frontOff + Vec3(0, lowerH * 0.58, 0.04),
                             {width * 0.14, lowerH * 0.42, 0.08}, yaw, MAT_FIRE_WINDOW, winId, 0.40, 1.0);
            }
            prim::addSpire(mesh, basePos + Vec3(0, shaftHeight, 0), width * 0.46, spireHeight, 8, MAT_GOTHIC_STONE, towerId, 0.4);
        };

        const double zCit = -8.8;
        addPointedGothicArch({0.0, -2.8, zCit}, 2.38, 6.45, 0.42, 0.95, 0.0, MAT_GOTHIC_STONE, nextPartId++, false, 0.56);
        addPointedGothicArch({0.0, -2.8, zCit + 0.18}, 2.02, 5.95, 0.18, 1.15, 0.0, MAT_GOTHIC_STONE, nextPartId++, false, 0.56);

        // Gothic rose-window oculus tracery
        {
            uint16_t oculusId = nextPartId++;
            Vec3 ocCenter(0.0, 1.55, zCit);
            double ocRad = 0.72;
            prim::addTube(mesh, 28, 8, MAT_GOTHIC_STONE, oculusId, 0.3,
                          [=](double t) { return ocCenter + Vec3(ocRad * std::cos(t * TWO_PI), ocRad * std::sin(t * TWO_PI), 0.0); },
                          [](double) { return 0.095; });
            for (int sp = 0; sp < 6; ++sp) {
                double a = sp * PI / 3.0;
                Vec3 dir(std::cos(a), std::sin(a), 0.0);
                prim::addTube(mesh, 4, 5, MAT_GOTHIC_STONE, oculusId, 0.3,
                              [=](double t) { return ocCenter + dir * lerp(-ocRad, ocRad, t); },
                              [](double) { return 0.045; });
            }
        }

        addPointedGothicArch({0.0, -2.8, zCit - 2.1}, 2.25, 6.1, 0.36, 0.78, 0.0, MAT_GOTHIC_STONE, nextPartId++, true, 0.58);
        prim::addSpire(mesh, {0.0, 4.10, zCit}, 0.28, 2.05, 8, MAT_GOTHIC_STONE, nextPartId++, 0.45);

        addGothicTower({-3.05, -3.2, zCit + 0.35}, 1.36, 6.15, 3.05,  0.10, true);
        addGothicTower({ 3.05, -3.2, zCit + 0.35}, 1.36, 6.35, 3.20, -0.10, true);
        addPointedGothicArch({-4.45, -0.3, zCit + 0.45}, 1.25, 2.35, 0.26, 0.52,  0.14, MAT_GOTHIC_STONE, nextPartId++, false, 0.52);
        addPointedGothicArch({ 4.45, -0.3, zCit + 0.45}, 1.25, 2.35, 0.26, 0.52, -0.14, MAT_GOTHIC_STONE, nextPartId++, false, 0.52);

        addGothicTower({-5.05, -2.3, zCit - 0.9}, 1.15, 4.95, 2.65,  0.22, true);
        addGothicTower({ 5.15, -2.1, zCit - 1.1}, 1.18, 5.20, 2.80, -0.20, true);
        addGothicTower({-2.15, -3.6, -13.0}, 1.02, 5.4, 2.6,  0.08, false);
        addGothicTower({ 2.35, -3.6, -13.4}, 1.08, 5.8, 2.8, -0.08, false);
        addGothicTower({ 0.0,  -4.0, -15.2}, 1.30, 6.0, 3.2,  0.0,  false);

        const double spikes[6][5] = {
            {-3.45, -2.2, -5.2, 0.40, 2.9}, { 3.65, -2.0, -5.4, 0.44, 3.1},
            {-4.25,  0.5, -3.6, 0.34, 2.4}, { 4.35,  0.3, -3.8, 0.36, 2.6},
            {-2.45, -3.2, -0.2, 0.30, 1.7}, { 2.65, -3.2,  0.2, 0.32, 1.8}
        };
        for (const auto& sp : spikes) {
            prim::addSpire(mesh, {sp[0], sp[1], sp[2]}, sp[3], sp[4], 5, MAT_BASALT, nextPartId++, 0.1);
        }
    }

    // 5. Heavy Interlocking 3D Iron Chains
    {
        auto addIronChain = [&](const Vec3& pA, const Vec3& pB, double sag, double linkScale) {
            int numLinks = std::max(6, static_cast<int>(std::round((pB - pA).length() / (linkScale * 1.48))));
            auto catenary = [&](double t) -> Vec3 {
                Vec3 p = lerp(pA, pB, t);
                p.y -= sag * 4.0 * t * (1.0 - t);
                return p;
            };
            uint16_t chainId = nextPartId++;
            for (int k = 0; k < numLinks; ++k) {
                double t = (static_cast<double>(k) + 0.5) / numLinks, dt = 0.5 / numLinks;
                Vec3 center = catenary(t);
                Vec3 tang = normalize(catenary(std::min(1.0, t + dt)) - catenary(std::max(0.0, t - dt)));
                Vec3 upRef = (std::abs(tang.y) < 0.9) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
                Vec3 n1 = normalize(cross(tang, upRef));
                Vec3 n2 = normalize(cross(tang, n1));
                Vec3 rAxis = ((k & 1) == 0) ? n1 : n2;
                Vec3 rNorm = ((k & 1) == 0) ? n2 : n1;
                double majorA = linkScale * 0.92, majorB = linkScale * 0.46, tubeR = linkScale * 0.19;
                const int segU = 12, segV = 6, stride = segV + 1;
                uint32_t baseIdx = static_cast<uint32_t>(mesh.vertices.size());
                for (int iu = 0; iu <= segU; ++iu) {
                    double u = TWO_PI * static_cast<double>(iu) / segU;
                    Vec3 ringPt = center + tang * (majorA * std::cos(u)) + rAxis * (majorB * std::sin(u));
                    Vec3 outDir = normalize(tang * (std::cos(u) / majorA) + rAxis * (std::sin(u) / majorB));
                    for (int iv = 0; iv <= segV; ++iv) {
                        double v = TWO_PI * static_cast<double>(iv) / segV;
                        Vec3 radial = outDir * std::cos(v) + rNorm * std::sin(v);
                        mesh.vertices.push_back({ringPt + radial * tubeR, normalize(radial), static_cast<double>(iu) / segU, static_cast<double>(iv) / segV, 0.0});
                    }
                }
                for (int iu = 0; iu < segU; ++iu) {
                    for (int iv = 0; iv < segV; ++iv) {
                        uint32_t a = baseIdx + static_cast<uint32_t>(iu * stride + iv);
                        uint32_t b = baseIdx + static_cast<uint32_t>((iu + 1) * stride + iv);
                        uint32_t c = baseIdx + static_cast<uint32_t>((iu + 1) * stride + (iv + 1));
                        uint32_t d = baseIdx + static_cast<uint32_t>(iu * stride + (iv + 1));
                        mesh.triangles.push_back({a, b, c, MAT_IRON_CHAIN, chainId});
                        mesh.triangles.push_back({a, c, d, MAT_IRON_CHAIN, chainId});
                    }
                }
            }
        };

        addIronChain({-2.55,  2.75,  2.1}, {-2.08,  0.18, -2.0}, 1.05, 0.105);
        addIronChain({ 2.75,  2.90,  2.2}, { 2.10,  0.15, -2.0}, 1.15, 0.105);
        addIronChain({-2.95,  2.05, -8.1}, { 2.95,  2.25, -8.1}, 1.38, 0.120);
        addIronChain({-1.25, -1.65, -2.2}, {-1.42, -3.55, -2.6}, 0.20, 0.080);
        addIronChain({ 1.30, -1.60, -2.2}, { 1.48, -3.45, -2.5}, 0.18, 0.080);
    }

    // 6. Gnarled Petrified Dead Thorn Trees on Foreground Ledges
    {
        std::function<void(const Vec3&, const Vec3&, double, double, int, uint16_t)> addBranch;
        addBranch = [&](const Vec3& start, const Vec3& dir, double len, double radStart, int depth, uint16_t treeId) {
            if (depth <= 0 || len < 0.08) return;
            Vec3 d = normalize(dir);
            Vec3 bend(rng.uniform(-0.35, 0.35), rng.uniform(0.08, 0.45), rng.uniform(-0.2, 0.2));
            auto curve = [=](double t) -> Vec3 {
                return start + d * (len * t) + bend * (len * t * t * 0.55)
                       + Vec3(0.05 * std::sin(t * 7.0), 0.03 * std::cos(t * 6.0), 0.0) * len;
            };
            prim::addTube(mesh, 8, 6, MAT_DEAD_WOOD, treeId, 0.0, curve,
                          [=](double t) { return lerp(radStart, radStart * 0.56, t); });
            Vec3 tip = curve(1.0), tipDir = normalize(curve(1.0) - curve(0.82));
            for (int f = 0; f < 2; ++f) {
                double side = (f == 0) ? 1.0 : -1.0;
                Vec3 forkDir = normalize(tipDir + Vec3(side * rng.uniform(0.35, 0.72), rng.uniform(0.15, 0.55), rng.uniform(-0.28, 0.28)));
                addBranch(tip, forkDir, len * rng.uniform(0.62, 0.78), radStart * 0.56, depth - 1, treeId);
            }
        };
        addBranch({-1.95, -1.68, 2.85}, {0.58, 0.72, -0.25}, 0.85, 0.082, 4, nextPartId++);
        addBranch({ 2.08, -1.58, 2.95}, {-0.55, 0.75, -0.22}, 0.88, 0.084, 4, nextPartId++);
    }

    // 7. Scalloped Bat-Winged Silhouettes Circling Around the Spires & Eclipse
    {
        const int count = 18;
        for (int k = 0; k < count; ++k) {
            double ang = lerp(-1.25, 1.25, static_cast<double>(k) / count) + rng.uniform(-0.12, 0.12);
            double rad = rng.uniform(1.6, 4.4);
            double x = std::sin(ang) * rad;
            double y = rng.uniform(3.2, 5.7) - 0.35 * std::abs(x) * 0.3;
            double z = -5.8 - rng.uniform(0.0, 4.5);
            double span = rng.uniform(0.16, 0.30), flap = rng.uniform(-0.22, 0.34);
            double roll = rng.uniform(-0.25, 0.25), yaw = rng.uniform(-0.45, 0.45);
            uint16_t wid = nextPartId++;
            Vec3 center(x, y, z);
            auto toW = [&](const Vec3& local) -> Vec3 {
                double cr = std::cos(roll), sr = std::sin(roll);
                return center + rotateY({local.x * cr - local.y * sr, local.x * sr + local.y * cr, local.z}, yaw);
            };
            for (int side = -1; side <= 1; side += 2) {
                const int wSegs = 8;
                for (int i = 0; i < wSegs; ++i) {
                    double t0 = static_cast<double>(i) / wSegs, t1 = static_cast<double>(i + 1) / wSegs;
                    auto leading = [&](double t) -> Vec3 {
                        return {side * span * t, span * (0.28 * std::sin(t * PI * 0.85) + flap * t * t), -0.04 * span * t};
                    };
                    auto trailing = [&](double t) -> Vec3 {
                        double ly = leading(t).y - span * (0.20 * (1.0 - 0.65 * t) - 0.07 * std::abs(std::sin(t * PI * 3.0)));
                        return {side * span * t * 0.94, ly, 0.03 * span * t};
                    };
                    Vec3 a = toW(leading(t0)), b = toW(leading(t1)), c = toW(trailing(t1)), d = toW(trailing(t0));
                    Vec3 n = normalize(cross(b - a, c - a));
                    uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
                    mesh.vertices.push_back({a, n, t0, 1, 0});
                    mesh.vertices.push_back({b, n, t1, 1, 0});
                    mesh.vertices.push_back({c, n, t1, 0, 0});
                    mesh.vertices.push_back({d, n, t0, 0, 0});
                    mesh.triangles.push_back({base, base + 1, base + 2, MAT_FIGURE, wid});
                    mesh.triangles.push_back({base, base + 2, base + 3, MAT_FIGURE, wid});
                }
            }
        }
    }

    // 8. Camera, Lighting, Engraving Config, Tempest Sky, Atmosphere & Embers
    scene.camera.mode = CameraMode::LookAt;
    scene.camera.position = {0.0, 1.85, 9.2};
    scene.camera.target = {0.0, 0.25, -6.0};
    scene.camera.up = {0.0, 1.0, 0.0};
    scene.camera.vFovDeg = 46.0;
    scene.camera.nearPlane = 0.45;

    const Vec3 pitLightPos(0.0, -4.6, -6.2);
    const Vec3 bridgePitPos(0.0, -4.2, -1.8);
    const Vec3 eclipseDir = normalize(Vec3(0.05, 0.88, -0.46));

    scene.lights = {
        {LightType::Point,       pitLightPos,  2.15, 0.18, 0.022, 0.4, 1.0},
        {LightType::Point,       bridgePitPos, 1.65, 0.16, 0.042, 0.2, 0.9},
        {LightType::Directional, eclipseDir,   0.25, 0.12, 0.0,   0.0, 0.1}
    };

    scene.engraving.drawBorder = cfg.drawBorder;
    scene.engraving.contourBoundary = 0.0; // Hell uses glowing edge-rim accents inside materials
    scene.engraving.contourOverlap = 0.0;
    scene.engraving.aoRadiusMin = 5.0;
    scene.engraving.aoRadiusMax = 47.0;
    scene.engraving.aoSamples = 18;
    scene.engraving.aoStrength = 0.72;
    scene.engraving.aoScaleWithDepth = true;
    scene.engraving.sCurveStrength = 0.45;
    scene.engraving.toneGamma = 1.06;

    auto infernalColorRamp = [](double t, double heatBias = 0.0) -> Vec3 {
        double g = std::pow(clamp01(t), 1.06);
        double s = g * g * (3.0 - 2.0 * g);
        double curved = clamp01(lerp(g, s, 0.45));
        double h = clamp01(curved + heatBias * 0.12);
        Vec3 c0(0.04, 0.03, 0.05), c1(0.26, 0.06, 0.09), c2(0.72, 0.14, 0.12);
        Vec3 c3(0.94, 0.42, 0.13), c4(0.98, 0.76, 0.28), c5(0.99, 0.95, 0.85);
        if (h < 0.22) return lerp(c0, c1, h / 0.22);
        if (h < 0.46) return lerp(c1, c2, (h - 0.22) / 0.24);
        if (h < 0.70) return lerp(c2, c3, (h - 0.46) / 0.24);
        if (h < 0.88) return lerp(c3, c4, (h - 0.70) / 0.18);
        return lerp(c4, c5, (h - 0.88) / 0.12);
    };

    // Shared infernal lighting helper for materials
    auto evalInfernalLights = [=](const Vec3& wp, const Vec3& N, const Vec3& viewDir) {
        struct LRes { double diffPit1, diffPit2, diffSky, rimLight, spec; };
        Vec3 toP1 = pitLightPos - wp; double d1 = toP1.length(); Vec3 l1 = toP1 / std::max(0.2, d1);
        double a1 = 1.0 / (1.0 + 0.022 * d1 * d1);
        Vec3 toP2 = bridgePitPos - wp; double d2 = toP2.length(); Vec3 l2 = toP2 / std::max(0.2, d2);
        double a2 = 1.0 / (1.0 + 0.042 * d2 * d2);
        double dp1 = clamp01((dot(N, l1) + 0.18) / 1.18) * a1 * 2.15;
        double dp2 = clamp01((dot(N, l2) + 0.16) / 1.16) * a2 * 1.65;
        double dSky = clamp01((dot(N, eclipseDir) + 0.12) / 1.12);
        double fresnel = std::pow(1.0 - clamp01(dot(N, viewDir)), 2.5);
        double rim = fresnel * (0.24 + 0.58 * clamp01(dp1 + dp2) + 0.25 * dSky);
        double sp = std::pow(clamp01(dot(N, normalize(l1 + viewDir))), 24.0) * a1;
        return LRes{dp1, dp2, dSky, rim, sp};
    };

    scene.materials.resize(7);

    scene.materials[MAT_BASALT].name = "basalt_rock";
    scene.materials[MAT_BASALT].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double strata = fbm2D(in.worldPos.x * 1.4, in.worldPos.y * 5.2 + in.worldPos.z * 0.5, 4, 811);
        double cracks = ridgedFbm2D(in.worldPos.x * 2.8 + in.worldPos.z * 1.8, in.worldPos.y * 2.1, 4, 919);
        Vec3 N = normalize(in.normal + Vec3(0.0, 0.24 * strata, 0.16 * (cracks - 0.5)));
        auto L = evalInfernalLights(in.worldPos, N, in.viewDir);
        double fireLit = L.diffPit1 * 0.92 + L.diffPit2 * 0.80;
        double tone = (0.04 + fireLit * 0.62 + L.diffSky * 0.16 + L.rimLight * 0.36 + L.spec * 0.16 +
                       0.14 * strata + 0.13 * (cracks - 0.5)) * lerp(0.22, 1.0, in.ao);
        tone *= lerp(0.55, 1.0, smoothstep(5.0, 9.8, in.depth));
        double heat = clamp01(fireLit * 0.85);
        return SurfaceEvalOutput{tone, infernalColorRamp(tone, heat), heat, false};
    };

    scene.materials[MAT_GOTHIC_STONE].name = "gothic_stone";
    scene.materials[MAT_GOTHIC_STONE].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double courseY = in.worldPos.y * 5.4;
        int row = static_cast<int>(std::floor(courseY));
        double fy = courseY - std::floor(courseY);
        double courseX = (in.worldPos.x + in.worldPos.z * 0.7) * 2.7 + (row & 1) * 0.5;
        double fx = courseX - std::floor(courseX);
        double micro = ((fy < 0.09 || fx < 0.07) ? -0.18 : 0.0) +
                       0.06 * fbm2D(in.worldPos.x * 3.0, in.worldPos.y * 3.0 + in.worldPos.z, 3, 555);
        auto L = evalInfernalLights(in.worldPos, in.normal, in.viewDir);
        double fireLit = L.diffPit1 * 0.88 + L.diffPit2 * 0.72;
        double bridgeBounce = smoothstep(-5.0, -1.5, in.worldPos.z) * 0.14 * clamp01(0.45 + 0.55 * in.normal.z);
        double sideFalloff = lerp(1.0, 0.62, smoothstep(1.4, 5.4, std::abs(in.worldPos.x)));
        double tone = ((0.055 + fireLit * 0.52 + bridgeBounce + L.diffSky * 0.18 + L.rimLight * 0.40) * sideFalloff + micro) * lerp(0.24, 1.0, in.ao);
        if (in.hitBoundary || in.overlapDz > 0.15) {
            tone = std::min(1.0, tone + 0.18 * clamp01(fireLit + L.diffSky + bridgeBounce));
        }
        double heat = clamp01(fireLit * 0.82 + bridgeBounce * 1.4);
        return SurfaceEvalOutput{tone, infernalColorRamp(tone, heat), heat, false};
    };

    scene.materials[MAT_IRON_CHAIN].name = "iron_chain";
    scene.materials[MAT_IRON_CHAIN].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        auto L = evalInfernalLights(in.worldPos, in.normal, in.viewDir);
        double fireLit = L.diffPit1 * 1.15 + L.diffPit2 * 1.25;
        double tone = (0.03 + fireLit * 0.50 + L.rimLight * 0.68 + L.spec * 0.90) * lerp(0.35, 1.0, in.ao);
        double heat = clamp01(fireLit * 0.92);
        return SurfaceEvalOutput{tone, infernalColorRamp(tone, heat), heat, false};
    };

    scene.materials[MAT_DEAD_WOOD].name = "dead_wood";
    scene.materials[MAT_DEAD_WOOD].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        auto L = evalInfernalLights(in.worldPos, in.normal, in.viewDir);
        double fireLit = L.diffPit1 * 0.85 + L.diffPit2 * 1.05;
        double tone = (0.025 + fireLit * 0.24 + L.rimLight * 0.58) * lerp(0.4, 1.0, in.ao);
        double heat = clamp01(fireLit);
        return SurfaceEvalOutput{tone, infernalColorRamp(tone, heat), heat, false};
    };

    scene.materials[MAT_FIGURE].name = "figure";
    scene.materials[MAT_FIGURE].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        auto L = evalInfernalLights(in.worldPos, in.normal, in.viewDir);
        double tone = 0.02 + L.rimLight * 0.32;
        return SurfaceEvalOutput{tone, infernalColorRamp(tone, 0.25), 0.25, false};
    };

    scene.materials[MAT_FIRE_WINDOW].name = "fire_window";
    scene.materials[MAT_FIRE_WINDOW].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double tone = clamp01(0.92 + 0.08 * fbm2D(in.worldPos.x * 6.0, in.worldPos.y * 6.0, 2, 73));
        return SurfaceEvalOutput{tone, infernalColorRamp(tone, 1.0), 1.0, true};
    };

    scene.materials[MAT_LAVA].name = "lava";
    scene.materials[MAT_LAVA].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double warpA = fbm2D(in.worldPos.x * 0.85, in.worldPos.z * 0.65, 3, 211) * 1.25;
        double warpB = fbm2D(in.worldPos.x * 0.85 + 4.1, in.worldPos.z * 0.65 - 2.3, 3, 223) * 1.25;
        double veins = ridgedFbm2D(in.worldPos.x * 1.15 + warpA, in.worldPos.z * 0.85 + warpB, 5, 333);
        double fineVeins = ridgedFbm2D(in.worldPos.x * 2.4 - warpB * 0.6, in.worldPos.z * 1.9 + warpA * 0.6, 3, 349);
        double crust = fbm2D(in.worldPos.x * 1.3 + warpA * 0.5, in.worldPos.z * 1.1, 3, 377);
        double channelGlow = std::exp(-in.worldPos.x * in.worldPos.x / 5.5);
        double magma = smoothstep(0.34, 0.78, veins * 0.78 + fineVeins * 0.28 + 0.14 * channelGlow - 0.18 * crust);
        double fallBoost = (in.extra < 0.95) ? 0.36 : 0.0;
        double tone = clamp01(0.08 + 0.94 * magma + fallBoost);
        return SurfaceEvalOutput{tone, infernalColorRamp(tone, 1.0), 1.0, true};
    };

    // Gustave Doré swirling tempest sky + eclipsed dark sun corona
    scene.skyShader = [=](double nx, double ny, bool /*colorMode*/, bool /*darkBg*/) -> std::pair<double, Vec3> {
        double dx = nx, dy = (ny - 0.56) * 1.25;
        double rSun = std::hypot(dx, dy);
        double angSun = std::atan2(dy, dx);
        double swirlAng = angSun + 2.1 * std::exp(-rSun * 1.45);
        double sx = rSun * std::cos(swirlAng) * 2.4;
        double sy = rSun * std::sin(swirlAng) * 2.4;
        double warpX = fbm2D(nx * 2.2 + 1.3, ny * 2.6 - 0.7, 4, 311);
        double warpY = fbm2D(nx * 2.2 - 2.1, ny * 2.6 + 1.5, 4, 419);
        double cloudA = fbm2D(sx + warpX * 1.15, sy + warpY * 1.15, 5, 523);
        double cloudB = ridgedFbm2D(nx * 3.1 + warpX * 0.8, ny * 3.8 + warpY * 0.8, 4, 617);
        double vaultRings = 0.5 + 0.5 * std::sin(rSun * 14.5 + cloudA * 3.4);
        double stormCloud = clamp01(0.18 + 0.72 * (smoothstep(-0.35, 0.55, cloudA) * 0.55 + cloudB * vaultRings * 0.48));
        double eclipseCore = smoothstep(0.105, 0.128, rSun);
        double coronaRing = std::exp(-std::pow((rSun - 0.142) / 0.036, 2.0)) * 0.98 +
                            std::exp(-std::pow((rSun - 0.16) / 0.17, 2.0)) * 0.38;
        double eclipseRays = (0.5 + 0.5 * std::sin(angSun * 16.0 + cloudA * 2.2)) * std::exp(-rSun * 1.55) * 0.28 * eclipseCore;
        double rPit = std::hypot(nx, (ny + 0.34) * 1.1);
        double pitRays = std::pow(0.5 + 0.5 * std::sin(std::atan2(ny + 0.55, nx) * 11.0 + warpX * 1.4), 2.0);
        double risingGlow = std::exp(-rPit * 1.45) * (0.72 + 0.28 * pitRays) * smoothstep(0.48, -0.35, ny);
        double topDark = smoothstep(0.45, 1.25, std::hypot(nx * 0.85, (ny - 0.22) * 0.88));
        double tone = clamp01((stormCloud * 0.62 + coronaRing + eclipseRays + risingGlow) * eclipseCore * lerp(1.0, 0.54, topDark));
        double heat = clamp01(risingGlow * 1.25 + coronaRing * 0.85);
        return {tone, infernalColorRamp(tone, heat)};
    };

    // Volumetric glowing abyssal chasm mist
    scene.atmosphereShader = [=](double nx, double ny, double depth, const Vec3& wp,
                                 bool exemptFromFog, double tone, const Vec3& color,
                                 double heat, bool colorMode) -> std::pair<double, Vec3> {
        if (exemptFromFog) return {tone, color};
        double fogFactor = smoothstep(7.2, 24.5, depth);
        double pitMistHeight = smoothstep(4.2, -3.6, wp.y);
        double pitMistCenter = std::exp(-wp.x * wp.x / 20.0);
        double mistStrength = clamp01(fogFactor * (0.28 + 0.62 * pitMistHeight * pitMistCenter));
        double mistNoise = 0.84 + 0.32 * fbm2D(nx * 4.2, ny * 4.8 + depth * 0.1, 3, 909);
        double mistTone = clamp01((0.20 + 0.72 * pitMistHeight * pitMistCenter) * mistNoise);
        double mistHeat = clamp01(0.45 + 0.55 * pitMistHeight);
        double outTone = lerp(tone, mistTone, mistStrength);
        double outHeat = lerp(heat, mistHeat, mistStrength);
        Vec3 outCol = colorMode ? infernalColorRamp(outTone, outHeat) : color;
        return {outTone, outCol};
    };

    // Floating incandescent ember sparks
    struct Ember { double nx, ny, rad, intensity; };
    std::vector<Ember> embers;
    {
        Rng erng(777666);
        for (int i = 0; i < 110; ++i) {
            double ex = erng.uniform(-0.85, 0.85) * (0.45 + 0.55 * erng.uniform());
            double ey = erng.uniform(-0.75, 0.88);
            embers.push_back({ex, ey, erng.uniform(0.0014, 0.0042), erng.uniform(0.55, 1.0)});
        }
    }

    scene.overlayShader = [=](double nx, double ny, bool isBg, double depth,
                              double tone, const Vec3& color, bool colorMode) -> std::pair<double, Vec3> {
        if (!isBg && depth <= 6.5) return {tone, color};
        double outTone = tone;
        bool sparked = false;
        for (const auto& em : embers) {
            double d = std::hypot(nx - em.nx, (ny - em.ny) * 1.25);
            if (d < em.rad) {
                outTone = std::max(outTone, clamp01(outTone + (1.0 - d / em.rad) * em.intensity * 0.95));
                sparked = true;
            }
        }
        if (sparked && colorMode) {
            return {outTone, infernalColorRamp(outTone, 1.0)};
        }
        return {outTone, color};
    };

    return scene;
}

} // namespace super_dither::scenes
