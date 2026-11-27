#pragma once

#include "math3d.hpp"
#include "scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace super_dither::prim {

// Add a smooth parametric surface grid (nu x nv) with area-weighted vertex normals.
// If centeredV is true, v spans [-1, 1]; otherwise v spans [0, 1].
template <typename EvalFn>
inline void addParametricPatch(Mesh& mesh,
                               int nu,
                               int nv,
                               uint16_t materialId,
                               uint16_t partId,
                               double extraVal,
                               EvalFn evalPos,
                               bool centeredV = false,
                               bool flipNormals = false) {
    const uint32_t baseIdx = static_cast<uint32_t>(mesh.vertices.size());
    const int cols = nv + 1;
    const int rows = nu + 1;

    std::vector<Vec3> pts(static_cast<size_t>(rows * cols));
    std::vector<Vec2> uvs(static_cast<size_t>(rows * cols));

    for (int iu = 0; iu <= nu; ++iu) {
        double u = static_cast<double>(iu) / nu;
        for (int iv = 0; iv <= nv; ++iv) {
            double vFrac = static_cast<double>(iv) / nv;
            double v = centeredV ? (-1.0 + 2.0 * vFrac) : vFrac;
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
            mesh.triangles.push_back({a, b, c, materialId, partId});
            mesh.triangles.push_back({a, c, d, materialId, partId});
        }
    }
}

// Add a parallel-transported 3D tube along an arbitrary centerline curve
template <typename CurveFn, typename RadiusFn>
inline void addTube(Mesh& mesh,
                    int segsAlong,
                    int segsAround,
                    uint16_t materialId,
                    uint16_t partId,
                    double extraVal,
                    CurveFn evalCenter,
                    RadiusFn evalRadius,
                    double ridgeAmp = 0.0,
                    int ridgeCount = 0) {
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

        double baseR = evalRadius(t);
        for (int j = 0; j <= segsAround; ++j) {
            double phi = TWO_PI * static_cast<double>(j) / segsAround;
            double r = baseR;
            if (ridgeAmp > 0.0 && ridgeCount > 0) {
                r *= 1.0 + ridgeAmp * std::cos(phi * ridgeCount + t * 2.5);
            }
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
            mesh.triangles.push_back({a, b, c, materialId, partId});
            mesh.triangles.push_back({a, c, d, materialId, partId});
        }
    }
}

// Add an oriented 3D ellipsoid
inline void addEllipsoid(Mesh& mesh,
                         const Vec3& center,
                         const Vec3& axisU,
                         const Vec3& axisV,
                         const Vec3& axisW,
                         int latSegs,
                         int lonSegs,
                         uint16_t materialId,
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
            mesh.vertices.push_back({center + dir, normalize(dir), u, sp, extraVal});
        }
    }

    for (int i = 0; i < latSegs; ++i) {
        for (int j = 0; j < lonSegs; ++j) {
            uint32_t a = baseIdx + static_cast<uint32_t>(i * stride + j);
            uint32_t b = baseIdx + static_cast<uint32_t>((i + 1) * stride + j);
            uint32_t c = baseIdx + static_cast<uint32_t>((i + 1) * stride + (j + 1));
            uint32_t d = baseIdx + static_cast<uint32_t>(i * stride + (j + 1));
            mesh.triangles.push_back({a, b, c, materialId, partId});
            mesh.triangles.push_back({a, c, d, materialId, partId});
        }
    }
}

// Add a tapered architectural box with crisp per-face normals
inline void addBox(Mesh& mesh,
                   const Vec3& center,
                   const Vec3& size,
                   double yaw,
                   uint16_t materialId,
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
        mesh.triangles.push_back({base, base + 1, base + 2, materialId, partId});
        mesh.triangles.push_back({base, base + 2, base + 3, materialId, partId});
    };

    addQuad(4, 5, 6, 7);
    addQuad(1, 0, 3, 2);
    addQuad(0, 4, 7, 3);
    addQuad(5, 1, 2, 6);
    addQuad(3, 7, 6, 2);
    addQuad(0, 1, 5, 4);
}

// Add a faceted concave spire / pinnacle cone
inline void addSpire(Mesh& mesh,
                     const Vec3& baseCenter,
                     double baseRadius,
                     double height,
                     int sides,
                     uint16_t materialId,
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
            mesh.triangles.push_back({a, b, c, materialId, partId});
            mesh.triangles.push_back({a, c, d, materialId, partId});
        }
    }
}

} // namespace super_dither::prim
