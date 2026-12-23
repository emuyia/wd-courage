#pragma once
#include <math.h>

typedef struct {
    float x, y, z;
} Vec3;
typedef struct {
    float m[3][4];
} Matrix34;
typedef struct {
    Vec3 right, up, forward;
} Axes;

static inline Vec3 vec(float x, float y, float z) { return (Vec3){x, y, z}; }

static inline Vec3 add_scaled(Vec3 a, Vec3 b, float k) { return vec(a.x + b.x * k, a.y + b.y * k, a.z + b.z * k); }

static inline Vec3 cross(Vec3 a, Vec3 b) {
    return vec(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

static inline Vec3 normalise(Vec3 a) {
    float length = sqrtf(a.x * a.x + a.y * a.y + a.z * a.z);
    return length > 1e-6f ? vec(a.x / length, a.y / length, a.z / length) : vec(0, 0, -1);
}

static inline Vec3 lerp(Vec3 a, Vec3 b, float k) {
    return vec(a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k);
}

static inline Vec3 direction(Vec3 from, Vec3 to) { return normalise(add_scaled(to, from, -1)); }

static inline Vec3 offset(Vec3 origin, const Axes *axes, float right, float up, float forward) {
    return add_scaled(add_scaled(add_scaled(origin, axes->right, right), axes->up, up), axes->forward, forward);
}

static inline Matrix34 pose_matrix(const Axes *axes, Vec3 position) {
    Vec3 r = axes->right, u = axes->up, f = axes->forward, p = position;
    return (Matrix34){{{r.x, u.x, -f.x, p.x}, {r.y, u.y, -f.y, p.y}, {r.z, u.z, -f.z, p.z}}};
}
