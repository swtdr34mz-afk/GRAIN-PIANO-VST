/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 swtdr34mz */
/* The LIVE piano: FLUEGELSCHLAG's engine (its core/ and measurements are in dsp/grand), a voice at a time and at any pitch, as
 * GRAIN PIANO needs it. A voice is one stroke: the strings, partial by partial (Mode), and the build-up of the first moment (Short),
 * calculated while it sounds; nothing here is a recording. Open is the 88 open strings that answer when the dampers are up.
 * Nothing allocates after table(). 44.1 kHz only (the engine's rate). */
#pragma once
#include "grand/Math.h"
#include <cstdint>
namespace gp {
namespace grandlive {
using namespace core;
#include "grand/Grand.h"
#include "grand/Scale.h"
#include "grand/Level.h"
#include "grand/Tuner.h"
constexpr double FS = 44100;
constexpr int NKEY = 30, MAXM = 344, MAXS = 320, MAXP = 192, CH = 32, LO = 21, NK = 88, LAST = 89, OP = 12;

struct Table {
    struct Key {
        int midi, nm, ns, np, near;             /* near: from this partial on the build-up does not know the partials one by one */
        float tune;
        /* the strings, the longest first */
        alignas(16) float w[MAXM], c[MAXM], s[MAXM], loss[MAXM], dmp[MAXM], lr[MAXM], li[MAXM], rr[MAXM], ri[MAXM], side[MAXM];
        short part[MAXM];
        float g[MAXP][5]; short pn[MAXP]; float pf[MAXP];
        alignas(16) float sw[MAXS], sc[MAXS], ss[MAXS], sl[MAXS];
        short sn[MAXS], from[MAXS];
    } k[NKEY];
    /* the open strings: every key's first true partials */
    struct { alignas(16) float c[OP], s[OP], in[OP], dmp[OP], l[OP], r[OP]; } o[NK];
    Table()
    {
        for (int a = 0; a < NKEY; ++a) {
            Key &q = k[a];
            const grand::Key &g = grand::KEY[a];
            std::memset(&q, 0, sizeof q);
            q.midi = g.midi; q.tune = g.tune; q.np = std::min<int>(g.parts, MAXP);
            const double base = hz(g.midi) / g.tune, dd = curveLog(scale::DAMPER, g.midi) * (g.midi < 40 ? 1.25 : 1), xd = curve(scale::STRIKE, g.midi) * 1.12;
            struct M { double f, l; cplx L, R; float d, side; int p; };
            std::vector<M> ms;
            Tuner tuner; tuner.listen(g, base, 1, g.midi);
            for (int p = 0; p < q.np; ++p) {
                const auto &P = grand::PART[g.part + p];
                const double f = base * P.ratio, dn = std::sin(P.n * PI * xd);
                const float gg[5] = { P.g[0], P.g[1], P.g[2], 1, P.g[3] };
                for (int z = 0; z < 5; ++z) q.g[p][z] = gg[z];
                q.pn[p] = P.n; q.pf[p] = (float)(hz(g.midi) * P.n);
                for (int i = 0; i < P.count && f < FS * .42; ++i) {
                    const auto &m = grand::MODE[P.first + i];
                    const double l = std::max(tuner.loss(P.n, f + m.shift, m.loss), g.midi > 72 ? .12 * curveLog(scale::EARLY, g.midi) / DB : 0.);
                    ms.push_back({ tuner.pitch(f + m.shift, m.loss), l, cplx(m.lr, m.li), cplx(m.rr, m.ri), (float)(dd * (.3 + 1.1 * dn * dn) * (1 + f / 5000)), i == 1 ? 1.f : i == 2 ? -.6f : 0.f, p });
                }
            }
            std::stable_sort(ms.begin(), ms.end(), [](const M &x, const M &y) { return x.l < y.l; });
            q.nm = std::min<int>((int)ms.size(), MAXM);
            for (int i = 0; i < q.nm; ++i) {
                const M &m = ms[(size_t)i];
                const double w = 2 * PI * m.f / FS, r = std::exp(-m.l / FS);
                q.w[i] = (float)w; q.c[i] = (float)(r * std::cos(w)); q.s[i] = (float)(r * std::sin(w)); q.loss[i] = (float)m.l; q.dmp[i] = m.d;
                q.lr[i] = (float)m.L.real(); q.li[i] = (float)-m.L.imag(); q.rr[i] = (float)m.R.real(); q.ri[i] = (float)-m.R.imag();
                q.side[i] = m.side; q.part[i] = (short)m.p;
            }
            for (int p = 1; p < 64; ++p) {
                bool c = false, is = false;
                for (int i = 0; i < g.count && !c; ++i) c = grand::SHORT[g.shorts + i].n == p;
                if (!c) for (int x = 0; x < g.parts; ++x) is |= grand::PART[g.part + x].n == p;
                if (is) break;
                q.near = p + 1;
            }
            q.ns = std::min<int>(g.count, MAXS);
            for (int i = 0; i < q.ns; ++i) {
                const auto &S = grand::SHORT[g.shorts + i];
                const double f = S.n ? S.f * base : S.f, w = 2 * PI * f / FS, r = std::exp(-S.loss / FS);
                q.sw[i] = (float)w; q.sc[i] = (float)(r * std::cos(w)); q.ss[i] = (float)(r * std::sin(w)); q.sl[i] = S.loss; q.sn[i] = S.n; q.from[i] = (short)i;
            }
        }
        std::memset(o, 0, sizeof o);
        for (int i = 0; i < NK; ++i) {
            const int m = LO + i;
            const Key &q = k[nearest((float)m)];
            const grand::Key &g = grand::KEY[nearest((float)m)];
            const double base = hz(m) * std::pow(2, curve(scale::STRETCH, m) / 1200) / g.tune, dd = curveLog(scale::DAMPER, m), xd = curve(scale::STRIKE, m) * 1.12;
            int n = 0;
            for (int p = 0; p < q.np && n < 10; ++p) {
                const auto &P = grand::PART[g.part + p];
                const double f = base * P.ratio;
                if (f >= 3400 || P.n <= 0 || P.ratio <= .9 || std::fabs(P.ratio / P.n - 1) >= .06) continue;
                double A = 0, L = 1, R = 0;
                for (int a = 0; a < P.count; ++a) {
                    const auto &M = grand::MODE[P.first + a];
                    const double l = std::hypot(M.lr, M.li), r = std::hypot(M.rr, M.ri);
                    if (l + r > A) { A = l + r; L = l / A; R = r / A; }
                }
                if (A <= 0) continue;
                const double w = 2 * PI * f / FS, r = std::exp(-std::max(m > 80 ? 3. : 1., grand::MODE[P.first].loss * .6) / FS), dn = std::sin(P.n * PI * xd);
                o[i].c[n] = (float)(r * std::cos(w)); o[i].s[n] = (float)(r * std::sin(w)); o[i].l[n] = (float)(L * 1.4); o[i].r[n] = (float)(R * 1.4);
                o[i].in[n] = (float)(scale::SYMPATHY * curveLog(scale::EARLY, m) / DB / FS);
                o[i].dmp[n] = m > LAST ? 0.f : (float)(dd * (.3 + 1.1 * dn * dn) * (1 + f / 5000));
                ++n;
            }
        }
    }
    static int nearest(float m) { return std::clamp((int)std::floor((m - 21) / 3 + .5f), 0, NKEY - 1); }
};
inline const Table &table() { static const Table t; return t; }

/* c + is turned on by the angle a (up to about half a turn's third; exact to the last bits of a float there) */
inline void turn(F4 &c, F4 &s, F4 a)
{
    const F4 q = a * a, one(1.f);
    const F4 co = one - q * F4(.5f) * (one - q * F4(1 / 12.f) * (one - q * F4(1 / 30.f) * (one - q * F4(1 / 56.f))));
    const F4 si = a * (one - q * F4(1 / 6.f) * (one - q * F4(1 / 20.f) * (one - q * F4(1 / 42.f))));
    const F4 t = c * co - s * si;
    s = s * co + c * si; c = t;
}

class Voice {
    alignas(16) float re[MAXM], im[MAXM], c0[MAXM], s0[MAXM], c[MAXM], s[MAXM], w[MAXM];
    alignas(16) float al[MAXS], bl[MAXS], ar[MAXS], br[MAXS], sc[MAXS], ss[MAXS];
    const Table::Key *q;
    int nv, sv, polls;
    float up, bend, uni, t, lev;
public:
    bool on;
    /* how far the measured key's recording is from where the tuner puts pitch m (a ratio): the grains read the recording */
    static float inTune(float m) { return (float)(std::pow(2, curve(scale::STRETCH, m) / 1200) / table().k[Table::nearest(m)].tune); }
    /* which of the five measured strokes, as a broken number 0 .. 4 */
    static float stroke(float v) { static constexpr Pt L[] = { { .02, 0 }, { .13, .25 }, { .315, 1 }, { .476, 2 }, { .709, 3 }, { .965, 4 }, { 1, 4.1 } }; return (float)curve(L, v); }
    /* m: pitch, fractions too; c: the stroke; cut 0..1: how far the ground tones step back; vary: no key like its neighbour; seed: this stroke's */
    void strike(float m, float cc, float cut, float vary, unsigned seed)
    {
        const int ki = Table::nearest(m);
        q = &table().k[ki];
        const grand::Key &g = grand::KEY[ki];
        cc = std::clamp(cc, 0.f, 4.1f);
        const int b = std::clamp((int)cc, 0, 3);
        const float x = cc - (float)b, own = std::fabs(m - (float)q->midi) < .01f ? 0.f : 1.f;
        const float db = LEVEL[ki][b] + (LEVEL[ki][b + 1] - LEVEL[ki][b]) * x, gain = .2f * std::pow(10.f, -(db + .4f * std::clamp(m - 89.f, 0.f, 12.f)) / 20);   /* (the top octave a little back, as in the recordings: their peaks) */
        up = (float)std::pow(2, (m - (float)q->midi + curve(scale::STRETCH, m) / 100) / 12);
        /* no two strokes are alike: every partial a hair softer or louder. Partial and companions together, so the start stays silent */
        Rng key, now; key.s = 9176u * (unsigned)(int)(m * 100 + 300); now.s = seed; for (int i = 0; i < 5; ++i) { key(); now(); }
        float lf[64], pg[MAXP];
        for (int p = 0; p < 64; ++p) {
            float d = (float)key() * (1.1f * own + 1.6f * vary) + .35f * (float)now();
            const float f = (float)hz(m) * (float)p;
            if (cut > 0 && f < 330) d -= cut * 11 * std::min(1.f, (330 - f) / 200);
            lf[p] = std::pow(10.f, d / 20);
        }
        auto live = [&](int n) { return n < std::min(64, q->near) ? lf[n] : 1.f; };
        for (int p = 0; p < q->np; ++p) pg[p] = std::max(0.f, q->g[p][b] + (q->g[p][b + 1] - q->g[p][b]) * x) * gain * live(q->pn[p]);
        nv = (q->nm + 3) / 4; sv = (q->ns + 3) / 4;
        const float top = (float)(2 * PI * .42);
        const bool far = std::fabs(up - 1) > .14f;      /* (past the piano's ends) */
        for (int i = 0; i < nv * 4; ++i) { re[i] = i < q->nm && q->w[i] * up < top ? pg[q->part[i]] : 0.f; im[i] = 0; w[i] = q->w[i] * up; }
        tuned(q->w, q->c, q->s, q->loss, c0, s0, nv, far);
        std::memcpy(c, c0, sizeof(float) * (size_t)nv * 4); std::memcpy(s, s0, sizeof(float) * (size_t)nv * 4);
        const float sg = g.scale * gain;
        for (int i = 0; i < sv * 4; ++i) {
            al[i] = bl[i] = ar[i] = br[i] = 0;
            if (i >= q->ns || q->sw[i] * up > (float)(2 * PI * .45)) continue;
            const float h = sg * (q->sn[i] ? live(q->sn[i]) : 1.f);
            const short *A = grand::AMP[g.shorts + q->from[i]];
            float z[4];
            for (int k = 0; k < 4; ++k) z[k] = ((float)A[b * 4 + k] + x * (float)(A[b * 4 + 4 + k] - A[b * 4 + k])) * h;
            al[i] = z[0]; bl[i] = z[1]; ar[i] = z[2]; br[i] = z[3];
        }
        tuned(q->sw, q->sc, q->ss, q->sl, sc, ss, sv, far);
        bend = uni = 0; t = 0; polls = 0; lev = .2f; on = true;
    }
    float level() const { return on ? lev : 0.f; }     /* about: 0.2 at the start */
    /* CH samples at most. pitch: the bend from the pitch struck, a ratio less one; unison: how far the strings of a note lie apart,
     * a ratio; damp 0..1: how firmly the damper lies on it. l, r are set, not added to */
    void run(float *l, float *r, int N, float pitch, float unison, float damp)
    {
        F4 x[CH], y[CH];
        for (int j = 0; j < N; ++j) x[j] = y[j] = F4(0.f);
        if (std::fabs(pitch - bend) > 1e-7f || std::fabs(unison - uni) > 1e-7f) {
            bend = pitch; uni = unison;
            for (int i = 0; i < nv * 4; i += 4) {
                F4 C = F4::load(c0 + i), S = F4::load(s0 + i);
                turn(C, S, F4::load(w + i) * (F4(bend) + F4(uni) * F4::load(q->side + i)));
                C.store(c + i); S.store(s + i);
            }
        }
        const F4 dd(damp / (float)FS), one(1.f);
        for (int i = 0; i < nv * 4; i += 4) {
            F4 a = F4::load(re + i), b = F4::load(im + i), C = F4::load(c + i), S = F4::load(s + i);
            if (damp > 0) { const F4 k = one / (one + F4::load(q->dmp + i) * dd); C = C * k; S = S * k; }
            const F4 l0 = F4::load(q->lr + i), l1 = F4::load(q->li + i), r0 = F4::load(q->rr + i), r1 = F4::load(q->ri + i);
            for (int j = 0; j < N; ++j) {
                x[j] = x[j] + (a * l0 + b * l1); y[j] = y[j] + (a * r0 + b * r1);
                const F4 u = a * C - b * S; b = a * S + b * C; a = u;
            }
            a.store(re + i); b.store(im + i);
        }
        for (int i = 0; i < sv * 4; i += 4) {
            F4 a = F4::load(al + i), b = F4::load(bl + i), e = F4::load(ar + i), f = F4::load(br + i);
            const F4 C = F4::load(sc + i), S = F4::load(ss + i);
            for (int j = 0; j < N; ++j) {
                x[j] = x[j] + a; y[j] = y[j] + e;
                F4 u = a * C - b * S; b = a * S + b * C; a = u;
                u = e * C - f * S; f = e * S + f * C; e = u;
            }
            a.store(al + i); b.store(bl + i); e.store(ar + i); f.store(br + i);
        }
        for (int j = 0; j < N; ++j) { l[j] = sum(x[j]); r[j] = sum(y[j]); }
        t += (float)N / (float)FS;
        while (sv > 0 && q->sl[sv * 4 - 4] * up * t > 16) --sv;
        if ((++polls & 7) == 0) {               /* what has died away is not calculated any more: the shortest go first */
            float e = 0;
            bool tail = true;
            int keep = nv;
            for (int i = nv * 4 - 4; i >= 0; i -= 4) {
                const F4 a = F4::load(re + i), b = F4::load(im + i), l0 = F4::load(q->lr + i), l1 = F4::load(q->li + i), r0 = F4::load(q->rr + i), r1 = F4::load(q->ri + i);
                const float z = sum((a * a + b * b) * (l0 * l0 + l1 * l1 + r0 * r0 + r1 * r1));
                if (tail && z < 1e-13f) keep = i / 4; else tail = false;
                e += z;
            }
            nv = keep;
            lev = std::sqrt(e) * .5f;
            if (sv == 0 && e < 1e-11f) on = false;
        }
    }
private:
    void tuned(const float *w0, const float *ci, const float *si, const float *loss, float *co, float *so, int n, bool far) const
    {
        for (int i = 0; i < n * 4; i += 4) {
            F4 C = F4::load(ci + i), S = F4::load(si + i);
            if (!far) turn(C, S, F4::load(w0 + i) * F4(up - 1));
            else {
                float cc[4], sx[4];
                for (int k = 0; k < 4; ++k) { cc[k] = std::cos(w0[i + k] * up); sx[k] = std::sin(w0[i + k] * up); }
                C = F4::load(cc); S = F4::load(sx);
                const F4 d = F4(1.f) - F4::load(loss + i) * F4(1 / (float)FS);
                C = C * d; S = S * d;
            }
            const F4 d = F4(1.f) - F4::load(loss + i) * F4((up - 1) / (float)FS);   /* higher: it fades sooner */
            (C * d).store(co + i); (S * d).store(so + i);
        }
    }
};

/* the open strings: only keys that do not sound themselves answer, and however many notes meet they stay a halo behind the tone */
class Open {
    struct S { alignas(16) float re[OP], im[OP]; float damp, answer; int looks; bool on; } k[NK];
    float toneE, haloE, haloG;
public:
    float amount, heard;                            /* how much goes in, whether they are heard: gliding */
    void clear() { std::memset(this, 0, sizeof *this); haloG = 1; for (auto &q : k) q.damp = 1; }
    /* free[i]: how far key LO + i's damper is up, 0..1; own[i]: it sounds itself. l, r: the piano; the answer is added */
    void run(float *l, float *r, int N, const float *free, const uint8_t *own, float want)
    {
        const float g0 = 1 - std::exp(-(float)N / (float)FS / .012f);
        amount += (want - amount) * g0;
        const float h0 = heard;                     /* (shut: what rings fades out, or it would stop with a click) */
        heard += ((want > 0 ? 1.f : 0.f) - heard) * g0;
        if (want <= 0 && heard < 1e-4f) { if (heard > 0) clear(); return; }
        const Table &T = table();
        float hl[CH]{}, hr[CH]{}, d[CH];
        bool any = false;
        for (int i = 0; i < NK; ++i) {
            S &q = k[i];
            const float t = 1 - free[i];
            q.damp += (t - q.damp) * g0; q.answer += ((own[i] ? 0.f : 1.f) - q.answer) * g0;
            if (t > .97f && !q.on) continue;
            q.on = any = true;
            const float g = (1 - q.damp) * q.answer * amount;
            for (int j = 0; j < N; ++j) d[j] = .5f * (l[j] + r[j]) * g;
            const auto &o = T.o[i];
            const F4 dd(q.damp / (float)FS), one(1.f);
            F4 x[CH], y[CH];
            for (int j = 0; j < N; ++j) x[j] = y[j] = F4(0.f);
            float e = 0;
            for (int v = 0; v < OP; v += 4) {
                F4 a = F4::load(q.re + v), b = F4::load(q.im + v);
                const F4 z = one / (one + F4::load(o.dmp + v) * dd), C = F4::load(o.c + v) * z, S = F4::load(o.s + v) * z, I = F4::load(o.in + v), L = F4::load(o.l + v), R = F4::load(o.r + v);
                for (int j = 0; j < N; ++j) { a = a + I * F4(d[j]); x[j] = x[j] + a * L; y[j] = y[j] + b * R; const F4 u = a * C - b * S; b = a * S + b * C; a = u; }
                a.store(q.re + v); b.store(q.im + v);
                e += sum(a * a + b * b);
            }
            for (int j = 0; j < N; ++j) { hl[j] += sum(x[j]); hr[j] += sum(y[j]); }
            if (t > .97f && e < 1e-13f) { std::memset(q.re, 0, sizeof q.re); std::memset(q.im, 0, sizeof q.im); q.on = false; }
        }
        if (!any) { toneE = haloE = 0; haloG = 1; return; }
        float a = 0, b = 0;
        for (int j = 0; j < N; ++j) { a += l[j] * l[j] + r[j] * r[j]; b += hl[j] * hl[j] + hr[j] * hr[j]; }
        const float n = (float)N, ks = 1 - std::exp(-n / (float)FS / .06f), kt = a / n > toneE ? ks : 1 - std::exp(-n / (float)FS / .12f);
        toneE += (a / n - toneE) * kt; haloE += (b / n - haloE) * ks;
        const float most = .16f * toneE, to = haloE > most && haloE > 1e-14f ? std::sqrt(most / haloE) : 1.f, was = haloG;
        haloG += (to - haloG) * ks;
        for (int j = 0; j < N; ++j) { const float g = was + (haloG - was) * (float)(j + 1) / n, h = h0 + (heard - h0) * (float)(j + 1) / n; l[j] += hl[j] * g * h; r[j] += hr[j] * g * h; }
    }
};
}
}
