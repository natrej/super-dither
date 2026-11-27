#pragma once

#include "../math3d.hpp"
#include "../mesh_primitives.hpp"
#include "../scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace super_dither::scenes {

struct MoonSeaConfig {
    uint64_t seed = 18182026; // Caspar David Friedrich homage
    bool drawBorder = true;
};

inline Scene buildMoonSeaScene(const MoonSeaConfig& cfg = {}) {
    enum MatIdx : uint16_t {
        MAT_OCEAN = 0,
        MAT_SEA_ROCK = 1,
        MAT_SHIP_HULL = 2,
        MAT_SHIP_SAIL = 3,
        MAT_LANTERN = 4,
        MAT_BIRD = 5
    };

    Scene scene;
    scene.name = "moon";

    Rng rng(cfg.seed);
    uint16_t nextPartId = 1;
    Mesh& mesh = scene.mesh;

    // 1. High-resolution 3D Sculpted Midnight Ocean Surface (rolling swells + cross-waves)
    {
        auto evalOceanHeight = [](double x, double z) -> double {
            // Distance attenuation keeps the distant horizon razor-clean while foreground swells roll dramatically
            double nearFade = smoothstep(-58.0, -4.0, z);
            double w1 = 0.24 * std::sin(z * 0.62 + x * 0.14 + 0.5 * std::sin(x * 0.22));
            double w2 = 0.14 * std::sin(z * 1.18 - x * 0.42 + 1.3);
            double w3 = 0.08 * std::sin(z * 2.15 + x * 0.85 - 0.7);
            double w4 = 0.045 * std::cos(z * 3.60 - x * 1.35 + 0.4);
            double chop = 0.11 * fbm2D(x * 0.45, z * 0.55, 3, 901);
            // Slight trochoidal sharpening on wave crests
            double raw = w1 + w2 + w3 + w4 + chop;
            return nearFade * (raw + 0.18 * raw * std::abs(raw));
        };

        // Non-uniform Z spacing packs high geometric resolution near foreground/midground while reaching horizon (-62)
        const int nz = 190;
        const int nx = 160;
        uint16_t oceanId = nextPartId++;

        prim::addParametricPatch(
            mesh, nz, nx, MAT_OCEAN, oceanId, 0.0,
            [=](double u, double v) -> Vec3 {
                // u: 0 (near camera z=+4.8) -> 1 (far horizon z=-62.0)
                double z = lerp(4.8, -62.0, std::pow(u, 1.75));
                double halfW = lerp(5.2, 42.0, std::pow(u, 1.35));
                double x = (v - 0.5) * 2.0 * halfW;
                double y = evalOceanHeight(x, z);
                return {x, y, z};
            });
    }

    // 2. Foreground Coastal Basalt Rocks & Distant Sea-Stack Silhouette
    {
        auto addSeaCrag = [&](const Vec3& center, double rx, double ry, double rz, uint32_t seed, int nu, int nv) {
            prim::addParametricPatch(
                mesh, nu, nv, MAT_SEA_ROCK, nextPartId++, 0.0,
                [=](double u, double v) -> Vec3 {
                    double theta = u * PI * 0.62;
                    double phi = v * TWO_PI;
                    double st = std::sin(theta), ct = std::cos(theta);
                    double crag = 0.58 + 0.68 * ridgedFbm2D(std::cos(phi) * 2.1 + seed * 0.13,
                                                            std::sin(phi) * 2.1 + u * 2.6, 5, seed);
                    double ledge = 0.08 * std::sin(u * PI * 7.0);
                    return {
                        center.x + rx * st * std::cos(phi) * (crag + ledge),
                        center.y + ry * ct * crag,
                        center.z + rz * st * std::sin(phi) * crag
                    };
                });
        };

        // Dramatic lone jagged sea-stack & coastal reef on the distant left horizon
        addSeaCrag({-8.2, -0.6, -28.0}, 3.6, 4.4, 2.8, 521, 30, 36);
        addSeaCrag({-11.8, -0.8, -32.0}, 4.8, 2.9, 3.2, 541, 24, 28);
        addSeaCrag({-5.4, -0.4, -26.5}, 1.35, 1.85, 1.15, 557, 18, 22);

        // Low distant misty cape jutting in softly from far right horizon
        addSeaCrag({13.5, -0.9, -38.0}, 7.2, 2.5, 3.8, 613, 24, 28);
    }

    // 3. Lone Tall-Masted Sailing Ship gliding along the shimmering edge of the moon-path
    {
        const Vec3 shipOrigin(2.55, 0.06, -15.5);
        const double shipYaw = -0.34; // angled gracefully across the waves toward the moon-path
        const double shipRoll = 0.06; // gentle heel in the midnight breeze
        const double scale = 0.92;

        auto toShip = [&](const Vec3& local) -> Vec3 {
            Vec3 p = rotateZ(local * scale, shipRoll);
            p = rotateY(p, shipYaw);
            return shipOrigin + p;
        };

        // Sculpted curved wooden ship hull (double-ended schooner/barque profile)
        uint16_t hullId = nextPartId++;
        prim::addParametricPatch(
            mesh, 26, 20, MAT_SHIP_HULL, hullId, 0.0,
            [&](double u, double v) -> Vec3 {
                // u: stern (-1) to bow (+1), v: keel (0) to gunwale (1) across both sides
                double s = -1.0 + 2.0 * u; // [-1, 1] along ship length
                double side = (v < 0.5) ? -1.0 : 1.0;
                double hFrac = std::abs(v - 0.5) * 2.0; // 0 = keel, 1 = rail

                // Graceful sheer line (bow & stern sweep upward!)
                double sheer = 0.18 * s * s + 0.10 * smoothstep(0.4, 1.0, s);
                double beamProfile = std::pow(std::max(0.0, 1.0 - s * s), 0.62);
                double halfBeam = 0.34 * beamProfile * std::pow(hFrac, 0.55);
                double x = s * 1.48;
                double y = lerp(-0.22, 0.30 + sheer, hFrac);
                double z = side * halfBeam;
                return toShip({x, y, z});
            });

        // Graceful angled bowsprit spar extending forward over the waves
        prim::addTube(
            mesh, 8, 6, MAT_SHIP_HULL, nextPartId++, 0.0,
            [&](double t) { return toShip(lerp(Vec3(1.25, 0.42, 0.0), Vec3(2.35, 0.72, 0.0), t)); },
            [](double t) { return lerp(0.042, 0.016, t); });

        // Main mast, fore mast, and mizzen mast with yards
        auto addMast = [&](double mx, double height, double rBase) {
            uint16_t mId = nextPartId++;
            prim::addTube(
                mesh, 10, 8, MAT_SHIP_HULL, mId, 0.0,
                [&](double t) { return toShip({mx - 0.06 * t, 0.24 + height * t, 0.0}); },
                [=](double t) { return lerp(rBase, rBase * 0.38, t); });
        };

        addMast( 0.05, 3.15, 0.046); // tall mainmast
        addMast( 0.76, 2.55, 0.038); // foremast
        addMast(-0.72, 2.15, 0.034); // mizzenmast

        // Billowing curved square sails & jib sails catching luminous moonlight!
        auto addBillowingSail = [&](double xCenter, double yBot, double yTop,
                                    double widthBot, double widthTop, double billowZ, double yawLocal) {
            uint16_t sailId = nextPartId++;
            prim::addParametricPatch(
                mesh, 18, 16, MAT_SHIP_SAIL, sailId, 0.0,
                [=](double u, double v) -> Vec3 {
                    // u: bottom (0) to top (1), v: left (-1) to right (+1)
                    double w = lerp(widthBot, widthTop, u) * 0.5;
                    double lx = v * w;
                    double ly = lerp(yBot, yTop, u);
                    // Graceful wind-filled belly curve
                    double belly = billowZ * std::sin(u * PI * 0.94 + 0.03) * (1.0 - 0.78 * v * v);
                    // Subtle horizontal reef-seam ripples
                    double seam = 0.012 * std::sin(u * PI * 8.0);
                    Vec3 p = rotateY({lx, ly, belly + seam}, yawLocal);
                    return toShip(p + Vec3(xCenter, 0.0, 0.0));
                },
                true);

            // Wooden yardarm spar along top of sail
            prim::addTube(
                mesh, 6, 6, MAT_SHIP_HULL, nextPartId++, 0.0,
                [=](double t) {
                    Vec3 p = rotateY({lerp(-widthTop * 0.56, widthTop * 0.56, t), yTop + 0.02, 0.0}, yawLocal);
                    return toShip(p + Vec3(xCenter, 0.0, 0.0));
                },
                [](double t) { return 0.026 * (1.0 - 0.35 * std::abs(t - 0.5) * 2.0); });
        };

        // Mainmast tier of 3 billowing sails
        addBillowingSail( 0.02, 0.72, 1.62, 1.15, 0.98, 0.30, 0.16);
        addBillowingSail(-0.01, 1.72, 2.48, 0.94, 0.74, 0.24, 0.16);
        addBillowingSail(-0.04, 2.56, 3.10, 0.68, 0.44, 0.18, 0.16);

        // Foremast tier of 2 billowing sails
        addBillowingSail( 0.74, 0.78, 1.56, 0.92, 0.78, 0.24, 0.22);
        addBillowingSail( 0.71, 1.64, 2.34, 0.72, 0.52, 0.19, 0.22);

        // Mizzen aft gaff sail (triangular/trapezoidal)
        addBillowingSail(-0.88, 0.68, 1.98, 0.76, 0.34, 0.20, 0.08);

        // Sweeping triangular foresail / jib billowing off the bowsprit
        prim::addParametricPatch(
            mesh, 16, 12, MAT_SHIP_SAIL, nextPartId++, 0.0,
            [&](double u, double v) -> Vec3 {
                // v in [0, 1] across jib height, u in [0, 1] from forestay to clew
                Vec3 head(0.72, 2.55, 0.0);
                Vec3 tack(2.28, 0.72, 0.0);
                Vec3 clew(1.15, 0.78, 0.28);
                Vec3 pStay = lerp(tack, head, v);
                Vec3 pOut = lerp(clew, head, v);
                Vec3 p = lerp(pStay, pOut, u);
                double belly = 0.18 * std::sin(u * PI) * std::sin(v * PI);
                p.z += belly;
                return toShip(p);
            });

        // Tiny warm glowing stern lantern on the ship!
        prim::addEllipsoid(mesh, toShip({-1.36, 0.56, 0.0}),
                           Vec3(0.06, 0, 0), Vec3(0, 0.08, 0), Vec3(0, 0, 0.06),
                           6, 8, MAT_LANTERN, nextPartId++, 1.0);
    }

    // 4. Tiny Nocturnal Seabirds Gliding Across the Moon's Misty Halo
    {
        const double birds[7][5] = {
            {-2.4,  6.2, -18.0, 0.44,  0.18},
            {-1.6,  6.8, -19.5, 0.36, -0.10},
            {-3.3,  5.5, -17.0, 0.38,  0.22},
            { 2.2,  6.5, -20.0, 0.42,  0.12},
            { 3.1,  5.9, -18.5, 0.34, -0.14},
            { 1.4,  7.4, -22.0, 0.32,  0.20},
            {-0.8,  5.6, -21.0, 0.30,  0.08}
        };
        for (const auto& bd : birds) {
            Vec3 center(bd[0], bd[1], bd[2]);
            double span = bd[3], flap = bd[4];
            uint16_t bId = nextPartId++;
            for (int side = -1; side <= 1; side += 2) {
                const int segs = 6;
                for (int i = 0; i < segs; ++i) {
                    double t0 = static_cast<double>(i) / segs, t1 = static_cast<double>(i + 1) / segs;
                    auto lead = [&](double t) -> Vec3 {
                        return center + Vec3(side * span * t, span * (0.26 * std::sin(t * PI * 0.85) + flap * t * t), 0.0);
                    };
                    auto trail = [&](double t) -> Vec3 {
                        Vec3 l = lead(t);
                        return l - Vec3(0.0, span * 0.14 * (1.0 - 0.72 * t), 0.0);
                    };
                    Vec3 a = lead(t0), b = lead(t1), c = trail(t1), d = trail(t0);
                    Vec3 n = normalize(cross(b - a, c - a));
                    uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
                    mesh.vertices.push_back({a, n, t0, 1, 0});
                    mesh.vertices.push_back({b, n, t1, 1, 0});
                    mesh.vertices.push_back({c, n, t1, 0, 0});
                    mesh.vertices.push_back({d, n, t0, 0, 0});
                    mesh.triangles.push_back({base, base + 1, base + 2, MAT_BIRD, bId});
                    mesh.triangles.push_back({base, base + 2, base + 3, MAT_BIRD, bId});
                }
            }
        }
    }

    // 5. Camera, Moonlight, Engraving Config & Nocturnal Shin-Hanga Color Ramp
    scene.camera.mode = CameraMode::LookAt;
    scene.camera.position = {0.0, 2.6, 8.0};
    scene.camera.target = {0.0, 4.35, -30.0}; // places ocean horizon gracefully at ~40% height (golden ratio)
    scene.camera.up = {0.0, 1.0, 0.0};
    scene.camera.vFovDeg = 46.0;
    scene.camera.nearPlane = 0.45;

    const Vec3 moonDir = normalize(Vec3(0.0, 0.34, -0.94));
    const Vec3 skyFill = normalize(Vec3(-0.35, 0.85, 0.38));

    scene.lights = {
        {LightType::Directional, moonDir, 1.0, 0.15, 0.0, 1.0, 1.0},
        {LightType::Directional, skyFill, 0.18, 0.35, 0.0, 0.0, 0.2}
    };

    scene.engraving.drawBorder = cfg.drawBorder;
    scene.engraving.contourBoundary = 0.0;
    scene.engraving.contourOverlap = 0.0;
    scene.engraving.aoRadiusMin = 4.0;
    scene.engraving.aoRadiusMax = 38.0;
    scene.engraving.aoSamples = 16;
    scene.engraving.aoStrength = 0.65;
    scene.engraving.aoScaleWithDepth = true;
    scene.engraving.sCurveStrength = 0.42;
    scene.engraving.toneGamma = 1.04;

    // Nocturnal moonlight color ramp (used in multi-color moonlight/risograph palettes)
    auto moonlightColorRamp = [](double t, double silverBias = 0.0) -> Vec3 {
        double g = std::pow(clamp01(t), 1.04);
        double s = g * g * (3.0 - 2.0 * g);
        double c = clamp01(lerp(g, s, 0.42));
        double h = clamp01(c + silverBias * 0.06);
        Vec3 c0(0.03, 0.05, 0.10); // deep abyssal navy
        Vec3 c1(0.08, 0.14, 0.26); // midnight Prussian indigo
        Vec3 c2(0.18, 0.30, 0.46); // twilight slate blue
        Vec3 c3(0.40, 0.56, 0.70); // silvery sea-mist blue
        Vec3 c4(0.74, 0.84, 0.90); // pale lunar silver
        Vec3 c5(0.98, 0.96, 0.91); // incandescent moonlit pearl
        if (h < 0.22) return lerp(c0, c1, h / 0.22);
        if (h < 0.46) return lerp(c1, c2, (h - 0.22) / 0.24);
        if (h < 0.70) return lerp(c2, c3, (h - 0.46) / 0.24);
        if (h < 0.88) return lerp(c3, c4, (h - 0.70) / 0.18);
        return lerp(c4, c5, (h - 0.88) / 0.12);
    };

    // 6. Materials
    scene.materials.resize(6);

    // Sculpted Midnight Ocean with physically-motivated shimmering Mångata moon-path!
    scene.materials[MAT_OCEAN].name = "midnight_ocean";
    scene.materials[MAT_OCEAN].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        const Vec3& wp = in.worldPos;
        // Multi-scale wind-driven capillary ripples perturbed into normal for crisp sparkling moon-path!
        double r1 = fbm2D(wp.x * 1.45, wp.z * 2.65, 4, 1201);
        double r2 = fbm2D(wp.x * 3.80 + 2.1, wp.z * 6.40 - 1.3, 3, 1303);
        double rippleZ = 0.22 * r1 + 0.14 * r2;
        double rippleX = 0.16 * fbm2D(wp.x * 2.40 - 1.7, wp.z * 3.20 + 0.8, 3, 1409);

        Vec3 N = normalize(in.normal + Vec3(rippleX, 0.0, rippleZ));
        Vec3 V = in.viewDir;
        Vec3 H = normalize(moonDir + V);

        double ndv = clamp01(dot(N, V));
        double fresnel = 0.04 + 0.96 * std::pow(1.0 - ndv, 4.2);

        // Two-lobe shimmering lunar glitter path: razor-bright sparkle core + soft silvery sheen envelope
        double ndh = clamp01(dot(N, H));
        double sparkleTight = std::pow(ndh, 95.0) * 1.65;
        double sparkleBroad = std::pow(ndh, 16.0) * 0.58;

        // Concentrate coherent moon-path shimmer along the central azimuth toward the moon
        double pathSpread = lerp(3.4, 7.5, smoothstep(-5.0, -55.0, wp.z));
        double pathEnv = std::exp(-(wp.x * wp.x) / (pathSpread * pathSpread));
        // Horizontal wave-crest sparkle striations (iconic woodblock moon-on-water bands!)
        double shimmerBand = 0.55 + 0.45 * std::sin(wp.z * 2.8 + r1 * 4.5);

        double moonPath = (sparkleTight + sparkleBroad * pathEnv) * (0.65 + 0.55 * shimmerBand);

        // Delicate whitecap foam stipple along sharpest foreground wave crests
        double crestFoam = smoothstep(0.24, 0.46, wp.y + 0.08 * r2) * smoothstep(-24.0, -2.0, wp.z) * 0.36;

        // Deep velvety midnight ocean base lifted subtly by grazing sky reflection
        double skyRefl = (0.04 + 0.22 * fresnel) * (0.45 + 0.55 * pathEnv);
        double tone = clamp01(skyRefl + moonPath + crestFoam) * lerp(0.55, 1.0, in.ao);
        double silver = clamp01(moonPath * 1.2 + crestFoam);
        return SurfaceEvalOutput{tone, moonlightColorRamp(tone, silver), silver, false};
    };

    // Wet Coastal Basalt Rocks with crisp silver moon-rim highlights
    scene.materials[MAT_SEA_ROCK].name = "sea_rock";
    scene.materials[MAT_SEA_ROCK].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double strata = fbm2D(in.worldPos.x * 1.8, in.worldPos.y * 4.6 + in.worldPos.z * 0.9, 4, 811);
        double cracks = ridgedFbm2D(in.worldPos.x * 2.4 + in.worldPos.z * 1.5, in.worldPos.y * 2.2, 3, 919);
        Vec3 N = normalize(in.normal + Vec3(0.12 * strata, 0.18 * strata, 0.14 * (cracks - 0.5)));

        double diffMoon = clamp01((dot(N, moonDir) + 0.15) / 1.15);
        double diffSky = clamp01((dot(N, skyFill) + 0.20) / 1.20);
        double fresnel = std::pow(1.0 - clamp01(dot(N, in.viewDir)), 2.6);
        double spec = std::pow(clamp01(dot(N, normalize(moonDir + in.viewDir))), 26.0);

        // Strong dark silhouette in foreground, grazing silver wet sheen along moon-facing rock ridges!
        double rim = fresnel * (0.28 + 0.62 * diffMoon);
        double tone = (0.025 + diffMoon * 0.30 + diffSky * 0.12 + rim * 0.55 + spec * 0.42 + 0.07 * strata) *
                      lerp(0.22, 1.0, in.ao);
        // Subtle sea-spray wet highlight right near the waterline
        double splash = smoothstep(0.45, -0.05, in.worldPos.y) * smoothstep(22.0, 4.0, in.depth) * 0.14;
        tone = clamp01(tone + splash);
        return SurfaceEvalOutput{tone, moonlightColorRamp(tone, rim), rim, false};
    };

    // Dark silhouetted timber ship hull & rigging catching faint lunar rim
    scene.materials[MAT_SHIP_HULL].name = "ship_hull";
    scene.materials[MAT_SHIP_HULL].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double diffMoon = clamp01((dot(in.normal, moonDir) + 0.15) / 1.15);
        double fresnel = std::pow(1.0 - clamp01(dot(in.normal, in.viewDir)), 2.4);
        double tone = clamp01((0.02 + 0.16 * diffMoon + 0.38 * fresnel) * lerp(0.35, 1.0, in.ao));
        return SurfaceEvalOutput{tone, moonlightColorRamp(tone, 0.1), 0.1, false};
    };

    // Billowing canvas sails translucent & silver-rimmed by the moon behind them!
    scene.materials[MAT_SHIP_SAIL].name = "ship_sail";
    scene.materials[MAT_SHIP_SAIL].customShader = [=](const SurfaceEvalInput& in, const std::vector<Light>&) {
        double diffMoon = clamp01((dot(in.normal, moonDir) + 0.35) / 1.35);
        double fresnel = std::pow(1.0 - clamp01(dot(in.normal, in.viewDir)), 1.9);
        double seam = 0.04 * std::cos(in.v * PI * 6.0);
        // Luminous silver moon-rim along the moonward (left) leech & top edge of each billowing sail
        double moonwardEdge = smoothstep(-0.35, -0.98, in.v) * 0.42 + smoothstep(0.84, 1.0, in.u) * 0.22;
        double tone = clamp01((0.06 + 0.24 * diffMoon + 0.34 * fresnel + seam) * lerp(0.45, 1.0, in.ao) + moonwardEdge);
        return SurfaceEvalOutput{tone, moonlightColorRamp(tone, 0.55), 0.55, false};
    };

    // Warm golden ship stern lantern speck
    scene.materials[MAT_LANTERN].name = "ship_lantern";
    scene.materials[MAT_LANTERN].customShader = [](const SurfaceEvalInput&, const std::vector<Light>&) {
        return SurfaceEvalOutput{1.0, Vec3(1.0, 0.90, 0.62), 1.0, true};
    };

    // Nocturnal seabird silhouettes
    scene.materials[MAT_BIRD].name = "seabird";
    scene.materials[MAT_BIRD].customShader = [=](const SurfaceEvalInput&, const std::vector<Light>&) {
        return SurfaceEvalOutput{0.02, moonlightColorRamp(0.02, 0.0), 0.0, true};
    };

    // 7. Nocturnal Celestial Sky Shader: Telescopic Cratered Full Moon, Soft Halo, Silver-Lined Clouds & Starfield
    scene.skyShader = [=](double nx, double ny, bool /*colorMode*/, bool /*darkBg*/) -> std::pair<double, Vec3> {
        const double moonX = 0.0;
        const double moonY = 0.42;
        const double aspect = 1.25;
        double dx = nx - moonX;
        double dy = (ny - moonY) * aspect;
        double rMoon = std::hypot(dx, dy);
        const double moonRad = 0.235;

        // Soft, realistic nocturnal moon-glow halo (no harsh white ring gap!)
        double distOut = std::max(0.0, rMoon - moonRad);
        double halo = 0.46 * std::exp(-distOut * 5.2)
                      + 0.26 * std::exp(-distOut * 1.85)
                      + 0.11 * std::exp(-distOut * 0.72);

        // Inside the Full Moon disc: rich telescopic lunar maria & crater highlands!
        if (rMoon < moonRad) {
            double lx = dx / moonRad;
            double ly = dy / moonRad;
            double lz = std::sqrt(std::max(0.0, 1.0 - lx * lx - ly * ly));

            double wx = lx * 2.1 + fbm2D(lx * 2.3 + 1.1, ly * 2.3 - 0.8, 3, 711) * 0.55;
            double wy = ly * 2.1 + fbm2D(lx * 2.3 - 1.9, ly * 2.3 + 1.4, 3, 727) * 0.55;
            double mariaNoise = fbm2D(wx, wy, 5, 739);
            double mariaMask = smoothstep(-0.18, 0.36, mariaNoise + 0.16 * lx - 0.14 * ly);
            double craters = ridgedFbm2D(lx * 6.5, ly * 6.5, 4, 751);
            double microCraters = fbm2D(lx * 14.0, ly * 14.0, 3, 769);

            // Soft realistic spherical limb glow (blends cleanly into the atmospheric halo at the limb!)
            double limb = 0.82 + 0.18 * std::pow(lz, 0.45);
            double lunarSurface = lerp(0.56, 1.0, mariaMask) + 0.06 * (craters - 0.5) + 0.04 * microCraters;
            double moonTone = clamp01(lunarSurface * limb);
            // Smooth 2px anti-aliased limb blend right into the outer halo glow
            double discBlend = smoothstep(moonRad, moonRad - 0.006, rMoon);
            double finalMoon = lerp(halo + 0.08, moonTone, discBlend);
            Vec3 moonCol = lerp(Vec3(0.66, 0.73, 0.82), Vec3(0.99, 0.97, 0.91), clamp01((finalMoon - 0.42) / 0.58));
            return {finalMoon, moonCol};
        }

        // Soft glowing sea-horizon mist band near ny ~ -0.18
        double horizonGlow = std::exp(-std::pow((ny + 0.18) / 0.17, 2.0)) * (0.20 + 0.20 * std::exp(-nx * nx * 2.5));

        // Layered drifting nocturnal stratocumulus clouds
        double cloudWarpX = fbm2D(nx * 1.8 + 0.7, ny * 3.6 - 0.4, 3, 821) * 0.55;
        double cloudWarpY = fbm2D(nx * 1.8 - 1.5, ny * 3.6 + 1.2, 3, 839) * 0.25;
        double cloudBase = fbm2D(nx * 1.65 + cloudWarpX, ny * 4.4 + cloudWarpY, 5, 853);
        double cloudWisp = ridgedFbm2D(nx * 2.4 + cloudWarpX * 0.8, ny * 6.2 + cloudWarpY, 4, 877);

        double cloudBandMask = smoothstep(-0.22, 0.05, ny) * (0.42 + 0.58 * smoothstep(0.22, 0.75, rMoon));
        double cloudDensity = smoothstep(-0.08, 0.52, cloudBase * 0.72 + (cloudWisp - 0.42) * 0.48) * cloudBandMask;

        double moonProximity = std::exp(-distOut * 1.55);
        double silverRim = smoothstep(0.12, 0.58, cloudDensity) * smoothstep(0.95, 0.35, cloudDensity) * (0.22 + 0.78 * moonProximity);
        double cloudTone = lerp(0.06, 0.36, moonProximity) * cloudDensity + silverRim * 0.56;

        double zenithDark = smoothstep(-0.15, 0.95, ny);
        double skyBase = lerp(0.11, 0.02, zenithDark);

        // Crisp pinprick stars in the clear upper night sky
        double starLight = 0.0;
        {
            double gx = nx * 95.0;
            double gy = ny * 118.0;
            int ix = static_cast<int>(std::floor(gx));
            int iy = static_cast<int>(std::floor(gy));
            double h = hash2D(ix, iy, 9973);
            if (h > 0.986) {
                double sx = ix + 0.2 + 0.6 * hash2D(ix, iy, 9967);
                double sy = iy + 0.2 + 0.6 * hash2D(ix, iy, 9949);
                double d = std::hypot(gx - sx, gy - sy);
                double starRad = lerp(0.18, 0.36, (h - 0.986) / 0.014);
                if (d < starRad) {
                    double vis = smoothstep(moonRad + 0.06, moonRad + 0.34, rMoon) *
                                 smoothstep(0.45, 0.05, cloudDensity) *
                                 smoothstep(-0.12, 0.18, ny);
                    starLight = (1.0 - d / starRad) * vis * lerp(0.55, 1.0, (h - 0.986) / 0.014);
                }
            }
        }

        double tone = clamp01(skyBase + halo + horizonGlow + cloudTone + starLight);
        double silver = clamp01(halo * 1.15 + silverRim + starLight);
        return {tone, moonlightColorRamp(tone, silver)};
    };

    // 8. Atmospheric Nocturnal Sea-Mist Perspective (softly veiling distant sea-stacks & horizon)
    scene.atmosphereShader = [=](double nx, double ny, double depth, const Vec3& wp,
                                 bool exemptFromFog, double tone, const Vec3& color,
                                 double heat, bool colorMode) -> std::pair<double, Vec3> {
        if (exemptFromFog) return {tone, color};
        double fog = smoothstep(14.0, 56.0, depth);
        double lowMist = smoothstep(5.5, -0.2, wp.y);
        double moonCenter = std::exp(-nx * nx * 2.2);
        double mistStrength = clamp01(fog * (0.28 + 0.52 * lowMist));
        double mistNoise = 0.88 + 0.24 * fbm2D(nx * 3.5, ny * 6.0, 3, 941);
        double mistTone = clamp01((0.14 + 0.34 * moonCenter * lowMist) * mistNoise);
        double outTone = lerp(tone, mistTone, mistStrength);
        double outSilver = lerp(heat, 0.5 * moonCenter, mistStrength);
        Vec3 outCol = colorMode ? moonlightColorRamp(outTone, outSilver) : color;
        return {outTone, outCol};
    };

    return scene;
}

} // namespace super_dither::scenes
