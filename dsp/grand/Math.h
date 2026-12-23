/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 swtdr34mz (instrument core) */
#pragma once
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>
#include <vector>
#include "Simd.h"
namespace core {
constexpr double PI = 3.14159265358979323846;
constexpr double DB = 8.685889638; // dB per neper
using cplx = std::complex<double>;
struct Rng { unsigned s = 77; double operator()() { s = s * 1664525u + 1013904223u; return (s >> 8) / 8388608.0 - 1; } }; // -1 .. 1
struct Pt { double x, y; };
// a curve through points, straight between them (sorted by x)
template <size_t N> double curve(const Pt (&p)[N], double x) { if (x <= p[0].x) return p[0].y; for (size_t i = 1; i < N; i++) if (x < p[i].x) return p[i - 1].y + (p[i].y - p[i - 1].y) * (x - p[i - 1].x) / (p[i].x - p[i - 1].x); return p[N - 1].y; }
// the same for values that span decades
template <size_t N> double curveLog(const Pt (&p)[N], double x) { if (x <= p[0].x) return p[0].y; for (size_t i = 1; i < N; i++) if (x < p[i].x) return p[i - 1].y * std::pow(p[i].y / p[i - 1].y, (x - p[i - 1].x) / (p[i].x - p[i - 1].x)); return p[N - 1].y; }
inline double hz(double midi) { return 440 * std::pow(2, (midi - 69) / 12); }
}
