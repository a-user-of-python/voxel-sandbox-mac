#include "core/vecmath.h"

Quat quat_identity(void) { Quat q = { 0, 0, 0, 1 }; return q; }

Quat quat_from_axis_angle(Vec3 axis, float radians) {
    float half = radians * 0.5f;
    float s = sinf(half);
    Vec3 a = v3_norm(axis);
    Quat q = { a.x * s, a.y * s, a.z * s, cosf(half) };
    return q;
}

Quat quat_mul(Quat a, Quat b) {
    Quat q;
    q.x = a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y;
    q.y = a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x;
    q.z = a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w;
    q.w = a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z;
    return q;
}

Quat quat_norm(Quat q) {
    float l = sqrtf(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (l < 1e-9f) return quat_identity();
    q.x /= l; q.y /= l; q.z /= l; q.w /= l;
    return q;
}

Quat quat_conj(Quat q) { Quat r = { -q.x, -q.y, -q.z, q.w }; return r; }

Vec3 quat_rotate(Quat q, Vec3 v) {
    Vec3 u = { q.x, q.y, q.z };
    Vec3 t = v3_scale(v3_cross(u, v), 2.0f);
    return v3_add(v, v3_add(v3_scale(t, q.w), v3_cross(u, t)));
}

Quat quat_integrate(Quat q, Vec3 omega, float dt) {
    float wlen = v3_len(omega);
    if (wlen < 1e-9f) return q;
    Quat dq = quat_from_axis_angle(v3_scale(omega, 1.0f / wlen), wlen * dt);
    return quat_norm(quat_mul(dq, q));
}

void quat_to_axes(Quat q, Vec3 *right, Vec3 *up, Vec3 *forward) {
    if (right) *right = quat_rotate(q, v3(1, 0, 0));
    if (up) *up = quat_rotate(q, v3(0, 1, 0));
    if (forward) *forward = quat_rotate(q, v3(0, 0, 1));
}

Mat4 mat4_identity(void) {
    Mat4 m = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } };
    return m;
}

Mat4 mat4_mul(Mat4 a, Mat4 b) {
    Mat4 r;
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + row] * b.m[c * 4 + k];
            r.m[c * 4 + row] = s;
        }
    return r;
}

Mat4 mat4_perspective(float fovy_rad, float aspect, float znear, float zfar) {
    Mat4 m = { { 0 } };
    float f = 1.0f / tanf(fovy_rad * 0.5f);
    m.m[0] = f / aspect;
    m.m[5] = f;
    m.m[10] = (zfar + znear) / (znear - zfar);
    m.m[11] = -1.0f;
    m.m[14] = (2.0f * zfar * znear) / (znear - zfar);
    return m;
}

Mat4 mat4_from_quat_pos(Quat q, Vec3 pos) {
    Vec3 r = quat_rotate(q, v3(1, 0, 0));
    Vec3 u = quat_rotate(q, v3(0, 1, 0));
    Vec3 f = quat_rotate(q, v3(0, 0, 1));
    Mat4 m = mat4_identity();
    m.m[0] = r.x; m.m[1] = r.y; m.m[2] = r.z;
    m.m[4] = u.x; m.m[5] = u.y; m.m[6] = u.z;
    m.m[8] = f.x; m.m[9] = f.y; m.m[10] = f.z;
    m.m[12] = pos.x; m.m[13] = pos.y; m.m[14] = pos.z;
    return m;
}

Mat4 mat4_ortho(float l, float r, float b, float t, float n, float f) {
    Mat4 m = mat4_identity();
    m.m[0] = 2.0f / (r - l);
    m.m[5] = 2.0f / (t - b);
    m.m[10] = -2.0f / (f - n);
    m.m[12] = -(r + l) / (r - l);
    m.m[13] = -(t + b) / (t - b);
    m.m[14] = -(f + n) / (f - n);
    return m;
}

Vec3 mat4_transform_point(Mat4 m, Vec3 p) {
    float x = m.m[0] * p.x + m.m[4] * p.y + m.m[8] * p.z + m.m[12];
    float y = m.m[1] * p.x + m.m[5] * p.y + m.m[9] * p.z + m.m[13];
    float z = m.m[2] * p.x + m.m[6] * p.y + m.m[10] * p.z + m.m[14];
    float w = m.m[3] * p.x + m.m[7] * p.y + m.m[11] * p.z + m.m[15];
    if (w != 0.0f && w != 1.0f) { x /= w; y /= w; z /= w; }
    return v3(x, y, z);
}
