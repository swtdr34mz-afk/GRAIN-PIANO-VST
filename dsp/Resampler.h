/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz (BA-55) */
/* The engine runs at 44.1 kHz (as on the FM-1: every body was tuned at that rate); this brings it to the host's rate.
 * A windowed sinc (32 taps, Kaiser, 1024 phases, linear between them), its cutoff under the lower of the two Nyquists:
 * flat to 20 kHz, the images more than 90 dB down. At 44.1 kHz the samples go through untouched (only the same delay).
 * The engine writes blocks into a ring; read() takes the host's samples from a position in engine samples. */
#pragma once
#include <cmath>
#include <cstdint>
#include <vector>

namespace ba
{
class Resampler
{
public:
    static constexpr int TAPS = 32, HALF = TAPS / 2, PHASES = 1024, RING = 1 << 15;
    static constexpr double PI = 3.14159265358979323846;

    void prepare(double hostRate, int channels)
    {
        ratio = 44100.0 / hostRate;
        bypass = std::fabs(hostRate - 44100.0) < 0.5;
        nch = channels;
        ring.assign((size_t)(channels * RING), 0.0f);
        const double cut = 0.91 * std::fmin(1.0, hostRate / 44100.0), beta = 9.0;
        table.assign((size_t)((PHASES + 1) * TAPS), 0.0f);
        for (int ph = 0; ph <= PHASES; ++ph) {
            const double frac = (double)ph / PHASES;
            double sum = 0.0;
            for (int k = 0; k < TAPS; ++k) {
                const double x = (double)(k - HALF + 1) - frac;    /* taps at i-15 .. i+16 */
                const double w = x / (double)HALF, win = std::fabs(w) >= 1.0 ? 0.0 : bessel(beta * std::sqrt(1.0 - w * w)) / bessel(beta);
                const double s = x == 0.0 ? cut : std::sin(PI * cut * x) / (PI * x);
                table[(size_t)(ph * TAPS + k)] = (float)(s * win);
                sum += s * win;
            }
            for (int k = 0; k < TAPS; ++k)   /* each phase sums to one: no ripple from the phase */
                table[(size_t)(ph * TAPS + k)] /= (float)sum;
        }
    }
    double step() const { return ratio; }
    bool isBypass() const { return bypass; }
    /* the engine's samples it needs written before reading at pos (in engine samples) */
    static int64_t needed(double pos) { return (int64_t)std::floor(pos) + HALF + 1; }
    static constexpr int latency() { return HALF; }   /* in engine samples (at 44.1 kHz: none; the read sits that far back) */

    float *writePtr(int ch, int64_t at) { return &ring[(size_t)(ch * RING) + (size_t)(at & (RING - 1))]; }
    /* contiguous room at `at` before the ring wraps */
    static int room(int64_t at) { return RING - (int)(at & (RING - 1)); }

    /* one output sample of channel ch at engine position pos (pos - latency(): the read lags the write) */
    float read(int ch, double pos) const
    {
        const float *r = &ring[(size_t)(ch * RING)];
        const double p = pos - HALF;
        const int64_t i = (int64_t)std::floor(p);
        if (bypass)
            return r[i & (RING - 1)];
        const double fr = (p - (double)i) * PHASES;
        const int ph = (int)fr;
        const float a = (float)(fr - ph);
        const float *h0 = &table[(size_t)(ph * TAPS)], *h1 = h0 + TAPS;
        float s = 0.0f;
        for (int k = 0; k < TAPS; ++k) {
            const float x = r[(i + k - HALF + 1) & (RING - 1)];
            s += x * (h0[k] + a * (h1[k] - h0[k]));
        }
        return s;
    }

private:
    static double bessel(double x)
    {
        double s = 1.0, t = 1.0;
        for (int k = 1; k < 30; ++k) {
            t *= (x / (2.0 * k)) * (x / (2.0 * k));
            s += t;
        }
        return s;
    }
    double ratio = 1.0;
    bool bypass = true;
    int nch = 2;
    std::vector<float> ring, table;
};
} // namespace ba
