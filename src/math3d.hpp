#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace super_dither {

constexpr double PI = 3.14159265358979323846;
constexpr double TWO_PI = 2.0 * PI;
constexpr double GOLDEN_ANGLE = 2.39996322972865332223; // pi * (3 - sqrt(5))

struct Vec2 {
    double x = 0.0;
    double y = 0.0;

    constexpr Vec2() = default;
    constexpr Vec2(double x_, double y_) : x(x_), y(y_) {}

    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(double s) const { return {x * s, y * s}; }
};

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    constexpr Vec3() = default;
    constexpr Vec3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}

    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(double s) const { return {x / s, y / s, z / s}; }
    Vec3 operator*(const Vec3& o) const { return {x * o.x, y * o.y, z * o.z}; }

    Vec3& operator+=(const Vec3& o) {
        x += o.x;
        y += o.y;
        z += o.z;
        return *this;
    }

    double lengthSq() const { return x * x + y * y + z * z; }
    double length() const { return std::sqrt(lengthSq()); }
};

inline Vec3 operator*(double s, const Vec3& v) { return {v.x * s, v.y * s, v.z * s}; }

inline double dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

inline Vec3 normalize(const Vec3& v) {
    double len = v.length();
    if (len < 1e-12) return {0.0, 1.0, 0.0};
    return v / len;
}

inline double clamp01(double v) {
    return std::clamp(v, 0.0, 1.0);
}

inline double lerp(double a, double b, double t) {
    return a + (b - a) * t;
}

inline Vec3 lerp(const Vec3& a, const Vec3& b, double t) {
    return a + (b - a) * t;
}

inline double smoothstep(double edge0, double edge1, double x) {
    double t = clamp01((x - edge0) / (edge1 - edge0));
    return t * t * (3.0 - 2.0 * t);
}

inline Vec3 rotateAroundAxis(const Vec3& v, const Vec3& axis, double angle) {
    Vec3 k = normalize(axis);
    double c = std::cos(angle);
    double s = std::sin(angle);
    return v * c + cross(k, v) * s + k * (dot(k, v) * (1.0 - c));
}

inline Vec3 rotateX(const Vec3& v, double a) {
    double c = std::cos(a), s = std::sin(a);
    return {v.x, v.y * c - v.z * s, v.y * s + v.z * c};
}

inline Vec3 rotateY(const Vec3& v, double a) {
    double c = std::cos(a), s = std::sin(a);
    return {v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
}

inline Vec3 rotateZ(const Vec3& v, double a) {
    double c = std::cos(a), s = std::sin(a);
    return {v.x * c - v.y * s, v.x * s + v.y * c, v.z};
}

inline uint64_t splitmix64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

inline double hash2D(int ix, int iy, uint32_t seed = 0) {
    uint64_t h = static_cast<uint64_t>(ix) * 374761393ULL +
                 static_cast<uint64_t>(iy) * 668265263ULL +
                 static_cast<uint64_t>(seed) * 1442695040888963407ULL;
    h = splitmix64(h);
    return static_cast<double>(h & 0xFFFFFFFFULL) / 4294967295.0;
}

inline double valueNoise2D(double x, double y, uint32_t seed = 0) {
    int ix = static_cast<int>(std::floor(x));
    int iy = static_cast<int>(std::floor(y));
    double fx = x - ix;
    double fy = y - iy;
    double u = fx * fx * (3.0 - 2.0 * fx);
    double v = fy * fy * (3.0 - 2.0 * fy);

    double a = hash2D(ix, iy, seed);
    double b = hash2D(ix + 1, iy, seed);
    double c = hash2D(ix, iy + 1, seed);
    double d = hash2D(ix + 1, iy + 1, seed);

    return lerp(lerp(a, b, u), lerp(c, d, u), v);
}

inline double fbm2D(double x, double y, int octaves = 5, uint32_t seed = 0) {
    double value = 0.0;
    double amp = 0.5;
    double freq = 1.0;
    for (int i = 0; i < octaves; ++i) {
        value += amp * (valueNoise2D(x * freq, y * freq, seed + static_cast<uint32_t>(i * 97)) * 2.0 - 1.0);
        freq *= 2.04;
        amp *= 0.5;
    }
    return value;
}

inline double ridgedFbm2D(double x, double y, int octaves = 5, uint32_t seed = 0) {
    double sum = 0.0;
    double amp = 0.52;
    double freq = 1.0;
    double weight = 1.0;
    for (int i = 0; i < octaves; ++i) {
        double n = valueNoise2D(x * freq, y * freq, seed + static_cast<uint32_t>(i * 131)) * 2.0 - 1.0;
        double ridge = 1.0 - std::abs(n);
        ridge = ridge * ridge * weight;
        weight = std::clamp(ridge * 1.6, 0.0, 1.0);
        sum += ridge * amp;
        freq *= 2.08;
        amp *= 0.5;
    }
    return clamp01(sum);
}

struct Rng {
    uint64_t state;
    explicit Rng(uint64_t seed = 42) : state(seed) {}

    uint64_t nextU64() {
        state = splitmix64(state);
        return state;
    }

    double uniform(double lo = 0.0, double hi = 1.0) {
        double t = static_cast<double>(nextU64() >> 11) * (1.0 / 9007199254740992.0);
        return lo + (hi - lo) * t;
    }
};

} // namespace super_dither
