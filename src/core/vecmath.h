#ifndef VXS_VECMATH_H
#define VXS_VECMATH_H

#include <math.h>
#include <stdint.h>

typedef struct { float x, y, z; } Vec3;
typedef struct { float x, y, z, w; } Quat;
typedef struct { float m[16]; } Mat4; /* column-major, OpenGL layout */

static inline Vec3 v3(float x, float y, float z) { Vec3 v = { x, y, z }; return v; }
static inline Vec3 v3_add(Vec3 a, Vec3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline Vec3 v3_sub(Vec3 a, Vec3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline Vec3 v3_scale(Vec3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline Vec3 v3_neg(Vec3 a) { return v3(-a.x, -a.y, -a.z); }
static inline float v3_dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline Vec3 v3_cross(Vec3 a, Vec3 b) {
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static inline float v3_len2(Vec3 a) { return v3_dot(a, a); }
static inline float v3_len(Vec3 a) { return sqrtf(v3_len2(a)); }
static inline Vec3 v3_norm(Vec3 a) {
    float l = v3_len(a);
    if (l < 1e-9f) return v3(0, 0, 0);
    return v3_scale(a, 1.0f / l);
}
static inline Vec3 v3_lerp(Vec3 a, Vec3 b, float t) {
    return v3(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t);
}
static inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

Quat quat_identity(void);
Quat quat_from_axis_angle(Vec3 axis, float radians);
Quat quat_mul(Quat a, Quat b);
Quat quat_norm(Quat q);
Quat quat_conj(Quat q);
Vec3 quat_rotate(Quat q, Vec3 v);
/* Integrate angular velocity (world frame, rad/s) over dt. */
Quat quat_integrate(Quat q, Vec3 omega, float dt);
void quat_to_axes(Quat q, Vec3 *right, Vec3 *up, Vec3 *forward);

Mat4 mat4_identity(void);
Mat4 mat4_mul(Mat4 a, Mat4 b);
Mat4 mat4_perspective(float fovy_rad, float aspect, float znear, float zfar);
Mat4 mat4_from_quat_pos(Quat q, Vec3 pos);
Mat4 mat4_ortho(float l, float r, float b, float t, float n, float f);
Vec3 mat4_transform_point(Mat4 m, Vec3 p);

/* Small deterministic RNG (xorshift32) so tests are reproducible. */
typedef struct { uint32_t s; } Rng;
static inline uint32_t rng_next(Rng *r) {
    uint32_t x = r->s ? r->s : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    r->s = x;
    return x;
}
static inline float rng_float(Rng *r) { return (rng_next(r) >> 8) * (1.0f / 16777216.0f); }
static inline float rng_range(Rng *r, float lo, float hi) { return lo + rng_float(r) * (hi - lo); }

#endif
