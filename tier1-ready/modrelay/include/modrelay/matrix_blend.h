#ifndef MODRELAY_MATRIX_BLEND_H
#define MODRELAY_MATRIX_BLEND_H

/* Interpolation between two received poses: 3x4 affine matrices stored as
 * float bit patterns, row-major (rotation*scale in columns 0-2, translation
 * in column 3). No libc/libm or VFP state dependency. */
#include <stdbool.h>
#include <stdint.h>

typedef struct mr_quaternion { float x, y, z, w; } mr_quaternion;

static inline float mr_float(uint32_t bits) {
    union { uint32_t bits; float value; } u; u.bits = bits; return u.value;
}
static inline uint32_t mr_bits(float value) {
    union { uint32_t bits; float value; } u; u.value = value; return u.bits;
}
static inline float mr_abs(float x) { return x < 0 ? -x : x; }
/* Positive, bounded lengths only. */
static inline float mr_inverse_sqrt(float x) {
    union { float value; uint32_t bits; } u; u.value = x;
    u.bits = 0x5f3759dfu - (u.bits >> 1);
    float r = u.value;
    for (unsigned i = 0; i < 3; i++) r = r * (1.5f - 0.5f * x * r * r);
    return r;
}
static inline float mr_sqrt(float x) { return x * mr_inverse_sqrt(x); }

static inline int mr_decompose(const uint32_t *m, float *scale, mr_quaternion *q) {
    float r[9];
    for (unsigned col = 0; col < 3; col++) {
        float a = mr_float(m[col]), b = mr_float(m[4 + col]), c = mr_float(m[8 + col]);
        float n = a * a + b * b + c * c;
        if (!(n > 1e-12f && n < 1e12f)) return 0;
        float inv = mr_inverse_sqrt(n); scale[col] = n * inv;
        r[col] = a * inv; r[3 + col] = b * inv; r[6 + col] = c * inv;
    }
    /* Do not reinterpret shear/reflection/degenerate data as a rotation. */
    float det = r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) + r[2] * (r[3] * r[7] - r[4] * r[6]);
    if (!(det > 0.98f && det < 1.02f)) return 0;
    for (unsigned a = 0; a < 3; a++) for (unsigned b = a + 1; b < 3; b++)
        if (mr_abs(r[a] * r[b] + r[3 + a] * r[3 + b] + r[6 + a] * r[6 + b]) > 0.01f) return 0;
    float trace = r[0] + r[4] + r[8], s;
    if (trace > 0) {
        s = 2 * mr_sqrt(trace + 1); q->w = 0.25f * s; q->x = (r[7] - r[5]) / s; q->y = (r[2] - r[6]) / s; q->z = (r[3] - r[1]) / s;
    } else if (r[0] > r[4] && r[0] > r[8]) {
        s = 2 * mr_sqrt(1 + r[0] - r[4] - r[8]); q->w = (r[7] - r[5]) / s; q->x = 0.25f * s; q->y = (r[1] + r[3]) / s; q->z = (r[2] + r[6]) / s;
    } else if (r[4] > r[8]) {
        s = 2 * mr_sqrt(1 + r[4] - r[0] - r[8]); q->w = (r[2] - r[6]) / s; q->x = (r[1] + r[3]) / s; q->y = 0.25f * s; q->z = (r[5] + r[7]) / s;
    } else {
        s = 2 * mr_sqrt(1 + r[8] - r[0] - r[4]); q->w = (r[3] - r[1]) / s; q->x = (r[2] + r[6]) / s; q->y = (r[5] + r[7]) / s; q->z = 0.25f * s;
    }
    return 1;
}

/* Rotation along the short arc, scale and translation, by t in [0, 1).
 * Returns false, leaving out unchanged, when either matrix is not a rotation
 * with positive scale: the caller picks its own fallback below. */
static inline bool mr_blend_affine(uint32_t *out, const uint32_t *target, float t) {
    float as[3], bs[3]; mr_quaternion a, b;
    if (!mr_decompose(out, as, &a) || !mr_decompose(target, bs, &b)) return false;
    /* Quaternion hemisphere selection takes the short path through +/-180. */
    if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0) { b.x = -b.x; b.y = -b.y; b.z = -b.z; b.w = -b.w; }
    a.x += (b.x - a.x) * t; a.y += (b.y - a.y) * t; a.z += (b.z - a.z) * t; a.w += (b.w - a.w) * t;
    float inv = mr_inverse_sqrt(a.x * a.x + a.y * a.y + a.z * a.z + a.w * a.w);
    a.x *= inv; a.y *= inv; a.z *= inv; a.w *= inv;
    float x = a.x, y = a.y, z = a.z, w = a.w;
    float r[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w),
        2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
        2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)};
    for (unsigned col = 0; col < 3; col++) {
        float scale = as[col] + (bs[col] - as[col]) * t;
        for (unsigned row = 0; row < 3; row++) out[row * 4 + col] = mr_bits(r[row * 3 + col] * scale);
        unsigned j = col * 4 + 3;
        float v = mr_float(out[j]); out[j] = mr_bits((1 - t) * v + mr_float(target[j]) * t);
    }
    return true;
}

/* Fallback: each value on its own line. Skinning matrices with genuine shear
 * or nonuniform parent scale keep continuous translations and animation. */
static inline void mr_blend_linear(uint32_t *out, const uint32_t *target, unsigned count, float t) {
    for (unsigned i = 0; i < count; i++) out[i] = mr_bits(mr_float(out[i]) + (mr_float(target[i]) - mr_float(out[i])) * t);
}

/* Fallback: take the target's basis, blend the translation only. */
static inline void mr_blend_translation(uint32_t *out, const uint32_t *target, float t) {
    for (unsigned row = 0; row < 3; row++) {
        const unsigned at = row * 4;
        const float position = mr_float(out[at + 3]);
        for (unsigned col = 0; col < 3; col++) out[at + col] = target[at + col];
        out[at + 3] = mr_bits(position + (mr_float(target[at + 3]) - position) * t);
    }
}

/* Between four XYZ columns (a compact wire format) and the row-major layout. */
static inline void mr_columns_to_rows(uint32_t *rows, const uint32_t *columns) {
    for (unsigned col = 0; col < 4; col++) for (unsigned row = 0; row < 3; row++) rows[row * 4 + col] = columns[col * 3 + row];
}
static inline void mr_rows_to_columns(uint32_t *columns, const uint32_t *rows) {
    for (unsigned col = 0; col < 4; col++) for (unsigned row = 0; row < 3; row++) columns[col * 3 + row] = rows[row * 4 + col];
}

/* Complete blends from out towards target; t >= 1 lands on the target.
 * Row-major, with the linear fallback. */
static inline void mr_blend_rows(uint32_t *out, const uint32_t *target, float t) {
    if (t >= 1) { for (unsigned i = 0; i < 12; i++) out[i] = target[i]; return; }
    if (!mr_blend_affine(out, target, t)) mr_blend_linear(out, target, 12, t);
}
/* Row-major; t <= 0 keeps out as is, and a non-rotation takes the target's basis. */
static inline void mr_blend_rows_keep_basis(uint32_t *out, const uint32_t *target, float t) {
    if (t >= 1) { for (unsigned i = 0; i < 12; i++) out[i] = target[i]; return; }
    if (t <= 0) return;
    if (!mr_blend_affine(out, target, t)) mr_blend_translation(out, target, t);
}
/* Four XYZ columns, blended as mr_blend_rows. */
static inline void mr_blend_columns(uint32_t *out, const uint32_t *target, float t) {
    uint32_t a[12], b[12];
    mr_columns_to_rows(a, out); mr_columns_to_rows(b, target);
    mr_blend_rows(a, b, t);
    mr_rows_to_columns(out, a);
}

#endif
