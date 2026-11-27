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

namespace super_dither::hell {




enum class MaterialId : uint8_t {
    BasaltRock = 0,
    GothicStone = 1,
    IronChain = 2,
    Lava = 3,
    DeadWood = 4,
    Figure = 5,
    FireWindow = 6
};

struct Vertex {
    Vec3 pos;
    Vec3 normal;
    double u = 0.0;
    double v = 0.0;
    double extra = 0.0;
};

struct Triangle {
    uint32_t i0, i1, i2;
    MaterialId material;
    uint16_t partId;
};

struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<Triangle> triangles;
};

struct HellConfig {
    uint64_t seed = 6662026;
};

class InfernoSceneBuilder {
public:
    explicit InfernoSceneBuilder(const HellConfig& cfg = {})
        : cfg_(cfg), rng_(cfg.seed) {}

    Mesh build() {
        Mesh mesh;
        nextPartId_ = 1;

        // 1. Towering fractured basalt canyon walls, stepped circles & jagged crags
        buildAbyssCanyon(mesh);

        // 2. Winding River of Fire (Phlegethon) & molten cliffside cascades
        buildMoltenRiverAndFalls(mesh);

        // 3. Monumental Pointed Gothic Viaduct Bridge of Dis (true ogive arches + solid masonry spandrels)
        buildGothicBridge(mesh);

        // 4. Tiny hooded wanderers (Dante & Virgil motif) on the bridge crest for colossal scale
        buildBridgePilgrims(mesh);

        // 5. The Citadel of Pandemonium — true Gothic cathedral archways, rose-window tracery & needle spires
        buildPandemoniumCitadel(mesh);

        // 6. Heavy interlocking 3D iron chains draped across the abyss
        buildHangingChains(mesh);

        // 7. Gnarled petrified dead thorn trees clinging to foreground cliff rims
        buildForegroundDeadTrees(mesh);

        // 8. Scalloped bat-winged silhouettes soaring in a slow vortex around the spires
        buildCirclingWingedForms(mesh);

        return mesh;
    }

private:
    HellConfig cfg_;
    Rng rng_;
    uint16_t nextPartId_ = 1;

    // Evaluate true pointed Gothic ogive arch curve:
    // Springs vertically upward from (+/-halfSpan, 0) and sweeps smoothly to a crisp pointed crown (0, archHeight)
    static Vec2 evalGothicOgive(double t, double side, double halfSpan, double archHeight, double pointiness = 0.55) {
        double c = halfSpan * pointiness;
        double R = halfSpan + c;
        double alphaMax = std::acos(std::clamp(c / R, -0.99, 0.99));
        double sinMax = std::max(1e-5, std::sin(alphaMax));
        double ang = t * alphaMax;
        double x = side * (R * std::cos(ang) - c);
        double y = archHeight * (std::sin(ang) / sinMax);
        return {x, y};
    }

    // Given |x| <= halfSpan, compute the Y height of the pointed Gothic arch intrados
    static double evalGothicOgiveYAtX(double absX, double halfSpan, double archHeight, double pointiness = 0.55) {
        if (absX >= halfSpan) return 0.0;
        double c = halfSpan * pointiness;
        double R = halfSpan + c;
        double sinMax = std::sqrt(std::max(1e-6, 1.0 - (c / R) * (c / R)));
        double cosAng = std::clamp((absX + c) / R, -1.0, 1.0);
        double sinAng = std::sqrt(std::max(0.0, 1.0 - cosAng * cosAng));
        return archHeight * (sinAng / sinMax);
    }

    template <typename EvalFn>
    void addParametricPatch(Mesh& mesh,
                            int nu,
                            int nv,
                            MaterialId mat,
                            uint16_t partId,
                            double extraVal,
                            EvalFn evalPos,
                            bool flipNormals = false) {
        const uint32_t baseIdx = static_cast<uint32_t>(mesh.vertices.size());
        const int cols = nv + 1;
        const int rows = nu + 1;

        std::vector<Vec3> pts(static_cast<size_t>(rows * cols));
        std::vector<Vec2> uvs(static_cast<size_t>(rows * cols));

        for (int iu = 0; iu <= nu; ++iu) {
            double u = static_cast<double>(iu) / nu;
            for (int iv = 0; iv <= nv; ++iv) {
                double v = static_cast<double>(iv) / nv;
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
                if (flipNormals) {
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
            mesh.vertices.push_back({pts[i], normalize(normals[i]), uvs[i].x, uvs[i].y, extraVal});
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

    void addArchitecturalBox(Mesh& mesh,
                             const Vec3& center,
                             const Vec3& size,
                             double yaw,
                             MaterialId mat,
                             uint16_t partId,
                             double topTaper = 1.0,
                             double extraVal = 0.0) {
        Vec3 hx(size.x * 0.5, 0, 0);
        Vec3 hy(0, size.y * 0.5, 0);
        Vec3 hz(0, 0, size.z * 0.5);

        auto xform = [&](double sx, double sy, double sz) -> Vec3 {
            double tap = (sy > 0.0) ? topTaper : 1.0;
            Vec3 p = hx * (sx * tap) + hy * sy + hz * (sz * tap);
            return center + rotateY(p, yaw);
        };

        Vec3 v[8] = {
            xform(-1, -1, -1), xform( 1, -1, -1), xform( 1,  1, -1), xform(-1,  1, -1),
            xform(-1, -1,  1), xform( 1, -1,  1), xform( 1,  1,  1), xform(-1,  1,  1)
        };

        auto addQuad = [&](int a, int b, int c, int d) {
            Vec3 n = normalize(cross(v[b] - v[a], v[c] - v[a]));
            uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
            mesh.vertices.push_back({v[a], n, 0.0, 0.0, extraVal});
            mesh.vertices.push_back({v[b], n, 1.0, 0.0, extraVal});
            mesh.vertices.push_back({v[c], n, 1.0, 1.0, extraVal});
            mesh.vertices.push_back({v[d], n, 0.0, 1.0, extraVal});
            mesh.triangles.push_back({base, base + 1, base + 2, mat, partId});
            mesh.triangles.push_back({base, base + 2, base + 3, mat, partId});
        };

        addQuad(4, 5, 6, 7);
        addQuad(1, 0, 3, 2);
        addQuad(0, 4, 7, 3);
        addQuad(5, 1, 2, 6);
        addQuad(3, 7, 6, 2);
        addQuad(0, 1, 5, 4);
    }

    void addGothicSpire(Mesh& mesh,
                        const Vec3& baseCenter,
                        double baseRadius,
                        double height,
                        int sides,
                        MaterialId mat,
                        uint16_t partId,
                        double extraVal = 0.0) {
        const uint32_t baseIdx = static_cast<uint32_t>(mesh.vertices.size());
        const int rings = 7;

        for (int r = 0; r <= rings; ++r) {
            double t = static_cast<double>(r) / rings;
            double rad = baseRadius * std::pow(1.0 - t, 1.25);
            double y = baseCenter.y + height * t;
            for (int s = 0; s <= sides; ++s) {
                double phi = TWO_PI * static_cast<double>(s) / sides;
                Vec3 p(baseCenter.x + rad * std::cos(phi), y, baseCenter.z + rad * std::sin(phi));
                Vec3 n = normalize(Vec3(std::cos(phi), 0.25, std::sin(phi)));
                mesh.vertices.push_back({p, n, static_cast<double>(s) / sides, t, extraVal});
            }
        }

        const int stride = sides + 1;
        for (int r = 0; r < rings; ++r) {
            for (int s = 0; s < sides; ++s) {
                uint32_t a = baseIdx + static_cast<uint32_t>(r * stride + s);
                uint32_t b = baseIdx + static_cast<uint32_t>(r * stride + (s + 1));
                uint32_t c = baseIdx + static_cast<uint32_t>((r + 1) * stride + (s + 1));
                uint32_t d = baseIdx + static_cast<uint32_t>((r + 1) * stride + s);
                mesh.triangles.push_back({a, b, c, mat, partId});
                mesh.triangles.push_back({a, c, d, mat, partId});
            }
        }
    }

    template <typename CurveFn, typename RadiusFn>
    void addTube(Mesh& mesh,
                 int segsAlong,
                 int segsAround,
                 MaterialId mat,
                 uint16_t partId,
                 double extraVal,
                 CurveFn evalCenter,
                 RadiusFn evalRadius) {
        const uint32_t baseIdx = static_cast<uint32_t>(mesh.vertices.size());
        const int stride = segsAround + 1;

        std::vector<Vec3> centers(static_cast<size_t>(segsAlong + 1));
        for (int i = 0; i <= segsAlong; ++i) {
            centers[static_cast<size_t>(i)] = evalCenter(static_cast<double>(i) / segsAlong);
        }

        Vec3 prevTan = normalize(centers[1] - centers[0]);
        Vec3 upRef = (std::abs(prevTan.y) < 0.92) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
        Vec3 frameN = normalize(cross(prevTan, upRef));
        Vec3 frameB = cross(prevTan, frameN);

        for (int i = 0; i <= segsAlong; ++i) {
            double t = static_cast<double>(i) / segsAlong;
            Vec3 tan;
            if (i == 0) tan = normalize(centers[1] - centers[0]);
            else if (i == segsAlong) tan = normalize(centers[i] - centers[i - 1]);
            else tan = normalize(centers[i + 1] - centers[i - 1]);

            if (i > 0) {
                Vec3 rotAxis = cross(prevTan, tan);
                double sinA = rotAxis.length();
                double cosA = std::clamp(dot(prevTan, tan), -1.0, 1.0);
                if (sinA > 1e-7) {
                    frameN = normalize(rotateAroundAxis(frameN, rotAxis / sinA, std::atan2(sinA, cosA)));
                    frameB = normalize(cross(tan, frameN));
                }
                prevTan = tan;
            }

            double r = evalRadius(t);
            for (int j = 0; j <= segsAround; ++j) {
                double phi = TWO_PI * static_cast<double>(j) / segsAround;
                Vec3 radial = frameN * std::cos(phi) + frameB * std::sin(phi);
                mesh.vertices.push_back({
                    centers[static_cast<size_t>(i)] + radial * r,
                    normalize(radial),
                    t,
                    std::sin(phi),
                    extraVal
                });
            }
        }

        for (int i = 0; i < segsAlong; ++i) {
            for (int j = 0; j < segsAround; ++j) {
                uint32_t a = baseIdx + static_cast<uint32_t>(i * stride + j);
                uint32_t b = baseIdx + static_cast<uint32_t>((i + 1) * stride + j);
                uint32_t c = baseIdx + static_cast<uint32_t>((i + 1) * stride + (j + 1));
                uint32_t d = baseIdx + static_cast<uint32_t>(i * stride + (j + 1));
                mesh.triangles.push_back({a, b, c, mat, partId});
                mesh.triangles.push_back({a, c, d, mat, partId});
            }
        }
    }

    // True sweeping Pointed Gothic Arch Rib (convex outward curve meeting in a sharp Gothic crown)
    void addPointedGothicArch(Mesh& mesh,
                              const Vec3& centerBase,
                              double halfSpan,
                              double archHeight,
                              double ribThickness,
                              double depthZ,
                              double yaw,
                              MaterialId mat,
                              uint16_t partId,
                              bool brokenTop = false,
                              double pointiness = 0.58) {
        const int segs = 32;
        for (int side = -1; side <= 1; side += 2) {
            double maxT = brokenTop ? ((side < 0) ? 0.85 : 0.74) : 1.0;
            const int n = std::max(4, static_cast<int>(segs * maxT));

            for (int i = 0; i < n; ++i) {
                double t0 = maxT * static_cast<double>(i) / n;
                double t1 = maxT * static_cast<double>(i + 1) / n;
                Vec2 p0 = evalGothicOgive(t0, side, halfSpan, archHeight, pointiness);
                Vec2 p1 = evalGothicOgive(t1, side, halfSpan, archHeight, pointiness);

                // Compute smooth analytic outward normal at t0 and t1 so rib joints are seamless!
                auto outwardN = [&](double t) -> Vec2 {
                    double dt = 0.002;
                    Vec2 qa = evalGothicOgive(std::max(0.0, t - dt), side, halfSpan, archHeight, pointiness);
                    Vec2 qb = evalGothicOgive(std::min(1.0, t + dt), side, halfSpan, archHeight, pointiness);
                    Vec2 tg = qb - qa;
                    double l = std::hypot(tg.x, tg.y);
                    if (l < 1e-8) return {static_cast<double>(side), 0.0};
                    // Outward normal for right side (side=+1, going up-left) is (+ty, -tx)
                    // Outward normal for left side (side=-1, going up-right) is (-ty, +tx)
                    return {side * tg.y / l, -side * tg.x / l};
                };

                Vec2 n0 = outwardN(t0);
                Vec2 n1 = outwardN(t1);

                Vec2 a0 = p0;
                Vec2 b0 = p0 + n0 * ribThickness;
                Vec2 a1 = p1;
                Vec2 b1 = p1 + n1 * ribThickness;

                // At apex (t1 == 1.0), clip extrados x cleanly to 0 so left & right ribs meet in a sharp peak!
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
                    mesh.triangles.push_back({base, base + 1, base + 2, mat, partId});
                    mesh.triangles.push_back({base, base + 2, base + 3, mat, partId});
                };

                emitQuad(f0, f1, f2, f3);
                emitQuad(k1, k0, k3, k2);
                emitQuad(k0, f0, f3, k3);
                emitQuad(f1, k1, k2, f2);
            }
        }
    }

    // Add solid masonry spandrel wall filling cleanly between a curved Gothic arch and a flat/arched deck above
    void addArchSpandrelWall(Mesh& mesh,
                             double xCenter,
                             double springY,
                             double halfSpan,
                             double archHeight,
                             double deckYBase,
                             double deckLiftScale,
                             double zCenter,
                             double depthZ,
                             MaterialId mat,
                             uint16_t partId,
                             double pointiness = 0.58) {
        const int segs = 36;
        const double hz = depthZ * 0.5;

        for (int i = 0; i < segs; ++i) {
            double u0 = static_cast<double>(i) / segs;
            double u1 = static_cast<double>(i + 1) / segs;
            double lx0 = lerp(-halfSpan, halfSpan, u0);
            double lx1 = lerp(-halfSpan, halfSpan, u1);

            double yBot0 = springY + evalGothicOgiveYAtX(std::abs(lx0), halfSpan, archHeight, pointiness);
            double yBot1 = springY + evalGothicOgiveYAtX(std::abs(lx1), halfSpan, archHeight, pointiness);

            double wx0 = xCenter + lx0;
            double wx1 = xCenter + lx1;
            double yTop0 = deckYBase + deckLiftScale * std::cos(std::clamp(wx0 / 4.8, -1.0, 1.0) * PI * 0.44);
            double yTop1 = deckYBase + deckLiftScale * std::cos(std::clamp(wx1 / 4.8, -1.0, 1.0) * PI * 0.44);

            yTop0 = std::max(yTop0, yBot0 + 0.08);
            yTop1 = std::max(yTop1, yBot1 + 0.08);

            auto emitQuad = [&](const Vec3& q0, const Vec3& q1, const Vec3& q2, const Vec3& q3) {
                Vec3 nrm = normalize(cross(q1 - q0, q2 - q0));
                uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
                mesh.vertices.push_back({q0, nrm, u0, 0, 0.1});
                mesh.vertices.push_back({q1, nrm, u1, 0, 0.1});
                mesh.vertices.push_back({q2, nrm, u1, 1, 0.1});
                mesh.vertices.push_back({q3, nrm, u0, 1, 0.1});
                mesh.triangles.push_back({base, base + 1, base + 2, mat, partId});
                mesh.triangles.push_back({base, base + 2, base + 3, mat, partId});
            };

            // Front spandrel masonry face (+Z)
            emitQuad({wx0, yBot0, zCenter + hz}, {wx1, yBot1, zCenter + hz},
                     {wx1, yTop1, zCenter + hz}, {wx0, yTop0, zCenter + hz});
            // Back spandrel masonry face (-Z)
            emitQuad({wx1, yBot1, zCenter - hz}, {wx0, yBot0, zCenter - hz},
                     {wx0, yTop0, zCenter - hz}, {wx1, yTop1, zCenter - hz});
            // Arch vault intrados underside (catches fiery lava glow from below!)
            emitQuad({wx0, yBot0, zCenter - hz}, {wx1, yBot1, zCenter - hz},
                     {wx1, yBot1, zCenter + hz}, {wx0, yBot0, zCenter + hz});
        }
    }

    // 1. Fractured basalt canyon walls & stepped infernal ledges
    void buildAbyssCanyon(Mesh& mesh) {
        for (int side = -1; side <= 1; side += 2) {
            uint16_t cliffId = nextPartId_++;
            uint32_t seed = (side < 0) ? 101 : 202;

            addParametricPatch(
                mesh, 120, 80, MaterialId::BasaltRock, cliffId, (side < 0 ? 0.0 : 1.0),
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

                    double rimSpike = smoothstep(0.76, 1.0, v) *
                                      (1.30 * ridgedFbm2D(z * 0.58, 1.2, 4, seed + 55) - 0.20);

                    double xMag = canyonHalfW + wallSlope - crag * 0.80 - fineCrag + strata + basaltCol;
                    xMag += smoothstep(0.64, 1.0, v) * 1.05;

                    double y = yBase + rimSpike * 1.35 + 0.20 * fbm2D(z * 0.45, v * 4.0, 3, seed + 9);
                    return {side * xMag, y, z};
                },
                (side > 0));
        }

        // Foreground bottom-left and bottom-right jagged obsidian rock promontories
        for (int side = -1; side <= 1; side += 2) {
            uint16_t spurId = nextPartId_++;
            uint32_t seed = (side < 0) ? 707 : 808;
            addParametricPatch(
                mesh, 56, 56, MaterialId::BasaltRock, spurId, 0.5,
                [=](double u, double v) -> Vec3 {
                    double z = lerp(5.0, 0.8, v);
                    double xEdge = (side < 0) ? lerp(-0.65, -3.5, u) : lerp(0.75, 3.6, u);
                    double archDip = smoothstep(0.0, 0.55, u);
                    double crag = ridgedFbm2D(xEdge * 1.25, z * 1.05, 5, seed);
                    double detail = 0.18 * ridgedFbm2D(xEdge * 3.1, z * 2.8, 3, seed + 33);
                    double y = -2.28 + 1.32 * archDip + 0.62 * crag + detail - 0.48 * (1.0 - v);
                    return {xEdge, y, z};
                },
                (side > 0));
        }

        // Distant jagged volcanic caldera mountains behind Pandemonium
        {
            uint16_t bgId = nextPartId_++;
            addParametricPatch(
                mesh, 96, 28, MaterialId::BasaltRock, bgId, 0.9,
                [=](double u, double v) -> Vec3 {
                    double x = lerp(-13.0, 13.0, u);
                    double baseH = -4.2;
                    double centerValley = 1.0 - 0.72 * std::exp(-x * x / 17.0);
                    double peak = (2.6 + 4.8 * ridgedFbm2D(x * 0.30, 3.1, 5, 999)) * centerValley;
                    double y = lerp(baseH, baseH + peak, v);
                    double z = -16.8 - 2.2 * std::abs(u - 0.5) + 0.9 * fbm2D(x * 0.4, y * 0.4, 3, 991);
                    return {x, y, z};
                });
        }
    }

    // 2. Molten River of Fire (Phlegethon) & molten cascades
    void buildMoltenRiverAndFalls(Mesh& mesh) {
        uint16_t riverId = nextPartId_++;
        addParametricPatch(
            mesh, 90, 56, MaterialId::Lava, riverId, 1.0,
            [=](double u, double v) -> Vec3 {
                double z = lerp(4.0, -15.5, u);
                double width = lerp(2.2, 7.2, std::pow(u, 0.75));
                double xCenter = 0.55 * std::sin(u * PI * 2.4);
                double x = xCenter + (v - 0.5) * 2.0 * width;
                double ripple = 0.09 * fbm2D(x * 1.1, z * 0.85, 3, 444);
                double y = lerp(-3.75, -4.35, u) + ripple;
                return {x, y, z};
            });

        // Rugged FBM-fractured obsidian volcanic outcrops jutting organically out of the lava river
        auto addCraggyBoulder = [&](const Vec3& center, double rx, double ry, double rz, uint32_t seed) {
            uint16_t rkId = nextPartId_++;
            addParametricPatch(
                mesh, 16, 22, MaterialId::BasaltRock, rkId, 0.15,
                [=](double u, double v) -> Vec3 {
                    double theta = u * PI * 0.62;
                    double phi = v * TWO_PI;
                    double st = std::sin(theta);
                    double ct = std::cos(theta);
                    double crag = 0.55 + 0.65 * ridgedFbm2D(std::cos(phi) * 1.9 + seed * 0.1,
                                                            std::sin(phi) * 1.9 + u * 2.4, 4, seed);
                    double x = center.x + rx * st * std::cos(phi) * crag;
                    double z = center.z + rz * st * std::sin(phi) * crag;
                    double y = center.y + ry * ct * crag;
                    return {x, y, z};
                });
        };

        addCraggyBoulder({-0.82, -4.05, -3.9}, 0.55, 0.42, 0.48, 511);
        addCraggyBoulder({ 0.78, -4.08, -4.7}, 0.62, 0.48, 0.52, 613);
        addCraggyBoulder({-0.18, -4.22, -7.2}, 0.75, 0.55, 0.62, 719);

        auto addLavaFall = [&](double xCliff, double zPos, double yTop, double yBot, double width, double sideSign) {
            uint16_t fallId = nextPartId_++;
            addParametricPatch(
                mesh, 30, 12, MaterialId::Lava, fallId, 0.82,
                [=](double u, double v) -> Vec3 {
                    double y = lerp(yTop, yBot, u);
                    double xOut = xCliff - sideSign * (0.45 * std::pow(u, 0.65) + 0.10 * std::sin(u * 14.0));
                    double w = width * lerp(0.55, 1.45, u);
                    double z = zPos + (v - 0.5) * w;
                    return {xOut, y, z};
                });
        };

        addLavaFall(-2.80, -5.2, -0.4, -4.25, 0.40, -1.0);
        addLavaFall( 3.20, -6.3,  0.2, -4.25, 0.46,  1.0);
    }

    // 3. Monumental Pointed Gothic Viaduct Bridge of Dis (true ogive arches + solid masonry spandrels)
    void buildGothicBridge(Mesh& mesh) {
        const double zBridge = -2.4;
        const double deckBaseY = -1.05;
        const double deckLift = 0.36;

        uint16_t bridgeId = nextPartId_++;

        // Solid stone spandrel wall above the soaring central pointed Gothic arch
        addArchSpandrelWall(mesh, 0.0, -3.65, 1.92, 2.55, deckBaseY, deckLift, zBridge, 0.96,
                            MaterialId::GothicStone, bridgeId, 0.58);
        // Sculpted projecting stone archivolts framing the central pointed arch cleanly
        addPointedGothicArch(mesh, {0.0, -3.65, zBridge}, 1.92, 2.55, 0.22, 1.12, 0.0,
                             MaterialId::GothicStone, nextPartId_++, false, 0.58);

        // Flanking solid stone spandrels & pointed lancet side arches
        for (int side = -1; side <= 1; side += 2) {
            addArchSpandrelWall(mesh, side * 3.42, -3.60, 1.05, 2.15, deckBaseY, deckLift, zBridge, 0.92,
                                MaterialId::GothicStone, bridgeId, 0.62);
            addPointedGothicArch(mesh, {side * 3.42, -3.60, zBridge}, 1.05, 2.15, 0.18, 1.04, 0.0,
                                 MaterialId::GothicStone, nextPartId_++, false, 0.62);
        }

        // Continuous stone roadway coping & carved crenellated Gothic parapet
        for (int s = 0; s < 36; ++s) {
            double u = (static_cast<double>(s) + 0.5) / 36.0;
            double x = lerp(-4.5, 4.5, u);
            double yDeck = deckBaseY + deckLift * std::cos(std::clamp(x / 4.8, -1.0, 1.0) * PI * 0.44);
            double segW = 9.0 / 36.0 + 0.02;

            // Projecting cornice molding ledge along bridge roadway
            addArchitecturalBox(mesh, {x, yDeck + 0.04, zBridge}, {segW, 0.14, 1.12}, 0.0,
                                MaterialId::GothicStone, bridgeId, 1.0, 0.2);

            // Continuous low stone parapet wall + periodic Gothic merlons (skip center where pilgrims stand!)
            addArchitecturalBox(mesh, {x, yDeck + 0.14, zBridge + 0.46}, {segW, 0.12, 0.10}, 0.0,
                                MaterialId::GothicStone, bridgeId, 1.0, 0.2);
            if ((s % 2 == 0) && std::abs(x) > 0.48) {
                addArchitecturalBox(mesh, {x, yDeck + 0.24, zBridge + 0.46}, {segW * 0.65, 0.16, 0.11}, 0.0,
                                    MaterialId::GothicStone, nextPartId_++, 0.85, 0.25);
            }
        }

        // Two colossal Gothic buttress piers with sharp cutwaters & towering needle pinnacles
        for (int side = -1; side <= 1; side += 2) {
            uint16_t pierId = nextPartId_++;
            double px = side * 2.12;
            addArchitecturalBox(mesh, {px, -2.55, zBridge}, {0.62, 3.8, 1.16}, 0.0,
                                MaterialId::GothicStone, pierId, 0.82, 0.15);
            addArchitecturalBox(mesh, {px, -2.55, zBridge + 0.56}, {0.38, 3.6, 0.38}, PI * 0.25,
                                MaterialId::GothicStone, pierId, 0.78, 0.15);

            // Pier Gothic turret lantern with tiny fiery slit & sharp spire
            uint16_t turretId = nextPartId_++;
            addArchitecturalBox(mesh, {px, -0.35, zBridge + 0.34}, {0.34, 0.96, 0.34}, 0.0,
                                MaterialId::GothicStone, turretId, 0.86, 0.25);
            addArchitecturalBox(mesh, {px, -0.32, zBridge + 0.52}, {0.07, 0.34, 0.05}, 0.0,
                                MaterialId::FireWindow, nextPartId_++, 0.6, 1.0);
            addGothicSpire(mesh, {px, 0.12, zBridge + 0.34}, 0.20, 0.88, 6,
                           MaterialId::GothicStone, turretId, 0.35);
        }
    }

    // 4. Tiny cloaked Dante & Virgil silhouettes standing on the bridge crest
    void buildBridgePilgrims(Mesh& mesh) {
        auto addCloakedFigure = [&](const Vec3& feetPos, double height, double leanX) {
            uint16_t figId = nextPartId_++;
            addTube(
                mesh, 10, 10, MaterialId::Figure, figId, 0.0,
                [=](double t) -> Vec3 {
                    return feetPos + Vec3(leanX * t, height * 0.80 * t, 0.0);
                },
                [=](double t) -> double {
                    return lerp(height * 0.22, height * 0.095, std::pow(t, 0.75));
                });
            addGothicSpire(mesh, feetPos + Vec3(leanX * 0.85, height * 0.76, 0.0),
                           height * 0.10, height * 0.24, 8, MaterialId::Figure, figId, 0.0);
        };

        // Standing clearly above the central bridge parapet at y = -0.56 against glowing white mist!
        addCloakedFigure({-0.20, -0.58, -2.36}, 0.42,  0.03);
        addCloakedFigure({ 0.16, -0.58, -2.42}, 0.39, -0.02);
    }

    void addGothicTower(Mesh& mesh,
                        const Vec3& basePos,
                        double width,
                        double shaftHeight,
                        double spireHeight,
                        double yaw,
                        bool hasFieryWindows) {
        uint16_t towerId = nextPartId_++;

        double lowerH = shaftHeight * 0.44;
        addArchitecturalBox(mesh, basePos + Vec3(0, lowerH * 0.5, 0),
                            {width * 1.16, lowerH, width * 1.16}, yaw,
                            MaterialId::GothicStone, towerId, 0.88, 0.1);

        double upperH = shaftHeight * 0.56;
        addArchitecturalBox(mesh, basePos + Vec3(0, lowerH + upperH * 0.5, 0),
                            {width * 0.92, upperH, width * 0.92}, yaw,
                            MaterialId::GothicStone, towerId, 0.92, 0.2);

        // Horizontal stone stringcourse cornice bands between tower tiers
        addArchitecturalBox(mesh, basePos + Vec3(0, lowerH, 0),
                            {width * 1.12, 0.16, width * 1.12}, yaw,
                            MaterialId::GothicStone, towerId, 1.0, 0.25);
        addArchitecturalBox(mesh, basePos + Vec3(0, shaftHeight, 0),
                            {width * 1.04, 0.18, width * 1.04}, yaw,
                            MaterialId::GothicStone, towerId, 1.0, 0.25);

        // Four corner vertical buttresses & slim needle pinnacles
        double cornerOff = width * 0.49;
        for (int cx = -1; cx <= 1; cx += 2) {
            for (int cz = -1; cz <= 1; cz += 2) {
                Vec3 wOff = rotateY({cx * cornerOff, 0, cz * cornerOff}, yaw);
                addArchitecturalBox(mesh, basePos + wOff + Vec3(0, shaftHeight * 0.52, 0),
                                    {width * 0.21, shaftHeight * 1.04, width * 0.21}, yaw,
                                    MaterialId::GothicStone, towerId, 0.72, 0.25);
                addGothicSpire(mesh, basePos + wOff + Vec3(0, shaftHeight * 1.03, 0),
                               width * 0.115, spireHeight * 0.42, 6,
                               MaterialId::GothicStone, towerId, 0.35);
            }
        }

        // Tall blazing Gothic lancet windows
        if (hasFieryWindows) {
            uint16_t winId = nextPartId_++;
            Vec3 frontOff = rotateY({0.0, 0.0, width * 0.47}, yaw);
            for (int w = -1; w <= 1; w += 2) {
                Vec3 sideOff = rotateY({w * width * 0.19, 0.0, 0.0}, yaw);
                addArchitecturalBox(mesh, basePos + frontOff + sideOff + Vec3(0, lowerH + upperH * 0.54, 0),
                                    {width * 0.11, upperH * 0.50, 0.08}, yaw,
                                    MaterialId::FireWindow, winId, 0.38, 1.0);
            }
            // Lower central glowing lancet
            addArchitecturalBox(mesh, basePos + frontOff + Vec3(0, lowerH * 0.58, 0.04),
                                {width * 0.14, lowerH * 0.42, 0.08}, yaw,
                                MaterialId::FireWindow, winId, 0.40, 1.0);
        }

        addGothicSpire(mesh, basePos + Vec3(0, shaftHeight, 0),
                       width * 0.46, spireHeight, 8,
                       MaterialId::GothicStone, towerId, 0.4);
    }

    // 5. The Citadel of Pandemonium — towering sweeping Gothic Cathedral Portal & Needle Spires
    void buildPandemoniumCitadel(Mesh& mesh) {
        const double zCit = -8.8;

        // Colossal Central Pointed Gothic Cathedral Archway (Gates of Dis) — TRUE graceful ogive!
        uint16_t gateId = nextPartId_++;
        addPointedGothicArch(mesh, {0.0, -2.8, zCit}, 2.38, 6.45, 0.42, 0.95, 0.0,
                             MaterialId::GothicStone, gateId, false, 0.56);
        addPointedGothicArch(mesh, {0.0, -2.8, zCit + 0.18}, 2.02, 5.95, 0.18, 1.15, 0.0,
                             MaterialId::GothicStone, nextPartId_++, false, 0.56);
        // Inner Gothic tracery oculus ring tucked gracefully inside the crown of the grand arch!
        {
            uint16_t oculusId = nextPartId_++;
            Vec3 ocCenter(0.0, 1.55, zCit);
            double ocRad = 0.72;
            const int segs = 28;
            addTube(mesh, segs, 8, MaterialId::GothicStone, oculusId, 0.3,
                    [=](double t) -> Vec3 {
                        double a = t * TWO_PI;
                        return ocCenter + Vec3(ocRad * std::cos(a), ocRad * std::sin(a), 0.0);
                    },
                    [](double) { return 0.095; });
            // 6 delicate gothic rose-window stone spokes radiating inside the oculus
            for (int sp = 0; sp < 6; ++sp) {
                double a = sp * PI / 3.0;
                Vec3 dir(std::cos(a), std::sin(a), 0.0);
                addTube(mesh, 4, 5, MaterialId::GothicStone, oculusId, 0.3,
                        [=](double t) { return ocCenter + dir * (lerp(-ocRad, ocRad, t)); },
                        [](double) { return 0.045; });
            }
        }

        // Second ruined rib-vault arch deeper in -Z for layered Gothic cathedral perspective
        addPointedGothicArch(mesh, {0.0, -2.8, zCit - 2.1}, 2.25, 6.1, 0.36, 0.78, 0.0,
                             MaterialId::GothicStone, nextPartId_++, true, 0.58);

        // Tall razor-sharp central crown needle spire piercing into the eclipsed dark sun!
        addGothicSpire(mesh, {0.0, 4.10, zCit}, 0.28, 2.05, 8,
                       MaterialId::GothicStone, nextPartId_++, 0.45);

        // Flanking colossal twin Cathedral Towers beside the Gates of Dis
        addGothicTower(mesh, {-3.05, -3.2, zCit + 0.35}, 1.36, 6.15, 3.05,  0.10, true);
        addGothicTower(mesh, { 3.05, -3.2, zCit + 0.35}, 1.36, 6.35, 3.20, -0.10, true);

        // Sweeping Gothic flying buttress arches springing outward from the twin towers
        addPointedGothicArch(mesh, {-4.45, -0.3, zCit + 0.45}, 1.25, 2.35, 0.26, 0.52, 0.14,
                             MaterialId::GothicStone, nextPartId_++, false, 0.52);
        addPointedGothicArch(mesh, { 4.45, -0.3, zCit + 0.45}, 1.25, 2.35, 0.26, 0.52, -0.14,
                             MaterialId::GothicStone, nextPartId_++, false, 0.52);

        // Outer staggered fortress spires stepping back into the storm haze
        addGothicTower(mesh, {-5.05, -2.3, zCit - 0.9}, 1.15, 4.95, 2.65,  0.22, true);
        addGothicTower(mesh, { 5.15, -2.1, zCit - 1.1}, 1.18, 5.20, 2.80, -0.20, true);

        // Ghostly distant cathedral spires deeper in the abyss for receding depth layers
        addGothicTower(mesh, {-2.15, -3.6, -13.0}, 1.02, 5.4, 2.6,  0.08, false);
        addGothicTower(mesh, { 2.35, -3.6, -13.4}, 1.08, 5.8, 2.8, -0.08, false);
        addGothicTower(mesh, { 0.0,  -4.0, -15.2}, 1.30, 6.0, 3.2,  0.0,  false);

        // Jagged basalt monolith spikes on canyon ledges
        const double spikes[6][5] = {
            {-3.45, -2.2, -5.2, 0.40, 2.9},
            { 3.65, -2.0, -5.4, 0.44, 3.1},
            {-4.25,  0.5, -3.6, 0.34, 2.4},
            { 4.35,  0.3, -3.8, 0.36, 2.6},
            {-2.45, -3.2, -0.2, 0.30, 1.7},
            { 2.65, -3.2,  0.2, 0.32, 1.8}
        };
        for (const auto& sp : spikes) {
            addGothicSpire(mesh, {sp[0], sp[1], sp[2]}, sp[3], sp[4], 5,
                           MaterialId::BasaltRock, nextPartId_++, 0.1);
        }
    }

    // 6. Heavy 3D Interlocking Iron Chains
    void addIronChain(Mesh& mesh, const Vec3& pA, const Vec3& pB, double sag, double linkScale) {
        double dist = (pB - pA).length();
        double linkPitch = linkScale * 1.48;
        int numLinks = std::max(6, static_cast<int>(std::round(dist / linkPitch)));

        auto catenary = [&](double t) -> Vec3 {
            Vec3 p = lerp(pA, pB, t);
            p.y -= sag * 4.0 * t * (1.0 - t);
            return p;
        };

        uint16_t chainId = nextPartId_++;

        for (int k = 0; k < numLinks; ++k) {
            double t = (static_cast<double>(k) + 0.5) / numLinks;
            double dt = 0.5 / numLinks;
            Vec3 center = catenary(t);
            Vec3 tang = normalize(catenary(std::min(1.0, t + dt)) - catenary(std::max(0.0, t - dt)));

            Vec3 upRef = (std::abs(tang.y) < 0.9) ? Vec3(0, 1, 0) : Vec3(1, 0, 0);
            Vec3 n1 = normalize(cross(tang, upRef));
            Vec3 n2 = normalize(cross(tang, n1));

            Vec3 ringPlaneAxis = ((k & 1) == 0) ? n1 : n2;
            Vec3 ringNormal = ((k & 1) == 0) ? n2 : n1;

            double majorA = linkScale * 0.92;
            double majorB = linkScale * 0.46;
            double tubeR = linkScale * 0.19;

            const int segU = 12;
            const int segV = 6;
            const uint32_t baseIdx = static_cast<uint32_t>(mesh.vertices.size());
            const int stride = segV + 1;

            for (int iu = 0; iu <= segU; ++iu) {
                double u = TWO_PI * static_cast<double>(iu) / segU;
                double cu = std::cos(u), su = std::sin(u);
                Vec3 ringPt = center + tang * (majorA * cu) + ringPlaneAxis * (majorB * su);
                Vec3 outDir = normalize(tang * (cu / majorA) + ringPlaneAxis * (su / majorB));

                for (int iv = 0; iv <= segV; ++iv) {
                    double v = TWO_PI * static_cast<double>(iv) / segV;
                    Vec3 radial = outDir * std::cos(v) + ringNormal * std::sin(v);
                    mesh.vertices.push_back({
                        ringPt + radial * tubeR,
                        normalize(radial),
                        static_cast<double>(iu) / segU,
                        static_cast<double>(iv) / segV,
                        0.0
                    });
                }
            }

            for (int iu = 0; iu < segU; ++iu) {
                for (int iv = 0; iv < segV; ++iv) {
                    uint32_t a = baseIdx + static_cast<uint32_t>(iu * stride + iv);
                    uint32_t b = baseIdx + static_cast<uint32_t>((iu + 1) * stride + iv);
                    uint32_t c = baseIdx + static_cast<uint32_t>((iu + 1) * stride + (iv + 1));
                    uint32_t d = baseIdx + static_cast<uint32_t>(iu * stride + (iv + 1));
                    mesh.triangles.push_back({a, b, c, MaterialId::IronChain, chainId});
                    mesh.triangles.push_back({a, c, d, MaterialId::IronChain, chainId});
                }
            }
        }
    }

    void buildHangingChains(Mesh& mesh) {
        addIronChain(mesh, {-2.55,  2.75,  2.1}, {-2.08,  0.18, -2.0}, 1.05, 0.105);
        addIronChain(mesh, { 2.75,  2.90,  2.2}, { 2.10,  0.15, -2.0}, 1.15, 0.105);
        addIronChain(mesh, {-2.95,  2.05, -8.1}, { 2.95,  2.25, -8.1}, 1.38, 0.120);
        addIronChain(mesh, {-1.25, -1.65, -2.2}, {-1.42, -3.55, -2.6}, 0.20, 0.080);
        addIronChain(mesh, { 1.30, -1.60, -2.2}, { 1.48, -3.45, -2.5}, 0.18, 0.080);
    }

    // 7. Gnarled petrified dead thorn trees on foreground ledges
    void addDeadBranch(Mesh& mesh,
                       const Vec3& start,
                       const Vec3& dir,
                       double len,
                       double radStart,
                       int depth,
                       uint16_t treeId) {
        if (depth <= 0 || len < 0.08) return;

        Vec3 d = normalize(dir);
        Vec3 bend(rng_.uniform(-0.35, 0.35), rng_.uniform(0.08, 0.45), rng_.uniform(-0.2, 0.2));
        auto curve = [=](double t) -> Vec3 {
            return start + d * (len * t) + bend * (len * t * t * 0.55)
                   + Vec3(0.05 * std::sin(t * 7.0), 0.03 * std::cos(t * 6.0), 0.0) * len;
        };

        addTube(mesh, 8, 6, MaterialId::DeadWood, treeId, 0.0,
                curve,
                [=](double t) { return lerp(radStart, radStart * 0.56, t); });

        Vec3 tip = curve(1.0);
        Vec3 tipDir = normalize(curve(1.0) - curve(0.82));

        for (int f = 0; f < 2; ++f) {
            double side = (f == 0) ? 1.0 : -1.0;
            Vec3 forkDir = normalize(tipDir + Vec3(side * rng_.uniform(0.35, 0.72),
                                                   rng_.uniform(0.15, 0.55),
                                                   rng_.uniform(-0.28, 0.28)));
            addDeadBranch(mesh, tip, forkDir, len * rng_.uniform(0.62, 0.78),
                          radStart * 0.56, depth - 1, treeId);
        }
    }

    void buildForegroundDeadTrees(Mesh& mesh) {
        addDeadBranch(mesh, {-1.95, -1.68, 2.85}, {0.58, 0.72, -0.25}, 0.85, 0.082, 4, nextPartId_++);
        addDeadBranch(mesh, { 2.08, -1.58, 2.95}, {-0.55, 0.75, -0.22}, 0.88, 0.084, 4, nextPartId_++);
    }

    // 8. Graceful multi-segment bat-winged silhouettes soaring around the eclipse & spires
    void buildCirclingWingedForms(Mesh& mesh) {
        // Place in a graceful sweeping arc around the eclipsed corona & flanking spires
        const int count = 18;
        for (int k = 0; k < count; ++k) {
            double frac = static_cast<double>(k) / count;
            double ang = lerp(-1.25, 1.25, frac) + rng_.uniform(-0.12, 0.12);
            double rad = rng_.uniform(1.6, 4.4);
            double x = std::sin(ang) * rad;
            double y = rng_.uniform(3.2, 5.7) - 0.35 * std::abs(x) * 0.3;
            double z = -5.8 - rng_.uniform(0.0, 4.5);
            double span = rng_.uniform(0.16, 0.30);
            double flap = rng_.uniform(-0.22, 0.34);
            double roll = rng_.uniform(-0.25, 0.25);
            double yaw = rng_.uniform(-0.45, 0.45);
            uint16_t wid = nextPartId_++;

            Vec3 center(x, y, z);
            auto toW = [&](const Vec3& local) -> Vec3 {
                // Apply subtle banking roll around Z then yaw around Y
                double cr = std::cos(roll), sr = std::sin(roll);
                Vec3 r(local.x * cr - local.y * sr, local.x * sr + local.y * cr, local.z);
                return center + rotateY(r, yaw);
            };

            // Curved scalloped bat-wing strip (8 segments per wing!)
            for (int side = -1; side <= 1; side += 2) {
                const int wSegs = 8;
                for (int i = 0; i < wSegs; ++i) {
                    double t0 = static_cast<double>(i) / wSegs;
                    double t1 = static_cast<double>(i + 1) / wSegs;
                    auto leading = [&](double t) -> Vec3 {
                        double lx = side * span * t;
                        double ly = span * (0.28 * std::sin(t * PI * 0.85) + flap * t * t);
                        return {lx, ly, -0.04 * span * t};
                    };
                    auto trailing = [&](double t) -> Vec3 {
                        double lx = side * span * t * 0.94;
                        double scallop = 0.07 * std::abs(std::sin(t * PI * 3.0));
                        double ly = leading(t).y - span * (0.20 * (1.0 - 0.65 * t) - scallop);
                        return {lx, ly, 0.03 * span * t};
                    };

                    Vec3 a = toW(leading(t0));
                    Vec3 b = toW(leading(t1));
                    Vec3 c = toW(trailing(t1));
                    Vec3 d = toW(trailing(t0));
                    Vec3 n = normalize(cross(b - a, c - a));
                    uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
                    mesh.vertices.push_back({a, n, t0, 1, 0});
                    mesh.vertices.push_back({b, n, t1, 1, 0});
                    mesh.vertices.push_back({c, n, t1, 0, 0});
                    mesh.vertices.push_back({d, n, t0, 0, 0});
                    mesh.triangles.push_back({base, base + 1, base + 2, MaterialId::Figure, wid});
                    mesh.triangles.push_back({base, base + 2, base + 3, MaterialId::Figure, wid});
                }
            }
        }
    }
};







struct RenderOptions {
    int width = 2400;
    int height = 3000;
    bool colorMode = false;       // true for brimstone multi-color risograph
    bool lightMargin = true;      // archival cream margin vs obsidian margin
    bool drawBorder = true;       // classic fine-art Doré plate frame
};

struct GBufferPixel {
    float z = std::numeric_limits<float>::infinity();
    float wx = 0.0f, wy = 0.0f, wz = 0.0f;
    float nx = 0.0f, ny = 0.0f, nz = 1.0f;
    float u = 0.0f, v = 0.0f, extra = 0.0f;
    uint16_t partId = 0;
    uint8_t material = 0;
};

class InfernoRenderer {
public:
    RenderImage render(const Mesh& mesh, const RenderOptions& opt) {
        const int W = opt.width;
        const int H = opt.height;

        // Archival plate inner bounds
        const int marginX = opt.drawBorder ? static_cast<int>(std::round(W * 0.045)) : 0;
        const int marginY = opt.drawBorder ? static_cast<int>(std::round(H * 0.042)) : 0;
        const int innerX0 = marginX;
        const int innerY0 = marginY;
        const int innerX1 = W - marginX;
        const int innerY1 = H - marginY;
        const int innerW = innerX1 - innerX0;
        const int innerH = innerY1 - innerY0;

        // 1. Setup 3D Look-At Camera overlooking the Abyss & Pandemonium
        const Vec3 camPos(0.0, 1.85, 9.2);
        const Vec3 camTarget(0.0, 0.25, -6.0);
        const Vec3 camFwd = normalize(camTarget - camPos);
        const Vec3 camRight = normalize(cross(camFwd, Vec3(0.0, 1.0, 0.0)));
        const Vec3 camUp = normalize(cross(camRight, camFwd));

        const double vFovRad = 46.0 * PI / 180.0;
        const double focalY = (innerH * 0.5) / std::tan(vFovRad * 0.5);
        const double focalX = focalY;
        const double cx = innerX0 + innerW * 0.5;
        const double cy = innerY0 + innerH * 0.5;

        struct ProjVert {
            double sx, sy;
            double z; // camera-space forward depth
            bool valid;
        };

        std::vector<ProjVert> proj(mesh.vertices.size());
        for (size_t i = 0; i < mesh.vertices.size(); ++i) {
            Vec3 rel = mesh.vertices[i].pos - camPos;
            double cz = dot(rel, camFwd);
            double cxv = dot(rel, camRight);
            double cyv = dot(rel, camUp);
            if (cz > 0.45) {
                double invZ = 1.0 / cz;
                proj[i] = {cx + cxv * focalX * invZ, cy - cyv * focalY * invZ, cz, true};
            } else {
                proj[i] = {0, 0, cz, false};
            }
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
                        pix.material = static_cast<uint8_t>(tri.material);
                    }
                }
            }
        }

        // 3. Multi-scale Screen-Space Ambient Occlusion (SSAO) for dramatic architectural & canyon depth
        std::vector<float> ao(static_cast<size_t>(W) * static_cast<size_t>(H), 1.0f);
        const double pxScale = std::min(W, H) / 2400.0;
        const int aoSamples = 18;
        std::vector<Vec2> aoOffsets(aoSamples);
        for (int i = 0; i < aoSamples; ++i) {
            double frac = (static_cast<double>(i) + 0.5) / aoSamples;
            double rad = (5.0 + 42.0 * std::pow(frac, 1.35)) * pxScale;
            double ang = i * GOLDEN_ANGLE;
            aoOffsets[static_cast<size_t>(i)] = {std::cos(ang) * rad, std::sin(ang) * rad};
        }

        #pragma omp parallel for schedule(dynamic, 16)
        for (int y = innerY0; y < innerY1; ++y) {
            size_t rowOff = static_cast<size_t>(y) * static_cast<size_t>(W);
            for (int x = innerX0; x < innerX1; ++x) {
                const auto& p = gbuf[rowOff + static_cast<size_t>(x)];
                if (p.partId == 0) continue;

                double rot = hash2D(x, y, 6661) * TWO_PI;
                double cr = std::cos(rot), sr = std::sin(rot);
                double occ = 0.0;

                for (int s = 0; s < aoSamples; ++s) {
                    const auto& o = aoOffsets[static_cast<size_t>(s)];
                    int sx = x + static_cast<int>(std::round(o.x * cr - o.y * sr));
                    int sy = y + static_cast<int>(std::round(o.x * sr + o.y * cr));
                    if (sx < innerX0 || sx >= innerX1 || sy < innerY0 || sy >= innerY1) continue;
                    const auto& q = gbuf[static_cast<size_t>(sy) * static_cast<size_t>(W) + static_cast<size_t>(sx)];
                    if (q.partId == 0) continue;

                    double dz = static_cast<double>(p.z) - static_cast<double>(q.z);
                    double rangeScale = 0.06 * std::max(4.0, static_cast<double>(p.z));
                    if (dz > 0.025 && dz < rangeScale * 2.5) {
                        double strength = smoothstep(0.025, rangeScale * 0.45, dz);
                        double fade = smoothstep(rangeScale * 2.5, rangeScale * 0.5, dz);
                        occ += strength * fade;
                    }
                }
                ao[rowOff + static_cast<size_t>(x)] =
                    static_cast<float>(1.0 - 0.72 * std::clamp(occ / (aoSamples * 0.58), 0.0, 1.0));
            }
        }

        // 4. Infernal Chiaroscuro Lighting, Tempest Sky & Volumetric Pit Glow Pass
        RenderImage out(W, H);

        // Key infernal lights:
        // (1) Blazing molten abyss pit below center-midground
        const Vec3 pitLightPos(0.0, -4.6, -6.2);
        // (2) Secondary molten furnace glow right under the Gothic bridge
        const Vec3 bridgePitPos(0.0, -4.2, -1.8);
        // (3) Eerie cold eclipsed sky halo high above center-back
        const Vec3 eclipseDir = normalize(Vec3(0.05, 0.88, -0.46));

        const int edgeRad = std::max(1, static_cast<int>(std::round(1.4 * pxScale)));

        // Precompute a list of subtle floating ember sparks across the chasm
        struct Ember { double nx, ny, rad, intensity; };
        std::vector<Ember> embers;
        {
            Rng erng(777666);
            for (int i = 0; i < 110; ++i) {
                double ex = erng.uniform(-0.85, 0.85);
                double ey = erng.uniform(-0.75, 0.88);
                // Concentrate embers toward central rising column
                ex *= (0.45 + 0.55 * erng.uniform());
                double r = erng.uniform(0.0014, 0.0042);
                double inten = erng.uniform(0.55, 1.0);
                embers.push_back({ex, ey, r, inten});
            }
        }

        // Map scalar tone [0, 1] -> dramatic infernal brimstone color (for risograph mode)
        auto infernalColorRamp = [](double t, double heatBias = 0.0) -> Vec3 {
            t = clamp01(t);
            // Deep soot -> charred crimson -> blazing vermilion -> molten orange -> gold -> bone white
            Vec3 c0(0.04, 0.03, 0.05);  // obsidian soot
            Vec3 c1(0.26, 0.06, 0.09);  // dark charred crimson
            Vec3 c2(0.72, 0.14, 0.12);  // blood vermilion
            Vec3 c3(0.94, 0.42, 0.13);  // blazing ember orange
            Vec3 c4(0.98, 0.76, 0.28);  // sulfurous gold
            Vec3 c5(0.99, 0.95, 0.85);  // incandescent bone white

            double h = clamp01(t + heatBias * 0.12);
            if (h < 0.22) return lerp(c0, c1, h / 0.22);
            if (h < 0.46) return lerp(c1, c2, (h - 0.22) / 0.24);
            if (h < 0.70) return lerp(c2, c3, (h - 0.46) / 0.24);
            if (h < 0.88) return lerp(c3, c4, (h - 0.70) / 0.18);
            return lerp(c4, c5, (h - 0.88) / 0.12);
        };

        // Procedural Gustave Doré Tempest Sky + Eclipsed Infernal Sun + Crepuscular Shafts
        auto evalTempestSky = [&](double nx, double ny) -> std::pair<double, double> {
            // nx in [-1, 1], ny in [-1, 1] (top = +1, bottom = -1)
            // Eclipsed dark sun centered high above the central cathedral spire
            const double sunX = 0.0;
            const double sunY = 0.56;
            double dx = nx - sunX;
            double dy = (ny - sunY) * 1.25;
            double rSun = std::hypot(dx, dy);
            double angSun = std::atan2(dy, dx);

            // Swirling Doré cloud vortex spirals around the eclipsed sun
            double swirlAng = angSun + 2.1 * std::exp(-rSun * 1.45);
            double sx = rSun * std::cos(swirlAng) * 2.4;
            double sy = rSun * std::sin(swirlAng) * 2.4;

            double warpX = fbm2D(nx * 2.2 + 1.3, ny * 2.6 - 0.7, 4, 311);
            double warpY = fbm2D(nx * 2.2 - 2.1, ny * 2.6 + 1.5, 4, 419);
            double cloudA = fbm2D(sx + warpX * 1.15, sy + warpY * 1.15, 5, 523);
            double cloudB = ridgedFbm2D(nx * 3.1 + warpX * 0.8, ny * 3.8 + warpY * 0.8, 4, 617);

            // Concentric vaulted storm rings & dramatic billowing Doré tempest clouds
            double vaultRings = 0.5 + 0.5 * std::sin(rSun * 14.5 + cloudA * 3.4);
            double billow = smoothstep(-0.35, 0.55, cloudA) * 0.55 + cloudB * vaultRings * 0.48;
            double stormCloud = clamp01(0.18 + 0.72 * billow);

            // Eclipsed Dark Sun with blazing crisp white corona ring!
            double eclipseCore = smoothstep(0.105, 0.128, rSun);
            double coronaRing = std::exp(-std::pow((rSun - 0.142) / 0.036, 2.0)) * 0.98
                                + std::exp(-std::pow((rSun - 0.16) / 0.17, 2.0)) * 0.38;

            // Crepuscular light rays radiating from the eclipse AND rising from the burning abyss below
            double rayNoise = 0.5 + 0.5 * std::sin(angSun * 16.0 + cloudA * 2.2);
            double eclipseRays = rayNoise * std::exp(-rSun * 1.55) * 0.28 * eclipseCore;

            // Rising blazing abyssal glow from bottom center
            double pitDx = nx;
            double pitDy = (ny + 0.34) * 1.1;
            double rPit = std::hypot(pitDx, pitDy);
            double pitAngle = std::atan2(ny + 0.55, nx);
            double pitRays = std::pow(0.5 + 0.5 * std::sin(pitAngle * 11.0 + warpX * 1.4), 2.0);
            double risingGlow = std::exp(-rPit * 1.45) * (0.72 + 0.28 * pitRays) * smoothstep(0.48, -0.35, ny);

            // Gentle corner framing that keeps billowing Doré clouds richly engraved in upper corners
            double topDark = smoothstep(0.45, 1.25, std::hypot(nx * 0.85, (ny - 0.22) * 0.88));

            double tone = (stormCloud * 0.62 + coronaRing + eclipseRays + risingGlow) * eclipseCore;
            tone *= lerp(1.0, 0.54, topDark);

            double heat = clamp01(risingGlow * 1.25 + coronaRing * 0.85);
            return {clamp01(tone), heat};
        };

        // Archival plate frame border thickness
        const int outerRule = std::max(2, static_cast<int>(std::round(3.0 * pxScale)));
        const int innerRuleGap = std::max(4, static_cast<int>(std::round(8.0 * pxScale)));
        const int innerRule = std::max(1, static_cast<int>(std::round(1.5 * pxScale)));

        #pragma omp parallel for schedule(dynamic, 16)
        for (int y = 0; y < H; ++y) {
            size_t rowOff = static_cast<size_t>(y) * static_cast<size_t>(W);
            for (int x = 0; x < W; ++x) {
                size_t idx = rowOff + static_cast<size_t>(x);

                // Check archival plate border & margin
                if (opt.drawBorder && (x < innerX0 || x >= innerX1 || y < innerY0 || y >= innerY1)) {
                    out.mask[idx] = 0;
                    float bg = opt.lightMargin ? 1.0f : 0.0f;

                    int dLeft = innerX0 - x;
                    int dRight = x - (innerX1 - 1);
                    int dTop = innerY0 - y;
                    int dBot = y - (innerY1 - 1);
                    int distOut = std::max({dLeft, dRight, dTop, dBot});

                    bool onInnerRule = (distOut >= 1 && distOut <= innerRule);
                    bool onOuterRule = (distOut >= innerRule + innerRuleGap &&
                                        distOut <= innerRule + innerRuleGap + outerRule);

                    if (onInnerRule || onOuterRule) {
                        float lineTone = opt.lightMargin ? 0.0f : 0.92f;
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

                out.mask[idx] = 1;

                double nx = (static_cast<double>(x - innerX0) / innerW) * 2.0 - 1.0;
                double ny = 1.0 - (static_cast<double>(y - innerY0) / innerH) * 2.0;

                const auto& p = gbuf[idx];
                double tone = 0.0;
                double heat = 0.0;

                if (p.partId == 0) {
                    auto [skyT, skyH] = evalTempestSky(nx, ny);
                    tone = skyT;
                    heat = skyH;
                } else {
                    Vec3 wp(p.wx, p.wy, p.wz);
                    Vec3 viewDir = normalize(camPos - wp);
                    Vec3 N(p.nx, p.ny, p.nz);
                    if (dot(N, viewDir) < 0.0) N = -N;
                    N = normalize(N);

                    double aoTerm = ao[idx];
                    MaterialId mat = static_cast<MaterialId>(p.material);

                    double microDetail = 0.0;
                    if (mat == MaterialId::BasaltRock) {
                        double strata = fbm2D(wp.x * 1.4, wp.y * 5.2 + wp.z * 0.5, 4, 811);
                        double cracks = ridgedFbm2D(wp.x * 2.8 + wp.z * 1.8, wp.y * 2.1, 4, 919);
                        microDetail = 0.14 * strata + 0.13 * (cracks - 0.5);
                        N = normalize(N + Vec3(0.0, 0.24 * strata, 0.16 * (cracks - 0.5)));
                    } else if (mat == MaterialId::GothicStone) {
                        double courseY = wp.y * 5.4;
                        int row = static_cast<int>(std::floor(courseY));
                        double fy = courseY - std::floor(courseY);
                        double courseX = (wp.x + wp.z * 0.7) * 2.7 + (row & 1) * 0.5;
                        double fx = courseX - std::floor(courseX);
                        double mortar = (fy < 0.09 || fx < 0.07) ? -0.18 : 0.0;
                        double stoneVar = 0.06 * fbm2D(wp.x * 3.0, wp.y * 3.0 + wp.z, 3, 555);
                        microDetail = mortar + stoneVar;
                    }

                    Vec3 toPit1 = pitLightPos - wp;
                    double dPit1 = toPit1.length();
                    Vec3 lPit1 = toPit1 / std::max(0.2, dPit1);
                    double atten1 = 1.0 / (1.0 + 0.022 * dPit1 * dPit1);

                    Vec3 toPit2 = bridgePitPos - wp;
                    double dPit2 = toPit2.length();
                    Vec3 lPit2 = toPit2 / std::max(0.2, dPit2);
                    double atten2 = 1.0 / (1.0 + 0.042 * dPit2 * dPit2);

                    double diffPit1 = clamp01((dot(N, lPit1) + 0.18) / 1.18) * atten1 * 2.15;
                    double diffPit2 = clamp01((dot(N, lPit2) + 0.16) / 1.16) * atten2 * 1.65;

                    double diffSky = clamp01((dot(N, eclipseDir) + 0.12) / 1.12);
                    double ndv = clamp01(dot(N, viewDir));
                    double fresnel = std::pow(1.0 - ndv, 2.5);
                    double rimLight = fresnel * (0.24 + 0.58 * clamp01(diffPit1 + diffPit2) + 0.25 * diffSky);

                    Vec3 halfPit = normalize(lPit1 + viewDir);
                    double spec = std::pow(clamp01(dot(N, halfPit)), 24.0) * atten1;

                    double edgeAccent = 0.0;
                    {
                        double maxDz = 0.0;
                        bool hitSky = false;
                        const int dx[4] = {-1, 1, 0, 0};
                        const int dy[4] = {0, 0, -1, 1};
                        for (int k = 0; k < 4; ++k) {
                            int sx = x + dx[k] * edgeRad;
                            int sy = y + dy[k] * edgeRad;
                            if (sx < innerX0 || sx >= innerX1 || sy < innerY0 || sy >= innerY1) continue;
                            const auto& q = gbuf[static_cast<size_t>(sy) * static_cast<size_t>(W) + static_cast<size_t>(sx)];
                            if (q.partId == 0) hitSky = true;
                            else if (q.partId != p.partId && q.z > p.z + 0.12f) {
                                maxDz = std::max(maxDz, static_cast<double>(q.z - p.z));
                            }
                        }
                        if (hitSky || maxDz > 0.15) {
                            edgeAccent = 1.0;
                        }
                    }

                    switch (mat) {
                        case MaterialId::BasaltRock: {
                            double fireLit = diffPit1 * 0.92 + diffPit2 * 0.80;
                            double totalLit = 0.04 + fireLit * 0.62 + diffSky * 0.16 + rimLight * 0.36 + spec * 0.16;
                            tone = (totalLit + microDetail) * lerp(0.22, 1.0, aoTerm);
                            double fgDarken = smoothstep(5.0, 9.8, static_cast<double>(p.z));
                            tone *= lerp(0.55, 1.0, fgDarken);
                            heat = clamp01(fireLit * 0.85);
                            break;
                        }
                        case MaterialId::GothicStone: {
                            // Brooding dark obsidian-granite Gothic cathedrals lit fiercely on chasm-facing edges
                            double fireLit = diffPit1 * 0.88 + diffPit2 * 0.72;
                            // Subtle upward lava bounce on the foreground Gothic bridge masonry
                            double bridgeBounce = smoothstep(-5.0, -1.5, wp.z) * 0.14 * clamp01(0.45 + 0.55 * N.z);
                            double sideFalloff = lerp(1.0, 0.62, smoothstep(1.4, 5.4, std::abs(wp.x)));
                            double totalLit = (0.055 + fireLit * 0.52 + bridgeBounce + diffSky * 0.18 + rimLight * 0.40) * sideFalloff;
                            tone = (totalLit + microDetail) * lerp(0.24, 1.0, aoTerm);
                            if (edgeAccent > 0.5) {
                                tone = std::min(1.0, tone + 0.18 * clamp01(fireLit + diffSky + bridgeBounce));
                            }
                            heat = clamp01(fireLit * 0.82 + bridgeBounce * 1.4);
                            break;
                        }
                        case MaterialId::IronChain: {
                            double fireLit = diffPit1 * 1.15 + diffPit2 * 1.25;
                            double totalLit = 0.03 + fireLit * 0.50 + rimLight * 0.68 + spec * 0.90;
                            tone = totalLit * lerp(0.35, 1.0, aoTerm);
                            heat = clamp01(fireLit * 0.92);
                            break;
                        }
                        case MaterialId::DeadWood: {
                            double fireLit = diffPit1 * 0.85 + diffPit2 * 1.05;
                            tone = (0.025 + fireLit * 0.24 + rimLight * 0.58) * lerp(0.4, 1.0, aoTerm);
                            heat = clamp01(fireLit);
                            break;
                        }
                        case MaterialId::Figure: {
                            tone = 0.02 + rimLight * 0.32;
                            heat = 0.25;
                            break;
                        }
                        case MaterialId::FireWindow: {
                            // Blazing white-hot furnace lancet windows cutting through dark cathedral stone!
                            double flicker = 0.92 + 0.08 * fbm2D(wp.x * 6.0, wp.y * 6.0, 2, 73);
                            tone = clamp01(1.0 * flicker);
                            heat = 1.0;
                            break;
                        }
                        case MaterialId::Lava: {
                            // Intricate domain-warped incandescent magma fissures weaving between dark basalt crust
                            double warpA = fbm2D(wp.x * 0.85, wp.z * 0.65, 3, 211) * 1.25;
                            double warpB = fbm2D(wp.x * 0.85 + 4.1, wp.z * 0.65 - 2.3, 3, 223) * 1.25;
                            double veins = ridgedFbm2D(wp.x * 1.15 + warpA, wp.z * 0.85 + warpB, 5, 333);
                            double fineVeins = ridgedFbm2D(wp.x * 2.4 - warpB * 0.6, wp.z * 1.9 + warpA * 0.6, 3, 349);
                            double crust = fbm2D(wp.x * 1.3 + warpA * 0.5, wp.z * 1.1, 3, 377);
                            double channelGlow = std::exp(-wp.x * wp.x / 5.5);
                            double magma = smoothstep(0.34, 0.78, veins * 0.78 + fineVeins * 0.28 + 0.14 * channelGlow - 0.18 * crust);
                            double fallBoost = (p.extra < 0.95f) ? 0.36 : 0.0;
                            tone = clamp01(0.08 + 0.94 * magma + fallBoost);
                            heat = 1.0;
                            break;
                        }
                    }

                    // Atmospheric perspective: glowing volcanic mist rising out of the abyssal chasm!
                    double dist = static_cast<double>(p.z);
                    double fogFactor = smoothstep(7.2, 24.5, dist);
                    double pitMistHeight = smoothstep(4.2, -3.6, wp.y);
                    double pitMistCenter = std::exp(-wp.x * wp.x / 20.0);
                    double mistStrength = clamp01(fogFactor * (0.28 + 0.62 * pitMistHeight * pitMistCenter));

                    double mistNoise = 0.84 + 0.32 * fbm2D(nx * 4.2, ny * 4.8 + dist * 0.1, 3, 909);
                    double mistTone = clamp01((0.20 + 0.72 * pitMistHeight * pitMistCenter) * mistNoise);
                    double mistHeat = clamp01(0.45 + 0.55 * pitMistHeight);

                    if (mat != MaterialId::Lava && mat != MaterialId::FireWindow) {
                        tone = lerp(tone, mistTone, mistStrength);
                        heat = lerp(heat, mistHeat, mistStrength);
                    }
                }

                // Add subtle drifting luminous ember sparks in front of midground/background
                if (p.partId == 0 || p.z > 6.5f) {
                    for (const auto& em : embers) {
                        double d = std::hypot(nx - em.nx, (ny - em.ny) * 1.25);
                        if (d < em.rad) {
                            double spark = (1.0 - d / em.rad) * em.intensity;
                            tone = std::max(tone, clamp01(tone + spark * 0.95));
                            heat = 1.0;
                        }
                    }
                }

                // Dramatic Doré chiaroscuro contrast curve tuned for razor-sharp high-DPI dithering
                auto doreCurve = [](double x) -> double {
                    x = clamp01(x);
                    // Deep rich obsidian blacks with luminous glowing highlights
                    double g = std::pow(x, 1.06);
                    double s = g * g * (3.0 - 2.0 * g);
                    return clamp01(lerp(g, s, 0.45));
                };

                double finalTone = doreCurve(tone);

                if (opt.colorMode) {
                    Vec3 col = infernalColorRamp(finalTone, heat);
                    out.rgb[idx * 3 + 0] = static_cast<float>(clamp01(col.x));
                    out.rgb[idx * 3 + 1] = static_cast<float>(clamp01(col.y));
                    out.rgb[idx * 3 + 2] = static_cast<float>(clamp01(col.z));
                } else {
                    float v = static_cast<float>(finalTone);
                    out.rgb[idx * 3 + 0] = v;
                    out.rgb[idx * 3 + 1] = v;
                    out.rgb[idx * 3 + 2] = v;
                }
            }
        }

        return out;
    }
};

} // 
