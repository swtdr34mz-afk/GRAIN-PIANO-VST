/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* The knob (from BA-55's panel, the same ray-traced glossy black seven-lobed knob): here on GRAIN PIANO's piano-black
 * lacquer, its line in gold leaf. */
#include "KnobArt.h"
#include <cmath>
#include <map>
#include <set>
#include <atomic>
#include <vector>

using juce::Colour;
using P2 = juce::Point<float>;
namespace {
constexpr float PI = 3.14159265f;
inline juce::uint32 hashU(juce::uint32 x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
inline float hashF(juce::uint32 x) { return (float)(hashU(x) & 0xffffff) / 16777216.0f; }
}
/* -------------------------------------------------------------------------------------- the knob --- */
/* The glossy black seven-lobed knob, traced from above: a heightfield (the skirt, the lobed body tapering to its flat,
   slightly domed top, the fillet between), its normal at every pixel, glossy black plastic (a little diffuse, the room
   in its gloss by Fresnel: the steep sides mirror the room brightly, the flat top only the soft box), the lamp upper
   right as a sharp highlight, its soft shadow on the panel down and to the left. Four samples a pixel. The shape
   repeats every seventh of a turn, so a few dozen pictures per size serve every angle; each knob's own wear (polish,
   dust, the line's paint) is drawn on top. */
namespace {
struct V3 { float x, y, z; };
inline V3 nrm(V3 v) { float l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); return l > 0 ? V3{ v.x / l, v.y / l, v.z / l } : V3{ 0, 0, 1 }; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline float sstep(float a, float b, float x) { float t = juce::jlimit(0.0f, 1.0f, (x - a) / (b - a)); return t * t * (3.0f - 2.0f * t); }
const V3 LAMP = nrm({ 0.62f, -0.5f, 0.75f });          /* the lamp, upper right (as the toggles see it) */
const V3 VIEW = nrm({ 0.0f, 0.35f, 1.0f });            /* the eye: above, a little in front (as in a photo) */
constexpr float TILT = 0.35f;                           /* a height z shows this much higher on the screen */

/* the studio the gloss mirrors (sharp edges: gloss shows them as they are): a big window upper right behind the lamp
   with its cross bar, a soft box overhead, a pale wall to the left, the dark desk below */
float room(V3 r)
{
    if (r.z < 0.0f) return 0.025f + 0.05f * (1.0f + r.z);
    const float az = std::atan2(r.y, r.x), el = std::asin(juce::jlimit(-1.0f, 1.0f, r.z));
    float v = 0.05f + 0.08f * (1.0f - r.z);
    auto band = [](float x, float lo, float hi, float w) { return sstep(lo - w, lo + w, x) * (1.0f - sstep(hi - w, hi + w, x)); };
    float da = std::remainder(az - (-0.8f), 6.2831853f);
    float win = band(da, -0.6f, 0.6f, 0.012f) * band(el, 0.08f, 1.05f, 0.012f);
    float bar = band(da, -0.03f, 0.03f, 0.006f) + band(el, 0.55f, 0.6f, 0.006f);
    v += 4.5f * win * (1.0f - juce::jmin(1.0f, bar)) * (0.75f + 0.25f * sstep(0.1f, 1.0f, el));
    v += 3.2f * band(r.x, -0.3f, 0.12f, 0.01f) * band(r.y, -0.62f, -0.12f, 0.01f) * sstep(0.6f, 0.62f, r.z);   /* the soft box */
    float dw = std::remainder(az - 2.9f, 6.2831853f);                                             /* a second window, left */
    v += 2.2f * band(dw, -0.35f, 0.35f, 0.012f) * band(el, 0.12f, 0.6f, 0.012f);
    float dl = std::remainder(az - 2.5f, 6.2831853f);
    v += 0.22f * band(dl, -0.8f, 0.8f, 0.15f) * band(el, 0.0f, 0.6f, 0.1f);
    v += 7.0f * sstep(0.985f, 0.995f, dot(r, LAMP));
    return v;
}

/* the knob: a glossy conical skirt, the seven-lobed cap on it (short, nearly upright sides, a flat top with a small
   rounded edge). Heights in units, R the lobes' tips. */
struct KnobShape {
    float R, Rs, rot;
    float lobe(float phi) const                         /* (from a table: the picture is made fast) */
    {
        static const std::vector<float> T = [] {
            std::vector<float> t(4096);
            for (int i = 0; i < 4096; ++i) {
                float c = 0.5f + 0.5f * std::cos(7.0f * (float)i / 4096.0f * 6.2831853f);
                t[(size_t)i] = 0.79f + 0.21f * std::pow(c, 1.5f);
            }
            return t;
        }();
        int i = (int)((phi - rot) * (4096.0f / 6.2831853f)) & 4095;
        return T[(size_t)i];
    }
    float zSkirtTop() const { return 0.22f * R; }
    float zTop() const { return 0.47f * R; }
    float height(float x, float y, int &mat) const
    {
        const float r = std::sqrt(x * x + y * y), phi = std::atan2(x, -y);
        float z = -1.0f;
        mat = 0;
        const float fe = 0.06f * R;
        if (r < Rs) {                                         /* the skirt: a low cone, its edge rounded */
            float zc = 0.22f * R - 0.17f * R * sstep(0.8f * R, Rs - fe, r);
            if (r > Rs - fe) zc *= std::sqrt(juce::jmax(0.0f, 1.0f - std::pow((r - (Rs - fe)) / fe, 2.0f)));
            z = zc;
            mat = 1;
        }
        const float rho = R * lobe(phi), top = 0.97f * rho, zt = zTop(), zs = zSkirtTop(), f = 0.09f * R;
        if (r < rho) {
            float zb;
            auto dome = [&](float rr) { float q = rr / (0.9f * R); return 0.07f * R * (1.0f - q * q); };
            const float zEdge = zt + dome(top - f);              /* (the top's height where its rounded edge begins) */
            if (r <= top - f) zb = zt + dome(r);
            else if (r <= top) {                          /* the rounded top edge */
                float u = (r - (top - f)) / f;
                zb = zEdge - f * (1.0f - std::sqrt(juce::jmax(0.0f, 1.0f - u * u)));
            } else zb = zs + (zEdge - f - zs) * (rho - r) / (rho - top);
            if (zb > z) { z = zb; mat = 2; }
        }
        return z;
    }
};

/* the picture: one sample a pixel - the height seen at each pixel (the eye's ray found in a few steps, the knob being
   low and seen nearly from above), the slope from the neighbours' heights, the edge smoothed by its distance */
juce::Image renderKnob(float d, float rot, float px)
{
    const float S = d * 1.32f + 18.0f;                    /* (the component's size: the picture fills it) */
    const int N = juce::jmax(8, (int)std::ceil(S * px));
    juce::Image img(juce::Image::ARGB, N, N, true, juce::SoftwareImageType());
    KnobShape k{ d * 0.5f, d * 0.59f, rot };
    const float R = k.R, c = (float)N / px * 0.5f, step = 1.0f / px;
    std::vector<float> H((size_t)(N * N), -1.0f);
    std::vector<unsigned char> M((size_t)(N * N), 0);
    for (int py = 0; py < N; ++py)
        for (int pxl = 0; pxl < N; ++pxl) {
            const float X = ((float)pxl + 0.5f) * step - c, Y = ((float)py + 0.5f) * step - c;
            if (X * X + (Y + 0.1f * R) * (Y + 0.1f * R) > k.Rs * k.Rs * 1.06f) continue;   /* (nothing there) */
            int m;
            float z = k.height(X, Y, m);
            for (int it = 0; it < 3 && m != 0; ++it) {    /* the eye's ray: a point z high shows TILT z higher */
                int m2;
                float z2 = k.height(X, Y + TILT * z, m2);
                if (m2 == 0) break;
                z = z2; m = m2;
            }
            H[(size_t)(py * N + pxl)] = m ? z : -1.0f;
            M[(size_t)(py * N + pxl)] = (unsigned char)m;
        }
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    for (int py = 0; py < N; ++py)
        for (int pxl = 0; pxl < N; ++pxl) {
            const float X = ((float)pxl + 0.5f) * step - c, Y = ((float)py + 0.5f) * step - c;
            /* the shadow on the panel, down and to the left */
            float qx = X + 0.14f * R, qy = Y - 0.1f * R;
            float dd = std::sqrt(qx * qx + qy * qy) - k.Rs * 0.98f;
            float edge = c - juce::jmax(std::abs(X), std::abs(Y));
            float sh = 0.7f * std::exp(-juce::jmax(0.0f, dd) / (0.12f * R)) * sstep(0.0f, 7.0f, edge);
            const size_t i = (size_t)(py * N + pxl);
            const int m = M[i];
            if (m == 0) {
                if (sh > 0.004f) bd.setPixelColour(pxl, py, juce::Colour::fromFloatRGBA(0, 0, 0, sh));
                continue;
            }
            auto at = [&](int x, int y) {
                x = juce::jlimit(0, N - 1, x); y = juce::jlimit(0, N - 1, y);
                float h = H[(size_t)(y * N + x)];
                return h < 0.0f ? H[i] : h;
            };
            float gx = (at(pxl + 1, py) - at(pxl - 1, py)) / (2.0f * step);
            float gs = (at(pxl, py + 1) - at(pxl, py - 1)) / (2.0f * step);
            float gy = gs / juce::jmax(0.2f, 1.0f + TILT * gs);   /* (the slope along the panel, not the screen) */
            gx = juce::jlimit(-12.0f, 12.0f, gx); gy = juce::jlimit(-12.0f, 12.0f, gy);
            V3 n = nrm({ -gx, -gy, 1.0f });
            float nv = juce::jmax(0.0f, dot(n, VIEW));
            V3 rr{ 2.0f * nv * n.x - VIEW.x, 2.0f * nv * n.y - VIEW.y, 2.0f * nv * n.z - VIEW.z };
            float F = 0.045f + 0.955f * std::pow(1.0f - nv, 5.0f);
            float diff = juce::jmax(0.0f, dot(n, LAMP));
            const float wy = Y + TILT * H[i];
            float ao = m == 1 ? 0.35f + 0.65f * sstep(0.0f, 0.12f * R, std::sqrt(X * X + wy * wy) - R * 0.8f) : 1.0f;
            float v = (0.008f + 0.025f * diff + (m == 1 ? 0.85f : 1.0f) * F * room(rr)) * ao;
            auto tone = [](float x) { return juce::jlimit(0.0f, 1.0f, x / (1.0f + 0.6f * x) * 1.3f); };
            /* the outline against the panel: smoothed by its distance (the skirt's circle, seen TILT higher) */
            const float ys = Y + TILT * 0.05f * R;
            float a = juce::jlimit(0.0f, 1.0f, (k.Rs - std::sqrt(X * X + ys * ys)) * px + 0.5f);
            float alpha = a + (1.0f - a) * sh, wr = a / juce::jmax(1e-4f, alpha);
            bd.setPixelColour(pxl, py, juce::Colour::fromFloatRGBA(tone(v * 0.97f) * wr, tone(v * 0.98f) * wr, tone(v * 1.02f) * wr, alpha));
        }
    return img;
}

/* the pictures made in the background (two threads, shared by every window) and a count the panel watches */
static juce::ThreadPool *pool = nullptr;      /* (made with the first window, ended with the last: no threads in statics) */
static juce::ThreadPool &picturePool() { if (pool == nullptr) pool = new juce::ThreadPool(2); return *pool; }
static std::atomic<int> &pictureGeneration() { static std::atomic<int> g{ 0 }; return g; }

/* the knobs' pictures: made in the background (all 36 angles of a size, two threads), shared by every window; until
   an angle is there, the nearest one made stands in (the first of a size is made at once) */
struct KnobPictures {
    juce::CriticalSection lock;
    std::map<juce::String, juce::Image> made;
    std::set<juce::String> sizesQueued;
    static KnobPictures *&get() { static KnobPictures *k = nullptr; return k; }
    static KnobPictures &instance() { auto *&k = get(); if (k == nullptr) k = new KnobPictures(); return *k; }
    static void release() { auto *&k = get(); if (k) { delete k; k = nullptr; } }
    static juce::String key(float d, float px, int q) { return juce::String(d, 1) + "/" + juce::String(px, 2) + "/" + juce::String(q); }
};
constexpr int KNOB_STEPS = 36;
juce::Image knobPicture(float d, float px, int q)
{
    auto &K = KnobPictures::instance();
    const float period = 2.0f * PI / 7.0f;
    juce::Image found;
    bool queue = false;
    {
        const juce::ScopedLock sl(K.lock);
        auto it = K.made.find(KnobPictures::key(d, px, q));
        if (it != K.made.end()) return it->second;
        for (int o = 1; o <= KNOB_STEPS / 2 && !found.isValid(); ++o)
            for (int sgn : { -1, 1 }) {
                auto j = K.made.find(KnobPictures::key(d, px, ((q + sgn * o) % KNOB_STEPS + KNOB_STEPS) % KNOB_STEPS));
                if (j != K.made.end()) { found = j->second; break; }
            }
        const juce::String sizeKey = juce::String(d, 1) + "/" + juce::String(px, 2);
        if (!K.sizesQueued.count(sizeKey)) { K.sizesQueued.insert(sizeKey); queue = true; }
    }
    if (!found.isValid()) {                               /* (the first of its size: made now) */
        found = renderKnob(d, (float)q * period / (float)KNOB_STEPS, px);
        const juce::ScopedLock sl(K.lock);
        K.made[KnobPictures::key(d, px, q)] = found;
    }
    if (queue)
        for (int a = 0; a < KNOB_STEPS; ++a)
            picturePool().addJob([d, px, a, period] {
                auto &KK = KnobPictures::instance();
                {
                    const juce::ScopedLock sl(KK.lock);
                    if (KK.made.count(KnobPictures::key(d, px, a))) return;
                }
                auto im = renderKnob(d, (float)a * period / (float)KNOB_STEPS, px);
                const juce::ScopedLock sl(KK.lock);
                KK.made[KnobPictures::key(d, px, a)] = im;
                pictureGeneration().fetch_add(1);
            });
    return found;
}

/* the pictures' pixels a unit */
float pixelsPerUnit(juce::Graphics &g)
{
    /* (three sizes only: 1.5, 2 or 3 pixels a unit - resizing seldom makes new pictures) */
    float s = g.getInternalContext().getPhysicalPixelScaleFactor();
    return s > 2.05f ? 3.0f : s > 1.45f ? 2.0f : 1.5f;
}
} // namespace

float gp_ui::knobLineAngle(float rot)
{
    const float period = 2.0f * PI / 7.0f;
    const int STEPS = 36;
    float m = std::fmod(rot, period);
    if (m < 0) m += period;
    const int qi = juce::roundToInt(m / period * STEPS);
    return rot - m + (float)qi * period / (float)STEPS;
}
void gp_ui::paintKnob(juce::Graphics &g, P2 c, float d, float angle, juce::uint32 v)
{
    const float R = d * 0.5f;
    const float rot = angle + (hashF(v * 3u + 1u) - 0.5f) * 0.05f;
    const float period = 2.0f * PI / 7.0f;
    const int STEPS = 36;
    float m = std::fmod(rot, period);
    if (m < 0) m += period;
    const int qi = juce::roundToInt(m / period * STEPS);     /* (0..STEPS: at the top end it is the next lobe's 0) */
    const int q = qi % STEPS;
    const float qrot = (float)qi * period / (float)STEPS;    /* (qi, not q: with q the line jumped a seventh of a turn back
                                                                just below every lobe's end - a knob turned by MIDI landed
                                                                there now and then and twitched backwards) */
    const float px = pixelsPerUnit(g);
    const juce::Image pic = knobPicture(d, px, q);
    const float S = d * 1.32f + 18.0f;
    g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    g.drawImage(pic, juce::Rectangle<float>(c.x - S * 0.5f, c.y - S * 0.5f, S, S));
    /* the line lies on the flat top (0.47 R up: seen that much higher); the dot on the skirt below it */
    const float ar = rot - m + qrot;                          /* (= knobLineAngle(rot)) */                          /* (the picture's own angle: the line sits on its lobe) */
    const float sx = std::sin(ar), sy = -std::cos(ar);
    const float lift = TILT * 0.52f * R, liftS = TILT * 0.12f * R;
    float wear = hashF(v + 5u);
    Colour paint = Colour(0xffe9c46a).interpolatedWith(Colour(0xffb8913f), wear * 0.6f);   /* (gold leaf, worn here and there) */
    const float w = R * 0.085f;
    juce::Path ptr;
    ptr.startNewSubPath(c.x + sx * R * 0.12f, c.y + sy * R * 0.12f - lift);
    ptr.lineTo(c.x + sx * R * 0.74f, c.y + sy * R * 0.74f - lift);
    g.setColour(Colour(0x50000000));
    g.strokePath(ptr, juce::PathStrokeType(w + 1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), juce::AffineTransform::translation(0.4f, 0.8f));
    g.setColour(paint);
    g.strokePath(ptr, juce::PathStrokeType(w, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    /* the dot on the skirt: a short white bar where the skirt meets the panel's scale */
    juce::Path dot;
    dot.startNewSubPath(c.x + sx * R * 1.0f, c.y + sy * R * 1.0f - liftS);
    dot.lineTo(c.x + sx * R * 1.11f, c.y + sy * R * 1.11f - liftS * 0.7f);
    g.setColour(paint.withAlpha(0.92f));
    g.strokePath(dot, juce::PathStrokeType(w * 0.95f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    /* this knob's own: a thumb's smear on the gloss, dust at the foot of the lobes */
    if (hashF(v + 11u) > 0.45f) {
        P2 tc(c.x - R * 0.15f + R * 0.3f * hashF(v + 2u), c.y + R * 0.1f - lift);
        juce::ColourGradient tp(Colour(0x0cffffff), tc.x, tc.y, Colour(0x00ffffff), tc.x + R * 0.28f, tc.y, true);
        g.setGradientFill(tp);
        g.fillEllipse(tc.x - R * 0.28f, tc.y - R * 0.28f, R * 0.56f, R * 0.56f);
    }
    for (int k = 0; k < 7; ++k) {
        if ((hashU(v * 7u + (juce::uint32)k) & 3u) != 0u) continue;
        float va = ar + ((float)k + 0.5f) * period, vr = R * 0.86f;
        g.setColour(Colour(0x40a7a29a));
        g.fillEllipse(c.x + std::sin(va) * vr - 0.6f, c.y - std::cos(va) * vr - liftS - 0.5f, 1.2f, 1.1f);
    }
}

void gp_ui::releaseKnobPictures()
{
    if (pool != nullptr) { pool->removeAllJobs(true, 10000); delete pool; pool = nullptr; }
    KnobPictures::release();
}
int gp_ui::knobPictureGeneration() { return pictureGeneration().load(); }
void gp_ui::waitForKnobPictures() { if (pool != nullptr) while (pool->getNumJobs() > 0) juce::Thread::sleep(20); }
