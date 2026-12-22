/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* (plugin) A sample read between its frames: a windowed sinc of 16 taps (Kaiser), stereo, 512 phases with a line between
 * them. The FM-1 mod draws a straight line between two frames: that dulls the highs and folds mirror tones into them.
 * One table for every instance, made once. SSE2, NEON, or plain C. */
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#define GP_SINC_SSE 1
#elif defined(__ARM_NEON) || defined(__aarch64__) || defined(_M_ARM64)
#include <arm_neon.h>
#define GP_SINC_NEON 1
#endif

namespace gpsinc
{
constexpr int TAPS = 16, BEFORE = 7, PHASES = 512;      /* the taps: 7 frames before the first, 8 after */
struct Table
{
    float h[PHASES + 2][TAPS];
    Table()
    {
        const double pi = 3.14159265358979323846, cut = 0.94, beta = 7.0, half = TAPS / 2;
        auto bessel = [](double x) { double s = 1.0, t = 1.0; for (int k = 1; k < 30; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; } return s; };
        for (int p = 0; p < PHASES + 2; ++p) {
            double sum = 0.0, c[TAPS];
            for (int k = 0; k < TAPS; ++k) {
                const double x = (double)(k - BEFORE) - (double)p / PHASES, w = x / half;
                const double win = std::fabs(w) >= 1.0 ? 0.0 : bessel(beta * std::sqrt(1.0 - w * w)) / bessel(beta);
                c[k] = (std::fabs(x) < 1e-12 ? cut : std::sin(pi * cut * x) / (pi * x)) * win;
                sum += c[k];
            }
            for (int k = 0; k < TAPS; ++k) h[p][k] = (float)(c[k] / sum);
        }
    }
};
inline const float (*table())[TAPS]
{
    static const Table t;
    return t.h;
}

/* f: 16 frames (left, right), f[7] the one at or before the place, fr 0..1 past it */
inline void read(const float (*tab)[TAPS], const int16_t *f, float fr, float *l, float *r)
{
    const float x = fr * (float)PHASES;
    const int p = (int)x;
    const float a = x - (float)p, *h0 = tab[p], *h1 = tab[p + 1];
#if GP_SINC_SSE
    __m128 va = _mm_set1_ps(a), s = _mm_setzero_ps();
    for (int k = 0; k < TAPS; k += 4) {
        const __m128 b = _mm_loadu_ps(h0 + k), c = _mm_add_ps(b, _mm_mul_ps(va, _mm_sub_ps(_mm_loadu_ps(h1 + k), b)));
        const __m128i q = _mm_loadu_si128(reinterpret_cast<const __m128i *>(f + 2 * k));
        const __m128 lo = _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(q, q), 16)), hi = _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpackhi_epi16(q, q), 16));
        s = _mm_add_ps(s, _mm_add_ps(_mm_mul_ps(lo, _mm_unpacklo_ps(c, c)), _mm_mul_ps(hi, _mm_unpackhi_ps(c, c))));
    }
    s = _mm_add_ps(s, _mm_movehl_ps(s, s));             /* (l, r in the lower two) */
    alignas(16) float o[4];
    _mm_store_ps(o, s);
    *l = o[0]; *r = o[1];
#elif GP_SINC_NEON
    float32x4_t s = vdupq_n_f32(0.0f);
    for (int k = 0; k < TAPS; k += 4) {
        const float32x4_t b = vld1q_f32(h0 + k), c = vmlaq_n_f32(b, vsubq_f32(vld1q_f32(h1 + k), b), a);
        const int16x8_t q = vld1q_s16(f + 2 * k);
        const float32x4x2_t z = vzipq_f32(c, c);
        s = vmlaq_f32(s, vcvtq_f32_s32(vmovl_s16(vget_low_s16(q))), z.val[0]);
        s = vmlaq_f32(s, vcvtq_f32_s32(vmovl_s16(vget_high_s16(q))), z.val[1]);
    }
    const float32x2_t o = vadd_f32(vget_low_f32(s), vget_high_f32(s));
    *l = vget_lane_f32(o, 0); *r = vget_lane_f32(o, 1);
#else
    float sl = 0.0f, sr = 0.0f;
    for (int k = 0; k < TAPS; ++k) {
        const float c = h0[k] + a * (h1[k] - h0[k]);
        sl += c * (float)f[2 * k]; sr += c * (float)f[2 * k + 1];
    }
    *l = sl; *r = sr;
#endif
}
} // namespace gpsinc
