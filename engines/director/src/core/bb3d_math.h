/* Blueberry Director 3D — small vector/matrix helpers (C99, header only).
 * Conventions (see docs/phase01r/agent-b/SCENE_SPECIFICATION.md):
 *   right-handed, Z up, metres, +Y = "into the room" (north), yaw about +Z in degrees,
 *   matrices are column-major float[16] (OpenGL/glTF layout), m[col*4+row]. */
#ifndef BB3D_MATH_H
#define BB3D_MATH_H
#include <math.h>

#ifndef BB3D_PI
#define BB3D_PI 3.14159265358979323846f
#endif
#define BB3D_DEG2RAD(d) ((d) * (BB3D_PI / 180.0f))
#define BB3D_RAD2DEG(r) ((r) * (180.0f / BB3D_PI))

typedef struct { float x, y, z; } v3;
typedef struct { float m[16]; } m4;

static inline v3 v3make(float x, float y, float z) { v3 r; r.x = x; r.y = y; r.z = z; return r; }
static inline v3 v3add(v3 a, v3 b) { return v3make(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline v3 v3sub(v3 a, v3 b) { return v3make(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline v3 v3scale(v3 a, float s) { return v3make(a.x * s, a.y * s, a.z * s); }
static inline v3 v3mul(v3 a, v3 b) { return v3make(a.x * b.x, a.y * b.y, a.z * b.z); }
static inline float v3dot(v3 a, v3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline v3 v3cross(v3 a, v3 b) { return v3make(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }
static inline float v3len(v3 a) { return sqrtf(v3dot(a, a)); }
static inline v3 v3norm(v3 a) { float l = v3len(a); return l > 1e-12f ? v3scale(a, 1.0f / l) : v3make(0, 0, 1); }
static inline v3 v3lerp(v3 a, v3 b, float t) { return v3add(a, v3scale(v3sub(b, a), t)); }

static inline m4 m4identity(void) { m4 r = {{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}}; return r; }
static inline m4 m4mul(m4 a, m4 b) {
    m4 r; int c, k;
    for (c = 0; c < 4; c++) for (k = 0; k < 4; k++)
        r.m[c * 4 + k] = a.m[0 * 4 + k] * b.m[c * 4 + 0] + a.m[1 * 4 + k] * b.m[c * 4 + 1] +
                         a.m[2 * 4 + k] * b.m[c * 4 + 2] + a.m[3 * 4 + k] * b.m[c * 4 + 3];
    return r;
}
static inline m4 m4translate(v3 t) { m4 r = m4identity(); r.m[12] = t.x; r.m[13] = t.y; r.m[14] = t.z; return r; }
static inline m4 m4scale(v3 s) { m4 r = m4identity(); r.m[0] = s.x; r.m[5] = s.y; r.m[10] = s.z; return r; }
static inline m4 m4rotx(float deg) { float c = cosf(BB3D_DEG2RAD(deg)), s = sinf(BB3D_DEG2RAD(deg)); m4 r = m4identity(); r.m[5] = c; r.m[6] = s; r.m[9] = -s; r.m[10] = c; return r; }
static inline m4 m4roty(float deg) { float c = cosf(BB3D_DEG2RAD(deg)), s = sinf(BB3D_DEG2RAD(deg)); m4 r = m4identity(); r.m[0] = c; r.m[2] = -s; r.m[8] = s; r.m[10] = c; return r; }
static inline m4 m4rotz(float deg) { float c = cosf(BB3D_DEG2RAD(deg)), s = sinf(BB3D_DEG2RAD(deg)); m4 r = m4identity(); r.m[0] = c; r.m[1] = s; r.m[4] = -s; r.m[5] = c; return r; }
/* Scene rotation convention: rot = [yaw (about Z), pitch (about X), roll (about Y)], applied
 * as R = Rz(yaw) * Rx(pitch) * Ry(roll) (intrinsic yaw -> pitch -> roll). */
static inline m4 m4trs(v3 t, v3 rot_ypr_deg, v3 s) {
    m4 r = m4mul(m4rotz(rot_ypr_deg.x), m4mul(m4rotx(rot_ypr_deg.y), m4roty(rot_ypr_deg.z)));
    return m4mul(m4translate(t), m4mul(r, m4scale(s)));
}
static inline v3 m4point(m4 a, v3 p) {
    return v3make(a.m[0] * p.x + a.m[4] * p.y + a.m[8] * p.z + a.m[12],
                  a.m[1] * p.x + a.m[5] * p.y + a.m[9] * p.z + a.m[13],
                  a.m[2] * p.x + a.m[6] * p.y + a.m[10] * p.z + a.m[14]);
}
static inline v3 m4dir(m4 a, v3 p) {
    return v3make(a.m[0] * p.x + a.m[4] * p.y + a.m[8] * p.z,
                  a.m[1] * p.x + a.m[5] * p.y + a.m[9] * p.z,
                  a.m[2] * p.x + a.m[6] * p.y + a.m[10] * p.z);
}
/* Camera looks from eye to target; up is +Z unless degenerate. View space: -Z forward, +Y up (GL). */
static inline m4 m4lookat(v3 eye, v3 target, float roll_deg) {
    v3 f = v3norm(v3sub(target, eye));
    v3 up = fabsf(f.z) > 0.999f ? v3make(0, 1, 0) : v3make(0, 0, 1);
    v3 s = v3norm(v3cross(f, up));
    v3 u = v3cross(s, f);
    m4 r = m4identity();
    r.m[0] = s.x; r.m[4] = s.y; r.m[8] = s.z;
    r.m[1] = u.x; r.m[5] = u.y; r.m[9] = u.z;
    r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
    r.m[12] = -v3dot(s, eye); r.m[13] = -v3dot(u, eye); r.m[14] = v3dot(f, eye);
    if (roll_deg != 0.0f) r = m4mul(m4rotz(-roll_deg), r);
    return r;
}
static inline m4 m4perspective(float fovy_deg, float aspect, float zn, float zf) {
    float f = 1.0f / tanf(BB3D_DEG2RAD(fovy_deg) * 0.5f);
    m4 r; int i; for (i = 0; i < 16; i++) r.m[i] = 0;
    r.m[0] = f / aspect; r.m[5] = f; r.m[10] = (zf + zn) / (zn - zf); r.m[11] = -1; r.m[14] = 2 * zf * zn / (zn - zf);
    return r;
}
static inline m4 m4ortho(float l, float rr, float b, float t, float zn, float zf) {
    m4 r = m4identity();
    r.m[0] = 2 / (rr - l); r.m[5] = 2 / (t - b); r.m[10] = -2 / (zf - zn);
    r.m[12] = -(rr + l) / (rr - l); r.m[13] = -(t + b) / (t - b); r.m[14] = -(zf + zn) / (zf - zn);
    return r;
}
static inline void m4xform4(m4 a, v3 p, float out[4]) {
    out[0] = a.m[0] * p.x + a.m[4] * p.y + a.m[8] * p.z + a.m[12];
    out[1] = a.m[1] * p.x + a.m[5] * p.y + a.m[9] * p.z + a.m[13];
    out[2] = a.m[2] * p.x + a.m[6] * p.y + a.m[10] * p.z + a.m[14];
    out[3] = a.m[3] * p.x + a.m[7] * p.y + a.m[11] * p.z + a.m[15];
}
static inline float bb3d_clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
#endif
