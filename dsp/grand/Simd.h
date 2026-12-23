/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 swtdr34mz (instrument core) */
// four numbers at once, on every PC (SSE2) and Mac (SSE2 or NEON)
#pragma once
#include <cmath>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
namespace core { struct F4{ __m128 v; F4(){} F4(__m128 a):v(a){} F4(float a):v(_mm_set1_ps(a)){} static F4 load(const float*p){ return _mm_loadu_ps(p); } void store(float*p)const{ _mm_storeu_ps(p,v); } };
inline F4 operator+(F4 a,F4 b){ return _mm_add_ps(a.v,b.v); } inline F4 operator-(F4 a,F4 b){ return _mm_sub_ps(a.v,b.v); } inline F4 operator*(F4 a,F4 b){ return _mm_mul_ps(a.v,b.v); } inline F4 operator/(F4 a,F4 b){ return _mm_div_ps(a.v,b.v); } inline F4 root(F4 a){ return _mm_sqrt_ps(a.v); }
inline float sum(F4 a){ __m128 t=_mm_add_ps(a.v,_mm_movehl_ps(a.v,a.v)); return _mm_cvtss_f32(_mm_add_ss(t,_mm_shuffle_ps(t,t,1))); } }
#elif defined(__aarch64__)
#include <arm_neon.h>
namespace core { struct F4{ float32x4_t v; F4(){} F4(float32x4_t a):v(a){} F4(float a):v(vdupq_n_f32(a)){} static F4 load(const float*p){ return vld1q_f32(p); } void store(float*p)const{ vst1q_f32(p,v); } };
inline F4 operator+(F4 a,F4 b){ return vaddq_f32(a.v,b.v); } inline F4 operator-(F4 a,F4 b){ return vsubq_f32(a.v,b.v); } inline F4 operator*(F4 a,F4 b){ return vmulq_f32(a.v,b.v); } inline F4 operator/(F4 a,F4 b){ return vdivq_f32(a.v,b.v); } inline F4 root(F4 a){ return vsqrtq_f32(a.v); }
inline float sum(F4 a){ return vaddvq_f32(a.v); } }
#else
namespace core { struct F4{ float v[4]; F4(){} F4(float a){ for(float&x:v)x=a; } static F4 load(const float*p){ F4 r; for(int i=0;i<4;i++)r.v[i]=p[i]; return r; } void store(float*p)const{ for(int i=0;i<4;i++)p[i]=v[i]; } };
#define CORE_OP(o) inline F4 operator o(F4 a,F4 b){ for(int i=0;i<4;i++)a.v[i]=a.v[i] o b.v[i]; return a; }
CORE_OP(+) CORE_OP(-) CORE_OP(*) CORE_OP(/)
#undef CORE_OP
inline F4 root(F4 a){ for(float&x:a.v)x=std::sqrt(x); return a; } inline float sum(F4 a){ return a.v[0]+a.v[1]+a.v[2]+a.v[3]; } }
#endif
