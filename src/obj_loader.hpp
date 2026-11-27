#pragma once

#include "math3d.hpp"
#include "scene.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace super_dither {

struct ObjSceneConfig {
    double yawDeg = 0.0;
    double pitchDeg = 0.0;
    bool drawBorder = false;
};

inline Scene loadObjScene(const std::string& filepath, const ObjSceneConfig& cfg = {}) {
    std::ifstream ifs(filepath);
    if (!ifs) {
        throw std::runtime_error("Failed to open OBJ file: " + filepath);
    }

    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<Vec2> uvs;

    Scene scene;
    scene.name = filepath;
    uint16_t currentPartId = 1;
    bool hasAnyNormals = false;

    auto resolveIndex = [](int idx, size_t count) -> int {
        if (idx > 0) return idx - 1;
        if (idx < 0) return static_cast<int>(count) + idx;
        return -1;
    };

    struct FaceCorner {
        int vi = -1;
        int ti = -1;
        int ni = -1;
    };

    auto parseCorner = [&](const std::string& tok) -> FaceCorner {
        FaceCorner fc;
        size_t s1 = tok.find('/');
        if (s1 == std::string::npos) {
            fc.vi = resolveIndex(std::stoi(tok), positions.size());
            return fc;
        }
        fc.vi = resolveIndex(std::stoi(tok.substr(0, s1)), positions.size());
        size_t s2 = tok.find('/', s1 + 1);
        if (s2 == std::string::npos) {
            std::string tStr = tok.substr(s1 + 1);
            if (!tStr.empty()) fc.ti = resolveIndex(std::stoi(tStr), uvs.size());
            return fc;
        }
        std::string tStr = tok.substr(s1 + 1, s2 - s1 - 1);
        std::string nStr = tok.substr(s2 + 1);
        if (!tStr.empty()) fc.ti = resolveIndex(std::stoi(tStr), uvs.size());
        if (!nStr.empty()) {
            fc.ni = resolveIndex(std::stoi(nStr), normals.size());
            if (fc.ni >= 0) hasAnyNormals = true;
        }
        return fc;
    };

    // Deduplicate identical (vi, ti, ni) vertex tuples when normals are provided,
    // or share position vertices when smooth normals will be computed.
    std::unordered_map<uint64_t, uint32_t> vertCache;

    auto getOrCreateVertex = [&](const FaceCorner& fc) -> uint32_t {
        uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(fc.vi + 1)) << 42) ^
                       (static_cast<uint64_t>(static_cast<uint32_t>(fc.ti + 1)) << 21) ^
                       static_cast<uint64_t>(static_cast<uint32_t>(fc.ni + 1));
        auto it = vertCache.find(key);
        if (it != vertCache.end()) return it->second;

        Vertex v;
        v.pos = positions[static_cast<size_t>(fc.vi)];
        if (fc.ni >= 0 && static_cast<size_t>(fc.ni) < normals.size()) {
            v.normal = normalize(normals[static_cast<size_t>(fc.ni)]);
        }
        if (fc.ti >= 0 && static_cast<size_t>(fc.ti) < uvs.size()) {
            v.u = uvs[static_cast<size_t>(fc.ti)].x;
            v.v = uvs[static_cast<size_t>(fc.ti)].y;
        }
        uint32_t id = static_cast<uint32_t>(scene.mesh.vertices.size());
        scene.mesh.vertices.push_back(v);
        vertCache.emplace(key, id);
        return id;
    };

    std::string line;
    while (std::getline(ifs, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream iss(line);
        std::string tag;
        iss >> tag;
        if (tag == "v") {
            double x = 0, y = 0, z = 0;
            iss >> x >> y >> z;
            positions.emplace_back(x, y, z);
        } else if (tag == "vn") {
            double x = 0, y = 0, z = 0;
            iss >> x >> y >> z;
            normals.emplace_back(x, y, z);
        } else if (tag == "vt") {
            double u = 0, v = 0;
            iss >> u >> v;
            uvs.emplace_back(u, v);
        } else if (tag == "o" || tag == "g") {
            if (!scene.mesh.triangles.empty() && currentPartId < 65000) {
                ++currentPartId;
            }
        } else if (tag == "f") {
            std::vector<uint32_t> poly;
            std::string tok;
            while (iss >> tok) {
                FaceCorner fc = parseCorner(tok);
                if (fc.vi >= 0 && static_cast<size_t>(fc.vi) < positions.size()) {
                    poly.push_back(getOrCreateVertex(fc));
                }
            }
            // Fan triangulate quads and convex N-gons
            for (size_t k = 1; k + 1 < poly.size(); ++k) {
                scene.mesh.triangles.push_back({poly[0], poly[k], poly[k + 1], 0, currentPartId});
            }
        }
    }

    if (scene.mesh.triangles.empty()) {
        throw std::runtime_error("OBJ file contained no renderable faces: " + filepath);
    }

    // Center, normalize to unit radius ~1.6, and apply user yaw/pitch rotation
    Vec3 bMin(1e9, 1e9, 1e9);
    Vec3 bMax(-1e9, -1e9, -1e9);
    for (const auto& v : scene.mesh.vertices) {
        bMin.x = std::min(bMin.x, v.pos.x);
        bMin.y = std::min(bMin.y, v.pos.y);
        bMin.z = std::min(bMin.z, v.pos.z);
        bMax.x = std::max(bMax.x, v.pos.x);
        bMax.y = std::max(bMax.y, v.pos.y);
        bMax.z = std::max(bMax.z, v.pos.z);
    }
    Vec3 center = (bMin + bMax) * 0.5;
    double extent = std::max({bMax.x - bMin.x, bMax.y - bMin.y, bMax.z - bMin.z, 1e-6});
    double normScale = 2.6 / extent;
    double yawRad = cfg.yawDeg * PI / 180.0;
    double pitchRad = cfg.pitchDeg * PI / 180.0;

    for (auto& v : scene.mesh.vertices) {
        Vec3 p = (v.pos - center) * normScale;
        p = rotateY(p, yawRad);
        p = rotateX(p, pitchRad);
        v.pos = p;
        if (hasAnyNormals) {
            Vec3 n = rotateY(v.normal, yawRad);
            n = rotateX(n, pitchRad);
            v.normal = normalize(n);
        }
    }

    if (!hasAnyNormals) {
        scene.mesh.computeSmoothNormals();
    }

    // Configure studio engraving camera, 3-point lighting, and sculptural marble/engraving material
    scene.camera.mode = CameraMode::AutoFrameSpecimen;
    scene.camera.specimenDistance = 6.2;
    scene.camera.marginFraction = 0.09;

    scene.lights = {
        {LightType::Directional, normalize(Vec3(-0.58, 0.68, 0.54)), 0.85, 0.25, 0.0, 0.35, 0.8},
        {LightType::Directional, normalize(Vec3( 0.65, -0.22, 0.50)), 0.24, 0.25, 0.0, 0.0,  0.2},
        {LightType::Directional, normalize(Vec3( 0.15, 0.72, -0.58)), 0.18, 0.30, 0.0, 0.15, 0.4}
    };

    Material sculptural;
    sculptural.name = "engraving_sculpture";
    sculptural.baseTone = 1.0;
    sculptural.ambient = 0.12;
    sculptural.diffuseScale = 0.82;
    sculptural.specPower = 26.0;
    sculptural.specStrength = 0.22;
    sculptural.rimStrength = 0.24;
    sculptural.aoMin = 0.26;
    sculptural.colorDark = {0.14, 0.10, 0.14};
    sculptural.colorMid = {0.72, 0.36, 0.38};
    sculptural.colorLight = {0.97, 0.92, 0.85};
    scene.materials.push_back(sculptural);

    scene.engraving.drawBorder = cfg.drawBorder;
    scene.engraving.contourBoundary = 0.78;
    scene.engraving.contourOverlap = 0.58;
    scene.engraving.contourDepthBias = 0.015;
    scene.engraving.contourSelfOverlapDz = 0.16;
    scene.engraving.aoRadiusMin = 6.0;
    scene.engraving.aoRadiusMax = 52.0;
    scene.engraving.aoSamples = 20;
    scene.engraving.aoStrength = 0.78;
    scene.engraving.aoScaleWithDepth = false;
    scene.engraving.sCurveStrength = 0.44;

    return scene;
}

} // namespace super_dither
