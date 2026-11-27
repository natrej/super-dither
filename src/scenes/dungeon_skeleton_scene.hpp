#pragma once

#include "../math3d.hpp"
#include "../mesh_primitives.hpp"
#include "../scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace super_dither::scenes {

struct DungeonConfig {
    uint64_t seed = 13472026;
    bool drawBorder = true;
    bool closeup = false;
};

inline Scene buildDungeonSkeletonScene(const DungeonConfig& cfg = {}) {
    enum MatIdx : uint16_t {
        MAT_BONE = 0,
        MAT_DUNGEON_STONE = 1,
        MAT_FLAGSTONE = 2,
        MAT_WROUGHT_IRON = 3,
        MAT_TORCH_WOOD = 4,
        MAT_TORCH_FLAME = 5,
        MAT_WINDOW_MOON = 6
    };

    Scene scene;
    scene.name = "dungeon";

    Rng rng(cfg.seed);
    uint16_t nextPartId = 1;
    Mesh& mesh = scene.mesh;

    // Helper: anatomical long bone with flared epiphyses/condyles at both ends
    auto addAnatomicalBone = [&](const Vec3& pA, const Vec3& pB,
                                 double midRad, double endFlareA, double endFlareB,
                                 double slightBow, const Vec3& bowDir, uint16_t partId) {
        Vec3 dir = pB - pA;
        double len = dir.length();
        if (len < 1e-5) return;
        Vec3 bDir = normalize(bowDir);
        prim::addTube(
            mesh, 14, 10, MAT_BONE, partId, 0.0,
            [=](double t) -> Vec3 {
                return lerp(pA, pB, t) + bDir * (slightBow * len * std::sin(t * PI));
            },
            [=](double t) -> double {
                double flareA = endFlareA * std::exp(-t * t * 34.0);
                double flareB = endFlareB * std::exp(-(1.0 - t) * (1.0 - t) * 34.0);
                return midRad * (0.90 + 0.10 * std::cos(t * PI * 2.0)) + flareA + flareB;
            });
        // Sculpted joint condyle knobs at ends for unmistakable bony silhouette
        Vec3 tNorm = dir / len;
        Vec3 s1 = normalize(cross(tNorm, (std::abs(tNorm.y) < 0.9) ? Vec3(0, 1, 0) : Vec3(1, 0, 0)));
        Vec3 s2 = normalize(cross(tNorm, s1));
        if (endFlareA > 0.004) {
            double rA = midRad + endFlareA * 0.88;
            prim::addEllipsoid(mesh, pA, s1 * (rA * 1.15), tNorm * (rA * 0.85), s2 * (rA * 0.95), 6, 8, MAT_BONE, partId, 0.0);
        }
        if (endFlareB > 0.004) {
            double rB = midRad + endFlareB * 0.88;
            prim::addEllipsoid(mesh, pB, s1 * (rB * 1.15), tNorm * (rB * 0.85), s2 * (rB * 0.95), 6, 8, MAT_BONE, partId, 0.0);
        }
    };

    // Helper: 3D interlocking iron chain
    auto addIronChain = [&](const Vec3& pA, const Vec3& pB, double sag, double linkScale) {
        int numLinks = std::max(5, static_cast<int>(std::round((pB - pA).length() / (linkScale * 1.48))));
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
            double majorA = linkScale * 0.92, majorB = linkScale * 0.46, tubeR = linkScale * 0.21;
            const int segU = 10, segV = 6, stride = segV + 1;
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
                    mesh.triangles.push_back({a, b, c, MAT_WROUGHT_IRON, chainId});
                    mesh.triangles.push_back({a, c, d, MAT_WROUGHT_IRON, chainId});
                }
            }
        }
    };

    // =========================================================================
    // 1. DARK VAULTED STONE DUNGEON CELL (Flagstones, Walls, Ribbed Gothic Vault, Barred Window, Torch)
    // =========================================================================
    const double floorY = -1.70;
    const double cellHalfW = 2.05;
    const double backWallZ = -3.85;

    // 1a. Flagstone dungeon floor with subtle uneven settling
    {
        uint16_t floorId = nextPartId++;
        prim::addParametricPatch(
            mesh, 40, 32, MAT_FLAGSTONE, floorId, 0.0,
            [=](double u, double v) -> Vec3 {
                double z = lerp(3.8, backWallZ - 0.1, u);
                double x = lerp(-cellHalfW - 0.3, cellHalfW + 0.3, v);
                double bump = 0.025 * fbm2D(x * 1.4, z * 1.4, 3, 101);
                return {x, floorY + bump, z};
            });
    }

    // 1b. Left & Right arched stone dungeon walls curving smoothly into a pointed Gothic barrel vault!
    {
        auto evalVaultProfile = [=](double t, double side) -> Vec2 {
            // t in [0, 0.55]: vertical stone wall from floorY to springY=1.25
            // t in [0.55, 1.0]: pointed Gothic vault arching inward to crown (0, 3.25)
            const double springY = 1.25;
            const double crownY = 3.28;
            if (t <= 0.55) {
                double f = t / 0.55;
                return {side * cellHalfW, lerp(floorY, springY, f)};
            }
            double f = (t - 0.55) / 0.45;
            double c = cellHalfW * 0.45;
            double R = cellHalfW + c;
            double aMax = std::acos(c / R);
            double ang = f * aMax;
            double x = side * (R * std::cos(ang) - c);
            double y = springY + (crownY - springY) * (std::sin(ang) / std::sin(aMax));
            return {x, y};
        };

        for (int side = -1; side <= 1; side += 2) {
            uint16_t wallId = nextPartId++;
            uint32_t seed = (side < 0) ? 211 : 223;
            prim::addParametricPatch(
                mesh, 48, 36, MAT_DUNGEON_STONE, wallId, 0.0,
                [=](double u, double v) -> Vec3 {
                    double z = lerp(3.8, backWallZ - 0.05, u);
                    Vec2 prof = evalVaultProfile(v, side);
                    double rough = 0.055 * fbm2D(z * 1.5, prof.y * 1.8, 3, seed);
                    return {prof.x - side * rough, prof.y, z};
                },
                false, (side > 0));
        }

        // Heavy protruding Gothic stone vault ribs & wall pilasters spaced along the corridor
        const double ribZs[4] = {1.15, -0.55, -2.25, -3.70};
        for (double rz : ribZs) {
            uint16_t ribId = nextPartId++;
            for (int side = -1; side <= 1; side += 2) {
                prim::addTube(
                    mesh, 28, 8, MAT_DUNGEON_STONE, ribId, 0.2,
                    [=](double t) -> Vec3 {
                        Vec2 p = evalVaultProfile(t, side);
                        return {p.x - side * 0.08, p.y - 0.04, rz};
                    },
                    [](double t) { return (t < 0.55) ? 0.16 : 0.13; });
            }
        }
    }

    // 1c. Back dungeon stone wall with a deeply recessed HIGH ARCHED BARRED MOONLIT WINDOW!
    {
        const double winCx = -0.68;
        const double winBotY = 1.26;
        const double winTopY = 2.34;
        const double winHalfW = 0.40;
        uint16_t backId = nextPartId++;

        // Solid back wall segments surrounding the window opening
        prim::addBox(mesh, {0.0, -0.22, backWallZ - 0.25}, {4.4, 2.98, 0.50}, 0.0, MAT_DUNGEON_STONE, backId);
        prim::addBox(mesh, {0.0,  2.95, backWallZ - 0.25}, {4.4, 1.24, 0.50}, 0.0, MAT_DUNGEON_STONE, backId);
        prim::addBox(mesh, {-1.68, 1.80, backWallZ - 0.25}, {1.20, 1.12, 0.50}, 0.0, MAT_DUNGEON_STONE, backId);
        prim::addBox(mesh, { 0.96, 1.80, backWallZ - 0.25}, {2.48, 1.12, 0.50}, 0.0, MAT_DUNGEON_STONE, backId);

        // Recessed stone window sill & Gothic arched stone lintel hood
        prim::addBox(mesh, {winCx, winBotY - 0.04, backWallZ - 0.22}, {winHalfW * 2.20, 0.11, 0.56}, 0.0, MAT_DUNGEON_STONE, nextPartId++);
        prim::addTube(mesh, 18, 8, MAT_DUNGEON_STONE, nextPartId++, 0.1,
                      [=](double t) {
                          double a = t * PI;
                          return Vec3(winCx + (winHalfW + 0.05) * std::cos(a),
                                      winTopY - 0.24 + 0.34 * std::sin(a),
                                      backWallZ - 0.10);
                      },
                      [](double) { return 0.10; });

        // Glowing pale moonlit night backing recessed deep behind the iron bars
        prim::addBox(mesh, {winCx, 0.5 * (winBotY + winTopY), backWallZ - 0.54},
                     {winHalfW * 2.05, (winTopY - winBotY) * 1.02, 0.04}, 0.0, MAT_WINDOW_MOON, nextPartId++);

        // Heavy wrought-iron prison window bars (5 vertical + 2 horizontal crossbars)
        uint16_t barId = nextPartId++;
        for (int b = -2; b <= 2; ++b) {
            double bx = winCx + b * (winHalfW * 0.39);
            prim::addTube(mesh, 4, 8, MAT_WROUGHT_IRON, barId, 0.0,
                          [=](double t) { return Vec3(bx, lerp(winBotY, winTopY, t), backWallZ - 0.24); },
                          [](double) { return 0.025; });
        }
        for (int h = 0; h < 2; ++h) {
            double by = lerp(winBotY + 0.34, winTopY - 0.34, static_cast<double>(h));
            prim::addTube(mesh, 4, 8, MAT_WROUGHT_IRON, barId, 0.0,
                          [=](double t) { return Vec3(lerp(winCx - winHalfW, winCx + winHalfW, t), by, backWallZ - 0.24); },
                          [](double) { return 0.021; });
        }
    }

    // 1d. Wall-mounted Iron Torch Sconce & Blazing Pitch Torch (right dungeon wall)
    const Vec3 torchFlamePos(1.56, 0.80, -1.32);
    {
        uint16_t sconceId = nextPartId++;
        prim::addBox(mesh, {1.94, 0.24, -1.32}, {0.08, 0.42, 0.18}, 0.0, MAT_WROUGHT_IRON, sconceId);
        prim::addTube(mesh, 6, 8, MAT_WROUGHT_IRON, sconceId, 0.0,
                      [](double t) { return lerp(Vec3(1.92, 0.18, -1.32), Vec3(1.66, 0.44, -1.32), t); },
                      [](double) { return 0.026; });
        prim::addTube(mesh, 14, 6, MAT_WROUGHT_IRON, sconceId, 0.0,
                      [](double t) {
                          double a = t * TWO_PI;
                          return Vec3(1.64 + 0.09 * std::cos(a), 0.50, -1.32 + 0.09 * std::sin(a));
                      },
                      [](double) { return 0.016; });
        prim::addTube(mesh, 8, 8, MAT_TORCH_WOOD, nextPartId++, 0.0,
                      [](double t) { return lerp(Vec3(1.76, 0.10, -1.32), Vec3(1.58, 0.70, -1.32), t); },
                      [](double t) { return lerp(0.032, 0.068, t); });
        uint16_t flameId = nextPartId++;
        prim::addParametricPatch(
            mesh, 18, 16, MAT_TORCH_FLAME, flameId, 1.0,
            [=](double u, double v) -> Vec3 {
                double phi = v * TWO_PI;
                double rad = 0.102 * std::sin(u * PI * 0.92) * std::pow(1.0 - u, 0.55);
                double swayX = -0.045 * std::sin(u * PI * 1.4) + 0.018 * std::sin(phi * 3.0 + u * 6.0);
                double swayZ = 0.025 * std::cos(u * PI * 1.8);
                return {
                    torchFlamePos.x + swayX + rad * std::cos(phi),
                    torchFlamePos.y - 0.12 + u * 0.45,
                    torchFlamePos.z + swayZ + rad * std::sin(phi)
                };
            });
    }

    // 1e. Iron Wall Anchor Ring on left stone wall
    const Vec3 wallRingPos(-1.82, 0.58, -1.25);
    {
        uint16_t ringId = nextPartId++;
        prim::addBox(mesh, {-1.94, 0.60, -1.25}, {0.12, 0.24, 0.24}, 0.0, MAT_WROUGHT_IRON, ringId);
        prim::addTube(mesh, 18, 8, MAT_WROUGHT_IRON, ringId, 0.0,
                      [=](double t) {
                          double a = t * TWO_PI;
                          return wallRingPos + Vec3(0.06 * std::sin(a), -0.06 + 0.11 * std::cos(a), 0.11 * std::sin(a));
                      },
                      [](double) { return 0.024; });
    }

    // =========================================================================
    // 2. SCULPTED 3D ANATOMICAL SKELETON PRISONER
    // =========================================================================
    const Vec3 skelOrigin(-0.08, floorY, -1.05);
    const double skelYaw = 0.18;

    auto toSkel = [&](const Vec3& p) -> Vec3 {
        return skelOrigin + rotateY(p, skelYaw);
    };

    // 2a. Hyper-Sculpted Anatomical Skull (Deep Rimmed Orbits, Piriform Nose + Septum,
    //     Zygomatic Arches, Alveolar Maxilla, 28 Chiseled Teeth, Screaming Hinged Mandible, Sutures & Bone Relief)
    {
        const Vec3 skullCenterLocal(0.02, 2.38, 0.11);
        const double headTiltX = cfg.closeup ? -0.13 : 0.18;  // chin slightly raised in heroic roaring closeup
        const double headYawY  = cfg.closeup ? -0.48 : -0.20; // fierce 3/4 view turned left in closeup
        const double headRollZ = cfg.closeup ?  0.04 : -0.10;
        const double jawOpen   = cfg.closeup ?  0.35 : 0.15;  // fierce anatomically balanced roaring open jaw!

        auto toSkull = [&](const Vec3& lp) -> Vec3 {
            Vec3 p = rotateX(lp, headTiltX);
            p = rotateY(p, headYawY);
            p = rotateZ(p, headRollZ);
            return toSkel(skullCenterLocal + p);
        };

        // Helper: individually chiseled 3D anatomical tooth crown (rounded prism with convex labial enamel face!)
        auto addSculptedTooth = [&](const Vec3& basePos, const Vec3& outDir, const Vec3& sideDir, const Vec3& downDir,
                                    double halfW, double crownH, double halfD, uint16_t partId) {
            const int nu = 7, nv = 10;
            const int cols = nv + 1, rows = nu + 1;
            const uint32_t baseIdx = static_cast<uint32_t>(mesh.vertices.size());
            std::vector<Vec3> pts(static_cast<size_t>(rows * cols));

            for (int iu = 0; iu <= nu; ++iu) {
                double u = static_cast<double>(iu) / nu; // 0 = gum root, 1 = biting incisal edge
                // Slight bulge in mid-crown, chisel taper toward biting edge
                double wProfile = (0.76 + 0.28 * std::sin(u * PI * 0.85)) * (1.0 - 0.14 * std::pow(u, 3.0));
                double dProfile = (0.85 + 0.22 * std::sin(u * PI * 0.65)) * (1.0 - 0.62 * std::pow(u, 2.2));
                double yOff = u * crownH;
                double tipCap = (iu == nu) ? 0.18 : 1.0;

                for (int iv = 0; iv <= nv; ++iv) {
                    double v = static_cast<double>(iv) / nv;
                    double ang = v * TWO_PI;
                    double ca = std::cos(ang), sa = std::sin(ang);
                    // Superellipse cross-section for flat-chiseled labial face & crisp mesial/distal corners
                    double sgnC = (ca >= 0.0) ? 1.0 : -1.0;
                    double sgnS = (sa >= 0.0) ? 1.0 : -1.0;
                    double sx = sgnS * std::pow(std::abs(sa), 0.72) * halfW * wProfile * tipCap;
                    double sz = sgnC * std::pow(std::abs(ca), 0.72) * halfD * dProfile * tipCap;
                    // Subtle vertical enamel fluting on front face
                    double enamelCurve = (ca > 0.0) ? (0.0022 * std::sin(u * PI)) : 0.0;
                    Vec3 lp = basePos + downDir * yOff + sideDir * sx + outDir * (sz + enamelCurve);
                    pts[static_cast<size_t>(iu * cols + iv)] = toSkull(lp);
                }
            }
            std::vector<Vec3> norms(pts.size(), Vec3(0, 0, 0));
            for (int iu = 0; iu < nu; ++iu) {
                for (int iv = 0; iv < nv; ++iv) {
                    size_t a = static_cast<size_t>(iu * cols + iv);
                    size_t b = static_cast<size_t>((iu + 1) * cols + iv);
                    size_t c = static_cast<size_t>((iu + 1) * cols + (iv + 1));
                    size_t d = static_cast<size_t>(iu * cols + (iv + 1));
                    Vec3 n1 = cross(pts[b] - pts[a], pts[c] - pts[a]);
                    Vec3 n2 = cross(pts[c] - pts[a], pts[d] - pts[a]);
                    norms[a] += n1 + n2;
                    norms[b] += n1;
                    norms[c] += n1 + n2;
                    norms[d] += n2;
                }
            }
            for (size_t i = 0; i < pts.size(); ++i) {
                // Darken the gum root seam slightly so each tooth separates sharply!
                double rootShade = (i < static_cast<size_t>(cols * 2)) ? 0.25 : 0.0;
                mesh.vertices.push_back({pts[i], normalize(norms[i]), 0.0, 0.0, rootShade});
            }
            for (int iu = 0; iu < nu; ++iu) {
                for (int iv = 0; iv < nv; ++iv) {
                    uint32_t a = baseIdx + static_cast<uint32_t>(iu * cols + iv);
                    uint32_t b = baseIdx + static_cast<uint32_t>((iu + 1) * cols + iv);
                    uint32_t c = baseIdx + static_cast<uint32_t>((iu + 1) * cols + (iv + 1));
                    uint32_t d = baseIdx + static_cast<uint32_t>(iu * cols + (iv + 1));
                    mesh.triangles.push_back({a, b, c, MAT_BONE, partId});
                    mesh.triangles.push_back({a, c, d, MAT_BONE, partId});
                }
            }
        };

        // 1) High-Resolution Sculpted Cranium & Upper Facial Skeleton
        {
            uint16_t craniumId = nextPartId++;
            const int nu = 116, nv = 136;
            const int cols = nv + 1, rows = nu + 1;
            const uint32_t baseIdx = static_cast<uint32_t>(mesh.vertices.size());

            std::vector<Vec3> pts(static_cast<size_t>(rows * cols));
            std::vector<double> cavity(static_cast<size_t>(rows * cols), 0.0);

            for (int iu = 0; iu <= nu; ++iu) {
                double u = static_cast<double>(iu) / nu;
                double theta = u * PI * 0.91;
                double st = std::sin(theta), ct = std::cos(theta);

                for (int iv = 0; iv <= nv; ++iv) {
                    double v = static_cast<double>(iv) / nv;
                    double phi = (v - 0.5) * TWO_PI; // phi = 0 is straight front (+Z)
                    double sp = std::sin(phi), cp = std::cos(phi);
                    double aphi = std::abs(phi);

                    // Authentic elongated human neurocranium (full dome forehead, wider parietal bosses, longer occiput)
                    double rx = 0.200, ry = 0.228, rz = 0.250;

                    double faceMask = smoothstep(-0.05, 0.65, cp);
                    double lowerMask = smoothstep(0.48, 0.88, u);
                    // Parietal boss widening behind the temples
                    double parietalBoss = std::exp(-std::pow((aphi - 1.48) / 0.58, 2.0) - std::pow((u - 0.36) / 0.19, 2.0)) * 0.082;
                    // Concave temporal fossa behind the eyes
                    double templePinch = std::exp(-std::pow((aphi - 1.02) / 0.28, 2.0)) *
                                         smoothstep(0.30, 0.56, u) * smoothstep(0.84, 0.54, u);
                    // Crisp raised superior temporal line ridge bounding top of temporal fossa
                    double tempLine = std::exp(-std::pow((u - (0.33 + 0.09 * smoothstep(0.48, 1.35, aphi))) / 0.028, 2.0)) *
                                      smoothstep(0.45, 0.75, aphi) * smoothstep(1.65, 1.15, aphi) * 0.032;

                    double r = 1.0 + parietalBoss - 0.18 * templePinch + tempLine;
                    // Taper lower back occiput cleanly into skull base while keeping front face & maxilla full & solid!
                    r *= 1.0 - 0.30 * lowerMask * (1.0 - 0.68 * faceMask);

                    // Fierce overhanging supraorbital brow ridge arching over each orbit with glabella dip
                    double browArch = 0.442 - 0.020 * std::exp(-std::pow((aphi - 0.28) / 0.16, 2.0)) + 0.014 * std::exp(-phi * phi * 28.0);
                    double brow = std::exp(-std::pow((u - browArch) / 0.040, 2.0)) *
                                  std::exp(-std::pow(phi / 0.62, 2.0)) * 0.135;

                    // Deep cavernous squarish-trapezoidal eye sockets (superellipse p=3.2, set cleanly inside brow!)
                    auto evalOrbitDist = [](double uVal, double phiVal, double signX) -> double {
                        double dphi = phiVal - signX * 0.285;
                        double du = uVal - (0.548 + 0.028 * signX * dphi);
                        double rxO = 0.172;
                        double ryO = 0.068;
                        return std::pow(std::pow(std::abs(du / ryO), 3.2) + std::pow(std::abs(dphi / rxO), 3.2), 1.0 / 3.2);
                    };
                    double dEyeL = evalOrbitDist(u, phi,  1.0);
                    double dEyeR = evalOrbitDist(u, phi, -1.0);
                    double dEyeMin = std::min(dEyeL, dEyeR);
                    double eyeMask = clamp01(smoothstep(1.06, 0.66, dEyeL) + smoothstep(1.06, 0.66, dEyeR));
                    // Raised bony orbital rim framing each dark cavity!
                    double orbitRim = std::exp(-std::pow((dEyeMin - 1.12) / 0.16, 2.0)) * 0.052 * faceMask;

                    // Prominent pinched bony nasal bridge & glabellar root
                    double nasalBridge = std::exp(-std::pow((u - 0.548) / 0.055, 2.0) - std::pow(phi / 0.072, 2.0)) * 0.125;

                    // Sharp inverted-pear piriform nasal cavity with raised bottom anterior nasal spine!
                    double noseW = lerp(0.042, 0.114, smoothstep(0.60, 0.72, u));
                    double dNose = std::pow(std::pow(std::abs((u - 0.668) / 0.065), 2.6) + std::pow(std::abs(phi / noseW), 2.6), 1.0 / 2.6);
                    double noseMask = smoothstep(1.04, 0.54, dNose);
                    double noseRim = std::exp(-std::pow((dNose - 1.10) / 0.15, 2.0)) * 0.038 * smoothstep(0.56, 0.64, u);
                    double nasalSpine = std::exp(-std::pow((u - 0.735) / 0.018, 2.0) - std::pow(phi / 0.032, 2.0)) * 0.062;

                    // Prominent sculpted malar cheekbones & smooth organic infraorbital cheek plane!
                    double cheekL = std::exp(-std::pow((u - 0.642) / 0.062, 2.0) - std::pow((phi - 0.48) / 0.24, 2.0));
                    double cheekR = std::exp(-std::pow((u - 0.642) / 0.062, 2.0) - std::pow((phi + 0.48) / 0.24, 2.0));
                    double cheeks = (cheekL + cheekR) * 0.185;

                    double submalarL = std::exp(-std::pow((u - 0.755) / 0.050, 2.0) - std::pow((phi - 0.52) / 0.16, 2.0));
                    double submalarR = std::exp(-std::pow((u - 0.755) / 0.050, 2.0) - std::pow((phi + 0.52) / 0.16, 2.0));
                    double submalarHollow = -(submalarL + submalarR) * 0.048;

                    // Broad solid horseshoe maxilla flowing cleanly from cheeks right down into alveolar tooth roots!
                    double maxillaEnv = std::exp(-std::pow((u - 0.785) / 0.088, 2.0)) *
                                        std::exp(-std::pow(phi / 0.56, 2.0));
                    double rootFlutes = 0.012 * std::cos(phi * 28.0) * smoothstep(0.73, 0.80, u) * smoothstep(0.89, 0.83, u) * std::exp(-std::pow(phi / 0.46, 2.0));
                    double maxilla = maxillaEnv * 0.195 + rootFlutes;

                    // Osteological surface realism: jagged cranial sutures, weathered bone cracks & porous pitting!
                    double coronalSuture = std::exp(-std::pow((u - (0.31 + 0.015 * fbm2D(phi * 14.0, 2.0, 3, 512))) / 0.012, 2.0)) *
                                           smoothstep(0.20, 0.55, aphi) * smoothstep(1.65, 1.25, aphi);
                    double squamSuture = std::exp(-std::pow((u - (0.50 + 0.04 * std::sin(aphi * 3.0) + 0.014 * fbm2D(phi * 12.0, 7.0, 3, 523))) / 0.011, 2.0)) *
                                         smoothstep(0.85, 1.15, aphi) * smoothstep(2.10, 1.75, aphi);
                    double crackField = std::pow(clamp01(ridgedFbm2D(phi * 6.5, u * 8.5, 4, 677)), 3.2);
                    double bonePits = 0.008 * fbm2D(phi * 9.0, u * 11.0, 4, 661) + 0.006 * fbm2D(phi * 22.0, u * 26.0, 3, 701);
                    double sutureCarve = -0.024 * (coronalSuture + squamSuture) - 0.016 * crackField * smoothstep(0.32, 0.72, aphi);

                    double recess = -0.44 * eyeMask - 0.36 * noseMask;

                    double rTot = r + brow + orbitRim + cheeks + submalarHollow + nasalBridge + noseRim + nasalSpine + maxilla + recess + bonePits + sutureCarve;
                    double x = rx * st * sp * rTot;
                    double y = ry * ct * (1.0 + 0.02 * bonePits);
                    double z = rz * st * cp * rTot;
                    // Smooth cranial base & maxillary palate floor above upper teeth (no hard phi cliff!)
                    if (u > 0.76) {
                        double baseFloor = lerp(-0.135, -0.154, faceMask);
                        y = std::max(y, baseFloor);
                    }

                    size_t idx = static_cast<size_t>(iu * cols + iv);
                    pts[idx] = toSkull({x, y, z});
                    // Deep pitch-black socket & nasal interior + darkened suture fissures
                    double fissureDark = clamp01((coronalSuture + squamSuture) * 0.55 + crackField * 0.30 * smoothstep(0.35, 0.80, aphi));
                    cavity[idx] = clamp01(std::max({eyeMask * 1.25, noseMask * 1.25, fissureDark * 0.45}));
                }
            }

            std::vector<Vec3> norms(pts.size(), Vec3(0, 0, 0));
            for (int iu = 0; iu < nu; ++iu) {
                for (int iv = 0; iv < nv; ++iv) {
                    size_t a = static_cast<size_t>(iu * cols + iv);
                    size_t b = static_cast<size_t>((iu + 1) * cols + iv);
                    size_t c = static_cast<size_t>((iu + 1) * cols + (iv + 1));
                    size_t d = static_cast<size_t>(iu * cols + (iv + 1));
                    Vec3 n1 = cross(pts[b] - pts[a], pts[c] - pts[a]);
                    Vec3 n2 = cross(pts[c] - pts[a], pts[d] - pts[a]);
                    norms[a] += n1 + n2;
                    norms[b] += n1;
                    norms[c] += n1 + n2;
                    norms[d] += n2;
                }
            }
            for (size_t i = 0; i < pts.size(); ++i) {
                mesh.vertices.push_back({pts[i], normalize(norms[i]), 0.0, 0.0, cavity[i]});
            }
            for (int iu = 0; iu < nu; ++iu) {
                for (int iv = 0; iv < nv; ++iv) {
                    uint32_t a = baseIdx + static_cast<uint32_t>(iu * cols + iv);
                    uint32_t b = baseIdx + static_cast<uint32_t>((iu + 1) * cols + iv);
                    uint32_t c = baseIdx + static_cast<uint32_t>((iu + 1) * cols + (iv + 1));
                    uint32_t d = baseIdx + static_cast<uint32_t>(iu * cols + (iv + 1));
                    mesh.triangles.push_back({a, b, c, MAT_BONE, craniumId});
                    mesh.triangles.push_back({a, c, d, MAT_BONE, craniumId});
                }
            }
        }

        // 2) Internal vertical bony Nasal Septum blade inside the piriform aperture
        {
            uint16_t septId = nextPartId++;
            prim::addBox(mesh, toSkull({0.0, -0.078, 0.160}), {0.008, 0.068, 0.055}, 0.0, MAT_BONE, septId);
        }

        // 3) Sculpted 3D Zygomatic Arch Bridges (true undercut gap between cheek & temple!)
        for (int side = -1; side <= 1; side += 2) {
            uint16_t zygId = nextPartId++;
            prim::addTube(
                mesh, 14, 8, MAT_BONE, zygId, 0.0,
                [&](double t) -> Vec3 {
                    double lx = side * (lerp(0.132, 0.172, std::sin(t * PI * 0.72 + 0.15)));
                    double ly = lerp(-0.072, -0.052, t) + 0.010 * std::sin(t * PI);
                    double lz = lerp(0.145, -0.025, t);
                    return toSkull({lx, ly, lz});
                },
                [](double t) { return lerp(0.022, 0.015, t); });
        }

        // 4) Deep pitch-black recessed oral throat cavern behind the open jaws
        prim::addEllipsoid(mesh, toSkull({0.0, -0.195, 0.055}),
                           Vec3(0.095, 0, 0), Vec3(0, 0.092, 0), Vec3(0, 0, 0.095),
                           8, 10, MAT_BONE, nextPartId++, 1.0);

        // 5) 12 Individually Chiseled Upper Teeth seated cleanly along Parabolic Maxillary Dental Arch
        {
            uint16_t upTeethId = nextPartId++;
            for (int i = 0; i < 12; ++i) {
                double k = (static_cast<double>(i) - 5.5); // -5.5 .. +5.5
                double ang = k * 0.155;
                double archRx = 0.090;
                double archRz = 0.108;
                double tx = archRx * std::sin(ang);
                double tz = 0.092 + archRz * std::cos(ang);
                double ty = -0.146 + 0.014 * std::pow(std::abs(k) / 5.5, 1.6);

                Vec3 outD = normalize(Vec3(std::sin(ang) / archRx, 0.0, std::cos(ang) / archRz));
                Vec3 downD = normalize(Vec3(0.0, -1.0, 0.14 * std::cos(ang)));
                Vec3 sideD = normalize(cross(downD, outD));

                double ak = std::abs(k);
                double halfW  = (ak < 1.0) ? 0.0112 : (ak < 2.0) ? 0.0094 : (ak < 3.0) ? 0.0100 : 0.0106;
                double crownH = (ak < 1.0) ? 0.034  : (ak < 2.0) ? 0.030  : (ak < 3.0) ? 0.036  : lerp(0.028, 0.019, (ak - 3.0) / 2.5);
                double halfD  = (ak < 3.0) ? 0.0092 : 0.0125;
                addSculptedTooth({tx, ty, tz}, outD, sideD, downD, halfW, crownH, halfD, upTeethId);
            }
        }

        // 6) Sculpted Hinged Screaming Anatomical Mandible (Ramus + Gonial Angle + Squared Chin + 14 Lower Teeth!)
        {
            const Vec3 tmjPivot(0.0, -0.068, -0.016);
            auto toMandible = [&](const Vec3& mp) -> Vec3 {
                return toSkull(tmjPivot + rotateX(mp - tmjPivot, jawOpen));
            };

            uint16_t jawId = nextPartId++;

            // 6a. Sculpted Mandibular Body & Broad Squared Chin (mental protuberance)
            {
                const int nu = 36, nv = 16;
                const int cols = nv + 1, rows = nu + 1;
                const uint32_t baseIdx = static_cast<uint32_t>(mesh.vertices.size());
                std::vector<Vec3> pts(static_cast<size_t>(rows * cols));

                for (int iu = 0; iu <= nu; ++iu) {
                    double t = static_cast<double>(iu) / nu; // 0 = left gonial angle, 0.5 = chin center, 1 = right gonial angle
                    double s = -1.0 + 2.0 * t;               // -1 .. +1
                    double as = std::abs(s);
                    double ang = s * PI * 0.55;

                    // Squared chin flattening in front, sweeping back to gonial angles
                    double chinSq = 0.012 * std::exp(-std::pow(as / 0.24, 2.0));
                    double cx = 0.128 * std::sin(ang);
                    double cz = 0.002 + 0.194 * std::cos(ang) + chinSq;
                    double cy = lerp(-0.232, -0.186, std::pow(as, 1.8));

                    // Tangent & local frame around mandibular arch
                    Vec3 outDir = normalize(Vec3(std::sin(ang), 0.0, std::cos(ang)));
                    Vec3 upDir(0.0, 1.0, 0.0);

                    // Taller at the chin symphysis, sturdy through body
                    double halfH = lerp(0.044, 0.032, as);
                    double halfT = lerp(0.024, 0.017, as);

                    for (int iv = 0; iv <= nv; ++iv) {
                        double v = static_cast<double>(iv) / nv;
                        double phi = v * TWO_PI;
                        double cp = std::cos(phi), sp = std::sin(phi);
                        // Chin mental protuberance flares outward at bottom-front of chin!
                        double chinFlare = (sp < 0.0 && cp > 0.0) ? (0.014 * std::exp(-std::pow(as / 0.25, 2.0)) * (-sp) * cp) : 0.0;
                        double boneRough = 0.0038 * fbm2D(s * 10.0, phi * 4.0, 3, 811);
                        Vec3 mp = Vec3(cx, cy, cz)
                                  + outDir * (cp * halfT + chinFlare + boneRough)
                                  + upDir * (sp * halfH);
                        pts[static_cast<size_t>(iu * cols + iv)] = toMandible(mp);
                    }
                }
                std::vector<Vec3> norms(pts.size(), Vec3(0, 0, 0));
                for (int iu = 0; iu < nu; ++iu) {
                    for (int iv = 0; iv < nv; ++iv) {
                        size_t a = static_cast<size_t>(iu * cols + iv);
                        size_t b = static_cast<size_t>((iu + 1) * cols + iv);
                        size_t c = static_cast<size_t>((iu + 1) * cols + (iv + 1));
                        size_t d = static_cast<size_t>(iu * cols + (iv + 1));
                        Vec3 n1 = cross(pts[b] - pts[a], pts[c] - pts[a]);
                        Vec3 n2 = cross(pts[c] - pts[a], pts[d] - pts[a]);
                        norms[a] += n1 + n2;
                        norms[b] += n1;
                        norms[c] += n1 + n2;
                        norms[d] += n2;
                    }
                }
                for (size_t i = 0; i < pts.size(); ++i) {
                    mesh.vertices.push_back({pts[i], normalize(norms[i]), 0.0, 0.0, 0.0});
                }
                for (int iu = 0; iu < nu; ++iu) {
                    for (int iv = 0; iv < nv; ++iv) {
                        uint32_t a = baseIdx + static_cast<uint32_t>(iu * cols + iv);
                        uint32_t b = baseIdx + static_cast<uint32_t>((iu + 1) * cols + iv);
                        uint32_t c = baseIdx + static_cast<uint32_t>((iu + 1) * cols + (iv + 1));
                        uint32_t d = baseIdx + static_cast<uint32_t>(iu * cols + (iv + 1));
                        mesh.triangles.push_back({a, b, c, MAT_BONE, jawId});
                        mesh.triangles.push_back({a, c, d, MAT_BONE, jawId});
                    }
                }
            }

            // 6b. Broad Flat Ascending Rami (connecting gonial angles cleanly up to TMJ condyle & coronoid process!)
            for (int side = -1; side <= 1; side += 2) {
                const int nu = 12, nv = 12;
                const int cols = nv + 1, rows = nu + 1;
                const uint32_t baseIdx = static_cast<uint32_t>(mesh.vertices.size());
                std::vector<Vec3> pts(static_cast<size_t>(rows * cols));
                for (int iu = 0; iu <= nu; ++iu) {
                    double t = static_cast<double>(iu) / nu; // 0 = gonial angle, 1 = TMJ condyle
                    double rx = side * lerp(0.128, 0.144, t);
                    double ry = lerp(-0.194, -0.068, t);
                    double rz = lerp(-0.008, -0.018, t);
                    double halfW = lerp(0.036, 0.026, t); // broad front-to-back flat ramus plate!
                    double halfT = 0.012;
                    for (int iv = 0; iv <= nv; ++iv) {
                        double phi = TWO_PI * static_cast<double>(iv) / nv;
                        Vec3 mp(rx + halfT * std::cos(phi), ry, rz + halfW * std::sin(phi));
                        pts[static_cast<size_t>(iu * cols + iv)] = toMandible(mp);
                    }
                }
                std::vector<Vec3> norms(pts.size(), Vec3(0, 0, 0));
                for (int iu = 0; iu < nu; ++iu) {
                    for (int iv = 0; iv < nv; ++iv) {
                        size_t a = static_cast<size_t>(iu * cols + iv);
                        size_t b = static_cast<size_t>((iu + 1) * cols + iv);
                        size_t c = static_cast<size_t>((iu + 1) * cols + (iv + 1));
                        size_t d = static_cast<size_t>(iu * cols + (iv + 1));
                        Vec3 n1 = cross(pts[b] - pts[a], pts[c] - pts[a]);
                        Vec3 n2 = cross(pts[c] - pts[a], pts[d] - pts[a]);
                        norms[a] += n1 + n2;
                        norms[b] += n1;
                        norms[c] += n1 + n2;
                        norms[d] += n2;
                    }
                }
                for (size_t i = 0; i < pts.size(); ++i) {
                    mesh.vertices.push_back({pts[i], normalize(norms[i]), 0.0, 0.0, 0.0});
                }
                for (int iu = 0; iu < nu; ++iu) {
                    for (int iv = 0; iv < nv; ++iv) {
                        uint32_t a = baseIdx + static_cast<uint32_t>(iu * cols + iv);
                        uint32_t b = baseIdx + static_cast<uint32_t>((iu + 1) * cols + iv);
                        uint32_t c = baseIdx + static_cast<uint32_t>((iu + 1) * cols + (iv + 1));
                        uint32_t d = baseIdx + static_cast<uint32_t>(iu * cols + (iv + 1));
                        mesh.triangles.push_back({a, b, c, MAT_BONE, jawId});
                        mesh.triangles.push_back({a, c, d, MAT_BONE, jawId});
                    }
                }
            }

            // 6c. 14 Individually Chiseled Lower Teeth seated cleanly on the roaring mandible!
            uint16_t loTeethId = nextPartId++;
            for (int i = 0; i < 14; ++i) {
                double k = (static_cast<double>(i) - 6.5);
                double ang = k * 0.162;
                double archRx = 0.088;
                double archRz = 0.104;
                double tx = archRx * std::sin(ang);
                double tz = 0.086 + archRz * std::cos(ang);
                double ty = -0.194 + 0.012 * std::pow(std::abs(k) / 6.5, 1.7);

                Vec3 mp(tx, ty, tz);
                Vec3 outM = normalize(Vec3(std::sin(ang) / archRx, 0.0, std::cos(ang) / archRz));
                Vec3 upM  = normalize(Vec3(0.0, 1.0, 0.10 * std::cos(ang)));
                Vec3 sideM = normalize(cross(outM, upM));

                // Transform into rotated mandible space inside skull space
                Vec3 pRot   = tmjPivot + rotateX(mp - tmjPivot, jawOpen);
                Vec3 outRot = rotateX(outM, jawOpen);
                Vec3 upRot  = rotateX(upM, jawOpen);
                Vec3 sideRot = rotateX(sideM, jawOpen);

                double ak = std::abs(k);
                double halfW  = (ak < 2.0) ? 0.0086 : (ak < 3.0) ? 0.0098 : 0.0108;
                double crownH = (ak < 2.0) ? 0.030  : (ak < 3.0) ? 0.035  : lerp(0.028, 0.022, (ak - 3.0) / 3.5);
                double halfD  = (ak < 3.0) ? 0.0088 : 0.0125;
                addSculptedTooth(pRot, outRot, sideRot, upRot, halfW, crownH, halfD, loTeethId);
            }
        }
    }

    // 2b. Articulated Spine
    auto spinePos = [](double t) -> Vec3 {
        double y = lerp(1.18, 2.16, t);
        double z = -0.05 - 0.08 * std::sin(t * PI * 1.15) + 0.09 * smoothstep(0.75, 1.0, t);
        double x = 0.015 * std::sin(t * PI);
        return {x, y, z};
    };
    {
        uint16_t spineId = nextPartId++;
        const int numVerts = 19;
        for (int i = 0; i < numVerts; ++i) {
            double t = static_cast<double>(i) / (numVerts - 1);
            Vec3 p = toSkel(spinePos(t));
            double r = lerp(0.056, 0.036, t);
            prim::addEllipsoid(mesh, p,
                               Vec3(r * 1.12, 0, 0), Vec3(0, 0.028, 0), Vec3(0, 0, r * 0.95),
                               6, 10, MAT_BONE, spineId, 0.0);
            prim::addEllipsoid(mesh, toSkel(spinePos(t) + Vec3(0.0, -0.01, -r * 1.1)),
                               Vec3(0.016, 0, 0), Vec3(0, 0.022, 0), Vec3(0, 0, 0.032),
                               5, 6, MAT_BONE, spineId, 0.0);
        }
    }

    // 2c. Sculpted Ribcage, Sternum, Clavicles & Scapulae
    {
        uint16_t sternId = nextPartId++;
        prim::addTube(
            mesh, 12, 8, MAT_BONE, sternId, 0.0,
            [&](double t) { return toSkel({0.0, lerp(1.56, 1.97, t), lerp(0.145, 0.115, t)}); },
            [](double t) { return lerp(0.024, 0.044, std::pow(t, 1.3)); });

        const int ribPairs = 10;
        for (int r = 0; r < ribPairs; ++r) {
            double f = static_cast<double>(r) / (ribPairs - 1);
            double spineT = lerp(0.84, 0.30, f);
            Vec3 backStart = spinePos(spineT);
            double ribWidth = lerp(0.19, 0.295, std::sin(f * PI * 0.82 + 0.18));
            double ribDepth = lerp(0.16, 0.24, std::sin(f * PI * 0.80 + 0.22));
            double frontDrop = lerp(0.06, 0.14, f);
            double frontOpen = (r < 6) ? 0.025 : lerp(0.05, 0.18, (r - 5) / 4.0);

            for (int side = -1; side <= 1; side += 2) {
                uint16_t ribId = nextPartId++;
                prim::addTube(
                    mesh, 18, 7, MAT_BONE, ribId, 0.0,
                    [=](double t) -> Vec3 {
                        double ang = t * PI;
                        double lx = side * (frontOpen * t + ribWidth * std::sin(ang));
                        double lz = backStart.z + ribDepth * (0.5 - 0.5 * std::cos(ang));
                        double ly = backStart.y - frontDrop * std::pow(t, 1.15)
                                    + ((r >= 6) ? 0.05 * std::pow(std::max(0.0, t - 0.65) / 0.35, 2.0) : 0.0);
                        return toSkel({lx, ly, lz});
                    },
                    [](double t) { return lerp(0.015, 0.019, std::sin(t * PI)); });
            }
        }

        for (int side = -1; side <= 1; side += 2) {
            uint16_t clavId = nextPartId++;
            prim::addTube(
                mesh, 12, 8, MAT_BONE, clavId, 0.0,
                [=](double t) -> Vec3 {
                    double x = side * lerp(0.03, 0.34, t);
                    double y = lerp(1.98, 2.02, t) + 0.02 * std::sin(t * PI);
                    double z = lerp(0.11, -0.02, t) + 0.035 * std::sin(t * TWO_PI * 0.6);
                    return toSkel({x, y, z});
                },
                [](double t) { return 0.018 + 0.010 * std::exp(-t * t * 18.0) + 0.010 * std::exp(-(1.0 - t) * (1.0 - t) * 18.0); });

            prim::addEllipsoid(mesh, toSkel({side * 0.22, 1.84, -0.14}),
                               Vec3(0.085, 0, 0), Vec3(0, 0.145, 0), Vec3(0, 0, 0.026),
                               7, 8, MAT_BONE, nextPartId++, 0.0);
        }
    }

    // 2d. Anatomically Sculpted Pelvis (Sacrum, Rounded Iliac Crests, Wing Blades, Ischial Loops & Hip Sockets!)
    {
        uint16_t pelvId = nextPartId++;
        // Triangular sacrum tailbone wedge
        prim::addEllipsoid(mesh, toSkel({0.0, 1.11, -0.06}),
                           Vec3(0.078, 0, 0), Vec3(0, 0.115, 0), Vec3(0, 0, 0.044),
                           8, 10, MAT_BONE, pelvId, 0.0);
        // Pubic symphysis arch
        prim::addTube(mesh, 14, 8, MAT_BONE, pelvId, 0.0,
                      [&](double t) {
                          double s = -1.0 + 2.0 * t;
                          return toSkel({s * 0.17, 0.94 + 0.07 * s * s, 0.08 - 0.07 * s * s});
                      },
                      [](double) { return 0.024; });

        for (int side = -1; side <= 1; side += 2) {
            // Thick sculpted S-curved Iliac Crest Rim arching gracefully from sacrum to front hip spine!
            prim::addTube(
                mesh, 16, 8, MAT_BONE, pelvId, 0.0,
                [=](double t) -> Vec3 {
                    double x = side * lerp(0.06, 0.23, std::sin(t * PI * 0.72 + 0.22));
                    double y = lerp(1.16, 1.24, std::sin(t * PI * 0.85)) - 0.12 * t * t;
                    double z = lerp(-0.08, 0.10, t);
                    return toSkel({x, y, z});
                },
                [](double t) { return lerp(0.026, 0.032, std::sin(t * PI)); });

            // Sculpted rounded Iliac Wing Fossa connecting crest to hip socket
            prim::addEllipsoid(mesh, toSkel({side * 0.155, 1.11, 0.00}),
                               rotateY(Vec3(0.095, 0, 0), side * 0.45),
                               Vec3(0, 0.105, 0),
                               rotateY(Vec3(0, 0, 0.038), side * 0.45),
                               10, 12, MAT_BONE, pelvId, 0.0);

            // Lower Ischial Ring Loop forming authentic pelvic obturator opening!
            prim::addTube(
                mesh, 14, 7, MAT_BONE, pelvId, 0.0,
                [=](double t) -> Vec3 {
                    double a = t * TWO_PI;
                    return toSkel({side * (0.11 + 0.055 * std::cos(a)),
                                   0.96 + 0.055 * std::sin(a),
                                   0.02 + 0.035 * std::cos(a)});
                },
                [](double) { return 0.018; });

            // Acetabulum hip socket cup
            prim::addEllipsoid(mesh, toSkel({side * 0.175, 0.99, 0.01}),
                               {0.048, 0, 0}, {0, 0.048, 0}, {0, 0, 0.048},
                               7, 8, MAT_BONE, pelvId, 0.0);
        }
    }

    // 2e. Articulated Skeletal Legs, Kneecaps & Feet
    {
        Vec3 hipL = toSkel({-0.17, 0.99,  0.01});
        Vec3 kneeL = toSkel({-0.22, 0.52,  0.14});
        Vec3 ankleL = toSkel({-0.24, 0.06,  0.08});

        Vec3 hipR = toSkel({ 0.17, 0.99,  0.00});
        Vec3 kneeR = toSkel({ 0.24, 0.52,  0.05});
        Vec3 ankleR = toSkel({ 0.28, 0.06, -0.06});

        addAnatomicalBone(hipL, kneeL, 0.032, 0.024, 0.026, 0.03, {0, 0, 1}, nextPartId++);
        addAnatomicalBone(hipR, kneeR, 0.032, 0.024, 0.026, 0.03, {0, 0, 1}, nextPartId++);

        prim::addEllipsoid(mesh, kneeL + Vec3(0, 0.01, 0.048), {0.036, 0, 0}, {0, 0.042, 0}, {0, 0, 0.020}, 6, 8, MAT_BONE, nextPartId++, 0.0);
        prim::addEllipsoid(mesh, kneeR + Vec3(0, 0.01, 0.048), {0.036, 0, 0}, {0, 0.042, 0}, {0, 0, 0.020}, 6, 8, MAT_BONE, nextPartId++, 0.0);

        addAnatomicalBone(kneeL, ankleL, 0.025, 0.020, 0.016, -0.015, {0, 0, 1}, nextPartId++);
        addAnatomicalBone(kneeL + Vec3(-0.042, -0.02, -0.01), ankleL + Vec3(-0.032, 0.0, -0.01), 0.011, 0.008, 0.008, 0.0, {1, 0, 0}, nextPartId++);

        addAnatomicalBone(kneeR, ankleR, 0.025, 0.020, 0.016, -0.015, {0, 0, 1}, nextPartId++);
        addAnatomicalBone(kneeR + Vec3( 0.042, -0.02, -0.01), ankleR + Vec3( 0.032, 0.0, -0.01), 0.011, 0.008, 0.008, 0.0, {1, 0, 0}, nextPartId++);

        auto addSkeletalFoot = [&](const Vec3& ankle, double yawFoot) {
            uint16_t footId = nextPartId++;
            prim::addEllipsoid(mesh, ankle + Vec3(0, -0.03, -0.02), {0.042, 0, 0}, {0, 0.032, 0}, {0, 0, 0.055}, 6, 8, MAT_BONE, footId, 0.0);
            for (int toe = -2; toe <= 2; ++toe) {
                Vec3 dir = rotateY(normalize(Vec3(toe * 0.16, -0.14, 1.0)), yawFoot);
                double len = 0.165 - std::abs(toe) * 0.014;
                addAnatomicalBone(ankle + Vec3(0, -0.035, 0.02), ankle + Vec3(0, -0.035, 0.02) + dir * len,
                                  0.009, 0.004, 0.005, 0.0, {0, 1, 0}, footId);
            }
        };
        addSkeletalFoot(ankleL, -0.18);
        addSkeletalFoot(ankleR,  0.32);
    }

    // 2f. Articulated Skeletal Arms, Shackle Chain & Gleaming Rusted Broadsword
    {
        Vec3 shL = toSkel({-0.34, 1.98, -0.02});
        Vec3 elL = toSkel({-0.66, 1.66,  0.04});
        Vec3 wrL = toSkel({-0.95, 1.80,  0.10});

        addAnatomicalBone(shL, elL, 0.024, 0.022, 0.018, 0.015, {0, 0, 1}, nextPartId++);
        addAnatomicalBone(elL + Vec3(0,  0.018, 0), wrL + Vec3(0,  0.016, 0.01), 0.014, 0.008, 0.010,  0.025, {0, 1, 0}, nextPartId++);
        addAnatomicalBone(elL + Vec3(0, -0.018, 0), wrL + Vec3(0, -0.016, -0.01), 0.013, 0.009, 0.008, -0.025, {0, 1, 0}, nextPartId++);

        {
            uint16_t cuffId = nextPartId++;
            Vec3 axis = normalize(wrL - elL);
            Vec3 n1 = normalize(cross(axis, Vec3(0, 1, 0)));
            Vec3 n2 = normalize(cross(axis, n1));
            prim::addTube(mesh, 16, 8, MAT_WROUGHT_IRON, cuffId, 0.0,
                          [=](double t) {
                              double a = t * TWO_PI;
                              return wrL - axis * 0.03 + (n1 * std::cos(a) + n2 * std::sin(a)) * 0.056;
                          },
                          [](double) { return 0.022; });
            addIronChain(wallRingPos + Vec3(0.05, -0.10, 0.0), wrL - axis * 0.03, 0.34, 0.052);
        }

        {
            uint16_t handId = nextPartId++;
            Vec3 hDir = normalize(wrL - elL);
            for (int f = -2; f <= 2; ++f) {
                Vec3 fDir = normalize(hDir + Vec3(-0.15, f * 0.32 - 0.15, 0.25 + 0.1 * std::abs(f)));
                double l1 = 0.085 - std::abs(f) * 0.008;
                Vec3 kn = wrL + fDir * l1;
                Vec3 tip = kn + normalize(fDir + Vec3(0.25, -0.35, 0.45)) * (l1 * 0.85);
                addAnatomicalBone(wrL, kn, 0.0075, 0.003, 0.004, 0.0, {0, 1, 0}, handId);
                addAnatomicalBone(kn, tip, 0.006, 0.003, 0.003, 0.0, {0, 1, 0}, handId);
            }
        }

        Vec3 shR = toSkel({ 0.34, 1.98, -0.02});
        Vec3 elR = toSkel({ 0.58, 1.56,  0.04});
        Vec3 wrR = toSkel({ 0.52, 1.24,  0.24});

        addAnatomicalBone(shR, elR, 0.024, 0.022, 0.018, 0.015, {0, 0, 1}, nextPartId++);
        addAnatomicalBone(elR + Vec3( 0.016, 0, 0), wrR + Vec3( 0.014, 0,  0.01), 0.014, 0.008, 0.010,  0.025, {1, 0, 0}, nextPartId++);
        addAnatomicalBone(elR + Vec3(-0.016, 0, 0), wrR + Vec3(-0.014, 0, -0.01), 0.013, 0.009, 0.008, -0.025, {1, 0, 0}, nextPartId++);

        {
            uint16_t handId = nextPartId++;
            for (int f = 0; f < 4; ++f) {
                double fy = -0.045 + f * 0.028;
                Vec3 kn = wrR + Vec3(0.035, fy, 0.035);
                Vec3 tip = wrR + Vec3(-0.025, fy - 0.008, 0.045);
                addAnatomicalBone(wrR + Vec3(0.01, fy, -0.01), kn, 0.0075, 0.003, 0.003, 0.0, {0, 1, 0}, handId);
                addAnatomicalBone(kn, tip, 0.0065, 0.003, 0.003, 0.0, {0, 1, 0}, handId);
            }
        }

        // Ancient iron broadsword planted cleanly on the flagstones, with steel specular bevel
        {
            uint16_t swordId = nextPartId++;
            Vec3 gripCenter = wrR + Vec3(0.0, 0.0, 0.015);
            Vec3 tipPos(gripCenter.x + 0.08, floorY + 0.02, gripCenter.z + 0.06);
            Vec3 swAxis = normalize(gripCenter - tipPos);
            Vec3 swSide = normalize(cross(swAxis, Vec3(0, 0, 1)));
            Vec3 swNorm = normalize(cross(swSide, swAxis));

            prim::addEllipsoid(mesh, gripCenter + swAxis * 0.14, swSide * 0.042, swAxis * 0.048, swNorm * 0.036, 6, 8, MAT_WROUGHT_IRON, swordId, 0.4);
            prim::addTube(mesh, 6, 8, MAT_WROUGHT_IRON, swordId, 0.2,
                          [=](double t) { return gripCenter + swAxis * lerp(-0.10, 0.12, t); },
                          [](double) { return 0.020; });
            Vec3 guardPos = gripCenter - swAxis * 0.11;
            prim::addTube(mesh, 10, 6, MAT_WROUGHT_IRON, swordId, 0.4,
                          [=](double t) {
                              double s = -1.0 + 2.0 * t;
                              return guardPos + swSide * (s * 0.22) - swAxis * (0.025 * s * s);
                          },
                          [](double t) { return lerp(0.018, 0.026, std::sin(t * PI)); });
            // Diamond-section steel blade (extra=0.65 gives crisp metallic bevel glint in torchlight!)
            prim::addParametricPatch(
                mesh, 18, 4, MAT_WROUGHT_IRON, swordId, 0.65,
                [=](double u, double v) -> Vec3 {
                    Vec3 c = lerp(guardPos, tipPos, u);
                    double halfW = lerp(0.054, 0.004, std::pow(u, 1.3));
                    double halfT = lerp(0.018, 0.002, u);
                    double ang = v * TWO_PI;
                    return c + swSide * (halfW * std::cos(ang)) + swNorm * (halfT * std::sin(ang));
                });
        }
    }

    // 2g. Loose bones & hanging dungeon chain tucked cleanly inside the cell floor
    {
        uint16_t debrisId = nextPartId++;
        addAnatomicalBone({-1.15, floorY + 0.03, -1.65}, {-0.62, floorY + 0.03, -1.40}, 0.022, 0.017, 0.015, 0.02, {0, 0, 1}, debrisId);
        addAnatomicalBone({ 0.85, floorY + 0.03, -1.95}, { 1.32, floorY + 0.03, -1.55}, 0.020, 0.015, 0.014, 0.02, {0, 0, 1}, debrisId);
        addIronChain({1.85, 1.65, -2.55}, {1.62, 0.15, -2.40}, 0.15, 0.048);

        // In close-up bust mode, add a heavy forged-iron dungeon prisoner collar & hanging chain links on the cervical spine!
        if (cfg.closeup) {
            uint16_t collarId = nextPartId++;
            prim::addTube(
                mesh, 22, 8, MAT_WROUGHT_IRON, collarId, 0.35,
                [&](double t) -> Vec3 {
                    double a = t * TWO_PI;
                    return toSkel({0.088 * std::cos(a), 2.04 - 0.015 * std::sin(a), 0.02 + 0.082 * std::sin(a)});
                },
                [](double) { return 0.018; });
            addIronChain(toSkel({-0.08, 2.02, 0.04}), toSkel({-0.46, 1.72, -0.18}), 0.10, 0.042);
        }
    }

    // =========================================================================
    // 3. CAMERA, MOODY DARK DUNGEON CHIAROSCURO LIGHTING & MATERIALS
    // =========================================================================
    scene.camera.mode = CameraMode::LookAt;
    if (cfg.closeup) {
        // Monumental 3/4 dark-dungeon bust framing: roaring sculpted skull + jaw + cervical spine + clavicles + iron chain
        scene.camera.position = {-0.04, 0.56, 0.36};
        scene.camera.target   = {-0.09, 0.54, -0.945};
        scene.camera.up       = {0.0, 1.0, 0.0};
        scene.camera.vFovDeg  = 34.0;
        scene.camera.nearPlane = 0.20;
    } else {
        scene.camera.position = {0.0, 0.42, 4.15};
        scene.camera.target   = {-0.04, 0.28, -1.60};
        scene.camera.up       = {0.0, 1.0, 0.0};
        scene.camera.vFovDeg  = 46.0;
        scene.camera.nearPlane = 0.35;
    }

    const Vec3 torchLightPos = cfg.closeup ? Vec3(-0.74, 1.12, 0.88) : (torchFlamePos + Vec3(-0.08, 0.08, 0.12));
    const Vec3 windowLightPos = cfg.closeup ? Vec3(0.95, 0.85, -1.65) : Vec3(-0.68, 1.85, -3.55);
    const Vec3 moonRimDir = cfg.closeup ? normalize(Vec3(0.75, 0.35, -0.55)) : normalize(Vec3(-0.55, 0.72, -0.42));

    scene.lights = {
        {LightType::Point,       torchLightPos,  3.10, 0.18, 0.16, 0.55, 1.0},
        {LightType::Point,       windowLightPos, 1.25, 0.20, 0.12, 0.15, 0.0},
        {LightType::Directional, moonRimDir,     0.18, 0.15, 0.0,  0.0,  0.0}
    };

    scene.engraving.drawBorder = cfg.drawBorder;
    scene.engraving.contourBoundary = 0.0;
    scene.engraving.contourOverlap = 0.0;
    scene.engraving.aoRadiusMin = cfg.closeup ? 4.0 : 5.0;
    scene.engraving.aoRadiusMax = cfg.closeup ? 52.0 : 44.0;
    scene.engraving.aoSamples = 18;
    scene.engraving.aoStrength = cfg.closeup ? 0.86 : 0.82;
    scene.engraving.aoScaleWithDepth = true;
    scene.engraving.sCurveStrength = cfg.closeup ? 0.56 : 0.48;
    scene.engraving.toneGamma = cfg.closeup ? 1.14 : 1.12;

    auto dungeonColorRamp = [](double t, double warmth = 0.5) -> Vec3 {
        double g = std::pow(clamp01(t), 1.12);
        double s = g * g * (3.0 - 2.0 * g);
        double c = clamp01(lerp(g, s, 0.48));
        Vec3 c0(0.03, 0.025, 0.04);
        Vec3 c1 = lerp(Vec3(0.11, 0.12, 0.19), Vec3(0.28, 0.07, 0.07), warmth);
        Vec3 c2 = lerp(Vec3(0.36, 0.42, 0.54), Vec3(0.72, 0.20, 0.12), warmth);
        Vec3 c3 = lerp(Vec3(0.72, 0.78, 0.86), Vec3(0.94, 0.54, 0.19), warmth);
        Vec3 c4(0.98, 0.94, 0.84);
        if (c < 0.24) return lerp(c0, c1, c / 0.24);
        if (c < 0.52) return lerp(c1, c2, (c - 0.24) / 0.28);
        if (c < 0.80) return lerp(c2, c3, (c - 0.52) / 0.28);
        return lerp(c3, c4, (c - 0.80) / 0.20);
    };

    const bool isCloseup = cfg.closeup;
    auto evalDungeonLights = [=](const Vec3& wp, const Vec3& N, const Vec3& viewDir) {
        struct DL { double torchDiff, torchSpec, moonDiff, rim; };
        Vec3 toT = torchLightPos - wp;
        double dT = toT.length();
        Vec3 lT = toT / std::max(0.15, dT);

        if (isCloseup) {
            // Fierce Marathon front-left chiaroscuro key: illuminates forehead, brow, nose, both cheekbones,
            // maxilla, teeth & chin cleanly while plunging the right temple & back skull into dark void!
            double attT = 1.0 / (1.0 + 0.10 * dT * dT);
            double ndl = dot(N, lT);
            double tDiff = std::pow(clamp01((ndl + 0.14) / 1.14), 1.08) * attT * 1.32;
            double tSpec = std::pow(clamp01(dot(N, normalize(lT + viewDir))), 24.0) * attT * 0.32;
            // Subtle grazing rim strictly on fractured dark right temple
            double mDiff = std::pow(clamp01(dot(N, moonRimDir)), 3.2) * 0.18;
            double fresnel = std::pow(1.0 - clamp01(dot(N, viewDir)), 3.2);
            double rim = fresnel * (0.03 + 0.34 * clamp01(tDiff) + 0.12 * mDiff);
            return DL{tDiff, tSpec, mDiff, rim};
        }

        // Tighter chiaroscuro torch falloff so the dungeon feels truly dark & brooding!
        double attT = 1.0 / (1.0 + 0.42 * dT * dT);
        double tDiff = clamp01((dot(N, lT) + 0.18) / 1.18) * attT * 2.95;
        double tSpec = std::pow(clamp01(dot(N, normalize(lT + viewDir))), 22.0) * attT * 1.65;

        Vec3 toW = windowLightPos - wp;
        double dW = toW.length();
        Vec3 lW = toW / std::max(0.2, dW);
        double attW = 1.0 / (1.0 + 0.20 * dW * dW);
        double mDiff = clamp01((dot(N, lW) + 0.16) / 1.16) * attW * 1.05
                       + clamp01((dot(N, moonRimDir) + 0.10) / 1.10) * 0.16;

        double fresnel = std::pow(1.0 - clamp01(dot(N, viewDir)), 2.5);
        double rim = fresnel * (0.14 + 0.58 * clamp01(tDiff) + 0.45 * clamp01(mDiff));
        return DL{tDiff, tSpec, mDiff, rim};
    };

    scene.materials.resize(7);

    // Aged Ivory Skeleton Bone — deep hollow pitch-black orbits, porous weathered micro-relief & sculpted chiaroscuro!
    scene.materials[MAT_BONE].name = "skeleton_bone";
    scene.materials[MAT_BONE].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double socketDark = clamp01(in.extra);
        if (socketDark > 0.62) {
            // Deep hollow eye orbits, piriform nasal cavity & roaring oral abyss -> true pitch black!
            double voidTone = lerp(0.035, 0.001, smoothstep(0.62, 0.90, socketDark));
            return SurfaceEvalOutput{voidTone, Vec3(0.01, 0.008, 0.012), 0.0, false};
        }
        // Fine osteological pitting & weathered bone micro-normal perturbation
        double pore1 = fbm2D(in.worldPos.x * 26.0 + in.worldPos.z * 18.0, in.worldPos.y * 28.0, 4, 733);
        double crack = std::pow(clamp01(ridgedFbm2D(in.worldPos.x * 16.0 + in.worldPos.z * 14.0, in.worldPos.y * 18.0, 3, 757)), 2.6);
        Vec3 Np = normalize(in.normal + Vec3(0.08 * pore1, 0.09 * crack - 0.05 * pore1, 0.07 * pore1));

        auto L = evalDungeonLights(in.worldPos, isCloseup ? Np : in.normal, in.viewDir);
        double tone = 0.0;
        if (isCloseup) {
            // Heroic focus on the skull; gracefully darken clavicles & ribs at bottom edge into brooding dungeon shadow
            double torsoFade = lerp(0.46, 1.0, smoothstep(0.10, 0.38, in.worldPos.y));
            double lit = 0.014 + L.torchDiff * 0.96 + L.moonDiff * 0.45 + L.torchSpec * 0.28 + L.rim * 0.36;
            // Cracked crimson-on-black bone fissures pop subtly on the dark shadowed side of the skull
            double shadowSide = 1.0 - clamp01(L.torchDiff * 1.4);
            double microTex = 0.045 * pore1 + (0.05 + 0.17 * shadowSide) * crack;
            tone = clamp01((lit + microTex) * torsoFade * lerp(0.08, 1.06, in.ao) * (1.0 - 0.96 * socketDark));
        } else {
            double pore = 0.042 * pore1;
            double lit = 0.11 + L.torchDiff * 0.96 + L.moonDiff * 0.62 + L.torchSpec * 0.28 + L.rim * 0.56;
            tone = clamp01((lit + pore) * lerp(0.16, 1.08, in.ao) * (1.0 - 0.92 * socketDark));
            if (in.overlapDz > 0.04) {
                tone = clamp01(tone + 0.12);
            }
        }
        double warmth = clamp01(L.torchDiff / (L.torchDiff + L.moonDiff + 0.15));
        Vec3 col = lerp(Vec3(0.04, 0.03, 0.05), Vec3(0.98, 0.94, 0.84), tone);
        col = lerp(col, dungeonColorRamp(tone, warmth), 0.38);
        return SurfaceEvalOutput{tone, col, warmth, false};
    };

    // Moody Dark Rough-Hewn Ashlar Dungeon Stone Walls & Vaults
    scene.materials[MAT_DUNGEON_STONE].name = "dungeon_stone";
    scene.materials[MAT_DUNGEON_STONE].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double cy = in.worldPos.y * 3.2;
        int row = static_cast<int>(std::floor(cy));
        double fy = cy - std::floor(cy);
        double cx = (in.worldPos.x + in.worldPos.z) * 1.85 + (row & 1) * 0.5;
        double fx = cx - std::floor(cx);
        double mortar = (fy < 0.085 || fx < 0.065) ? -0.22 : 0.0;
        double grain = 0.08 * fbm2D(in.worldPos.x * 4.0 + in.worldPos.z * 4.0, in.worldPos.y * 4.0, 4, 809);
        Vec3 N = normalize(in.normal + Vec3(0.0, 0.15 * grain, 0.12 * grain));

        auto L = evalDungeonLights(in.worldPos, N, in.viewDir);
        double tone = 0.0;
        if (isCloseup) {
            // Keep background dungeon stonework plunged in deep brooding obsidian-black shadow!
            double lit = 0.002 + L.torchDiff * 0.07 + L.moonDiff * 0.03;
            tone = clamp01((lit + mortar * 0.22 + grain * 0.26) * lerp(0.08, 0.78, in.ao));
        } else {
            double lit = 0.012 + L.torchDiff * 0.34 + L.moonDiff * 0.20 + L.rim * 0.12;
            tone = clamp01((lit + mortar * 0.48 + grain * 0.55) * lerp(0.18, 1.0, in.ao));
        }
        double warmth = clamp01(L.torchDiff / (L.torchDiff + L.moonDiff + 0.15));
        return SurfaceEvalOutput{tone, dungeonColorRamp(tone, warmth), warmth, false};
    };

    // Dark Damp Dungeon Flagstone Floor
    scene.materials[MAT_FLAGSTONE].name = "dungeon_flagstone";
    scene.materials[MAT_FLAGSTONE].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double fx = in.worldPos.x * 1.45 - std::floor(in.worldPos.x * 1.45);
        double fz = in.worldPos.z * 1.45 - std::floor(in.worldPos.z * 1.45);
        double mortar = (fx < 0.065 || fz < 0.065) ? -0.16 : 0.0;
        double grime = 0.07 * fbm2D(in.worldPos.x * 3.5, in.worldPos.z * 3.5, 4, 887);
        auto L = evalDungeonLights(in.worldPos, in.normal, in.viewDir);
        double underSkel = std::exp(-std::hypot(in.worldPos.x + 0.08, in.worldPos.z + 1.05) * 1.85);
        double lit = (0.012 + L.torchDiff * 0.30 + L.moonDiff * 0.20 + L.torchSpec * 0.16) * (1.0 - 0.58 * underSkel);
        if (isCloseup) lit *= 0.18;
        double tone = clamp01((lit + mortar * 0.45 + grime * 0.45) * lerp(0.20, 1.0, in.ao));
        double warmth = clamp01(L.torchDiff / (L.torchDiff + L.moonDiff + 0.15));
        return SurfaceEvalOutput{tone, dungeonColorRamp(tone, warmth), warmth, false};
    };

    // Forged Wrought Iron & Gleaming Broadsword Steel
    scene.materials[MAT_WROUGHT_IRON].name = "wrought_iron";
    scene.materials[MAT_WROUGHT_IRON].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        auto L = evalDungeonLights(in.worldPos, in.normal, in.viewDir);
        double steelBoost = in.extra; // 0.65 on broadsword blade bevels!
        double bladeEdge = (steelBoost > 0.5) ? (0.30 * std::pow(clamp01(std::abs(in.normal.x) * 0.7 + std::abs(in.normal.z) * 0.5), 1.4)) : 0.0;
        double lit = 0.025 + L.torchDiff * (0.34 + 0.45 * steelBoost) + L.moonDiff * (0.22 + 0.32 * steelBoost)
                     + L.torchSpec * (0.95 + 1.15 * steelBoost) + L.rim * (0.55 + 0.45 * steelBoost) + bladeEdge;
        double tone = clamp01(lit * lerp(0.32, 1.0, in.ao));
        double warmth = clamp01(L.torchDiff / (L.torchDiff + L.moonDiff + 0.15));
        return SurfaceEvalOutput{tone, dungeonColorRamp(tone, warmth), warmth, false};
    };

    // Charred Torch Wood
    scene.materials[MAT_TORCH_WOOD].name = "torch_wood";
    scene.materials[MAT_TORCH_WOOD].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        auto L = evalDungeonLights(in.worldPos, in.normal, in.viewDir);
        double tone = clamp01((0.04 + L.torchDiff * 0.45 + L.rim * 0.25) * lerp(0.3, 1.0, in.ao));
        return SurfaceEvalOutput{tone, dungeonColorRamp(tone, 0.9), 0.9, false};
    };

    // Blazing Torch Flame
    scene.materials[MAT_TORCH_FLAME].name = "torch_flame";
    scene.materials[MAT_TORCH_FLAME].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double core = smoothstep(0.98, 0.12, in.u);
        double tone = clamp01(0.78 + 0.24 * core);
        return SurfaceEvalOutput{tone, dungeonColorRamp(tone, 1.0), 1.0, true};
    };

    // Pale Moonlit Night Visible Through the High Barred Window
    scene.materials[MAT_WINDOW_MOON].name = "window_moon";
    scene.materials[MAT_WINDOW_MOON].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double cloud = 0.5 + 0.5 * fbm2D(in.worldPos.x * 3.0, in.worldPos.y * 3.0, 3, 991);
        double tone = clamp01(0.76 + 0.24 * cloud);
        if (isCloseup) tone *= 0.14;
        return SurfaceEvalOutput{tone, Vec3(0.84, 0.89, 0.96) * tone, 0.0, true};
    };

    // 4. Atmospheric Halo & Volumetric Lighting Overlay
    struct DustMote { double nx, ny, rad, inten; };
    std::vector<DustMote> motes;
    {
        Rng mrng(314159);
        for (int i = 0; i < 65; ++i) {
            motes.push_back({mrng.uniform(-0.78, 0.78), mrng.uniform(-0.65, 0.80),
                             mrng.uniform(0.0014, 0.0034), mrng.uniform(0.35, 0.85)});
        }
    }

    scene.overlayShader = [=](double nx, double ny, bool /*isBg*/, double depth,
                              double tone, const Vec3& color, bool colorMode) -> std::pair<double, Vec3> {
        double outTone = tone;
        Vec3 outCol = color;

        if (isCloseup) {
            // Broad, organically feathered glowing red-wave halo bleeding off the left margin behind the skull
            // and dissolving smoothly through crimson stipple into pitch black at the top, bottom & right!
            if (depth > 1.72) {
                double dHalo = std::hypot((nx + 0.78) * 0.72, (ny + 0.04) * 0.56);
                double mist = 0.045 * fbm2D(nx * 2.5, ny * 2.5, 3, 419);
                double halo = 0.74 * std::exp(-dHalo * 1.65) + 0.16 * std::exp(-dHalo * 0.80);
                double sideFade = smoothstep(0.28, -0.78, nx);
                double vertFade = smoothstep(1.12, 0.22, std::abs(ny + 0.05));
                double glow = clamp01((halo + mist) * sideFade * vertFade);
                outTone = clamp01(outTone + glow);
                if (colorMode) {
                    outCol = lerp(outCol, dungeonColorRamp(outTone, 1.0), clamp01(glow * 1.2));
                }
            }
            return {outTone, outCol};
        }

        // Soft glowing volumetric halo right around the torch flame on the right wall (~nx=0.61, ny=0.19)
        double dTorch = std::hypot(nx - 0.62, (ny - 0.19) * 1.25);
        double torchHalo = 0.34 * std::exp(-dTorch * 6.8) + 0.12 * std::exp(-dTorch * 2.4);
        if (depth > 4.2) {
            outTone = clamp01(outTone + torchHalo);
            if (colorMode) {
                outCol = lerp(outCol, dungeonColorRamp(clamp01(outTone + 0.12), 1.0), clamp01(torchHalo * 1.6));
            }
        }

        // Faint diagonal dusty moonbeam slanting from high barred window (-0.18, 0.50) toward skeleton!
        double beamDist = std::abs((nx + 0.20) * 0.82 - (0.52 - ny) * 0.45);
        double beamMask = smoothstep(0.26, 0.02, beamDist) * smoothstep(0.62, 0.42, ny) * smoothstep(-0.35, 0.38, ny);
        double beamDust = (0.5 + 0.5 * fbm2D(nx * 5.0, ny * 5.0, 3, 409)) * beamMask * 0.13;
        outTone = clamp01(outTone + beamDust);
        if (colorMode && beamDust > 0.005) {
            outCol = lerp(outCol, Vec3(0.76, 0.84, 0.94), beamDust * 1.1);
        }

        // Subtle floating dust motes catching light in the air
        for (const auto& m : motes) {
            double dm = std::hypot(nx - m.nx, (ny - m.ny) * 1.25);
            if (dm < m.rad) {
                double boost = (1.0 - dm / m.rad) * m.inten * (0.25 + 0.75 * clamp01(beamMask * 3.0 + torchHalo * 3.0));
                if (boost > 0.06) {
                    outTone = std::max(outTone, clamp01(outTone + boost));
                    if (colorMode) outCol = lerp(outCol, Vec3(0.98, 0.92, 0.78), boost);
                }
            }
        }

        return {outTone, outCol};
    };

    return scene;
}

} // namespace super_dither::scenes
