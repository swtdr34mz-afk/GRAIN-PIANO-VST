/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
#include "PluginEditor.h"
#include "KnobArt.h"
#include "SwtdGesture.h"
#include "SwtdMidiLearn.h"
#include "SwtdPresets.h"
#include "BinaryData.h"
#include "WindowSize.h"
#include <cmath>
#include <atomic>

using namespace gp_ui;
using juce::Colour;
using P2 = juce::Point<float>;
using R2 = juce::Rectangle<float>;

namespace {
constexpr float PI = 3.14159265f;
constexpr float SWEEP = 145.0f * PI / 180.0f;     /* a knob turns +-145 degrees from straight up */
constexpr float ART = 2.0f;                        /* the background's pixels per unit */
/* the colours: piano-black lacquer, gold leaf for the print, one warm light for everything that glows */
const Colour LACQ(0xff0b0a0c), GOLD(0xffd9b25f), GOLD_DIM(0xff9c7d3e), LIGHT(0xfff0b54a), INK(0xffe8dcc0);
const R2 DISPLAY(250.0f, 84.0f, 780.0f, 250.0f);

inline juce::uint32 hashU(juce::uint32 x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
inline float hashF(juce::uint32 x) { return (float)(hashU(x) & 0xffffff) / 16777216.0f; }
inline float sstep(float a, float b, float x) { float t = juce::jlimit(0.0f, 1.0f, (x - a) / (b - a)); return t * t * (3.0f - 2.0f * t); }

/* ---- the fonts (made with the first window, freed with the last) ---- */
struct Fonts {
    juce::Typeface::Ptr wide, semi, pixel;
};
Fonts *fonts = nullptr;
Fonts &F()
{
    if (fonts == nullptr) {
        fonts = new Fonts();
        fonts->wide = juce::Typeface::createSystemTypefaceFor(BinaryData::MichromaRegular_ttf, BinaryData::MichromaRegular_ttfSize);
        fonts->semi = juce::Typeface::createSystemTypefaceFor(BinaryData::FiraSansSemiBold_ttf, BinaryData::FiraSansSemiBold_ttfSize);
        fonts->pixel = juce::Typeface::createSystemTypefaceFor(BinaryData::PressStart2PRegular_ttf, BinaryData::PressStart2PRegular_ttfSize);
    }
    return *fonts;
}
juce::Font wide(float h) { return juce::Font(juce::FontOptions(F().wide).withHeight(h)); }
juce::Font semi(float h) { return juce::Font(juce::FontOptions(F().semi).withHeight(h)); }
juce::Font pixel(float h) { return juce::Font(juce::FontOptions(F().pixel).withHeight(h)); }

/* text that fits its width: squeezed a little (never below 80 %), else smaller */
void fitText(juce::Graphics &g, const juce::String &t, R2 r, juce::Font f, juce::Justification j = juce::Justification::centred)
{
    float w = juce::GlyphArrangement::getStringWidth(f, t);
    if (w > r.getWidth()) {
        const float sq = juce::jmax(0.8f, r.getWidth() / w);
        f = f.withHorizontalScale(sq);
        w *= sq;
        if (w > r.getWidth()) f = f.withHeight(f.getHeight() * r.getWidth() / w);
    }
    g.setFont(f);
    g.drawText(t, r, j, false);
}

/* gold leaf print on the lacquer: the leaf, its edge catching the lamp, worn thin here and there */
void goldPrint(juce::Graphics &g, const juce::String &t, R2 r, juce::Font f, juce::uint32 seed,
               juce::Justification j = juce::Justification::centred)
{
    g.setColour(Colour(0x90000000));
    fitText(g, t, r.translated(0.0f, 0.8f), f, j);
    juce::ColourGradient cg(Colour(0xfff3d58e), r.getX(), r.getY(), Colour(0xffa98235), r.getX() + r.getHeight() * 0.6f, r.getBottom(), false);
    cg.addColour(0.45, GOLD.interpolatedWith(Colour(0xffc79d4c), hashF(seed)));
    g.setGradientFill(cg);
    fitText(g, t, r, f, j);
}

/* ---- the background: piano-black lacquer, pixel by pixel ----
   A deep warm black with a faint depth; the desk lamp (above the panel's top left) seen in the gloss as a broad soft
   pool and its softbox mirrored as a blurred bright patch; in that light only, the polish's fine circular swirls,
   a fingerprint or two; dust settled between the parts, never on them. */
juce::Image lacquer(int w, int h, float scale, const std::vector<R2> &parts)
{
    juce::Image img(juce::Image::RGB, w, h, false, juce::SoftwareImageType());
    juce::Image::BitmapData bd(img, juce::Image::BitmapData::writeOnly);
    const float W = (float)w / scale, H = (float)h / scale;
    /* the softbox's mirror image: a soft rounded patch up left */
    const float bx = W * 0.1f, by = H * 0.475f, bw = W * 0.11f, bh = H * 0.02f;   /* (in the free lacquer under the left macro) */
    for (int y = 0; y < h; ++y) {
        const float Y = (float)y / scale;
        auto *row = bd.getLinePointer(y);
        for (int x = 0; x < w; ++x) {
            const float X = (float)x / scale;
            /* the broad pool: brighter towards the lamp, the lacquer's depth */
            const float dx = (X - W * 0.18f) / W, dy = (Y + H * 0.15f) / H;
            const float pool = 0.055f * std::exp(-(dx * dx * 2.2f + dy * dy * 1.6f));
            /* the softbox, blurred (the lacquer is a mirror, but a soft one) */
            const float qx = std::abs(X - bx) - bw * 0.5f, qy = std::abs(Y - by) - bh * 0.5f;
            const float out = std::sqrt(juce::jmax(0.0f, qx) * juce::jmax(0.0f, qx) + juce::jmax(0.0f, qy) * juce::jmax(0.0f, qy)) + juce::jmin(0.0f, juce::jmax(qx, qy));
            const float box = 0.07f * (1.0f - sstep(-3.0f, 16.0f, out)) * (0.75f + 0.25f * sstep(-bh, bh, Y - by));
            /* the window behind the player, mirrored along the top edge: a long soft band */
            const float band = 0.03f * std::exp(-((Y - H * 0.035f) * (Y - H * 0.035f)) / (2.0f * 18.0f * 18.0f)) * sstep(0.0f, W * 0.3f, X) * (1.0f - sstep(W * 0.55f, W * 0.95f, X));
            float v = 0.028f + pool + band + box * 0.0f;
            const float lit = juce::jlimit(0.0f, 1.0f, (pool + band) * 9.0f);
            /* the polish's swirls: fine circles around a few centres, only where the light falls */
            if (lit > 0.02f) {
                const juce::uint32 cell = (juce::uint32)((int)(X / 90.0f) * 73 + (int)(Y / 90.0f) * 131);
                const float cx = ((int)(X / 90.0f) + hashF(cell)) * 90.0f, cy = ((int)(Y / 90.0f) + hashF(cell + 7u)) * 90.0f;
                const float rr = std::sqrt((X - cx) * (X - cx) + (Y - cy) * (Y - cy));
                const float sw = std::sin(rr * 2.6f + hashF(cell + 3u) * 6.0f) * std::sin(rr * 0.37f + 1.0f);
                v += lit * 0.006f * juce::jmax(0.0f, sw);
                const float n = hashF((juce::uint32)(x * 7919 + y * 104729));
                v += lit * 0.004f * (n - 0.5f);    /* (the clear coat's faint orange peel) */
            }
            const float r = v * 1.02f, gg = v * 0.98f, b = v * 1.04f;
            row[x * 3 + 0] = (juce::uint8)juce::jlimit(0, 255, (int)(b * 255.0f));
            row[x * 3 + 1] = (juce::uint8)juce::jlimit(0, 255, (int)(gg * 255.0f));
            row[x * 3 + 2] = (juce::uint8)juce::jlimit(0, 255, (int)(r * 255.0f));
        }
    }
    {   /* dust, between the parts only; a fingerprint near the macros, seen in the light */
        juce::Graphics g(img);
        g.addTransform(juce::AffineTransform::scale(scale));
        for (int i = 0; i < 1400; ++i) {
            const P2 p(hashF((juce::uint32)i * 3u + 1u) * W, hashF((juce::uint32)i * 3u + 2u) * H);
            bool onPart = false;
            for (auto &pr : parts) if (pr.expanded(3.0f).contains(p)) { onPart = true; break; }
            if (onPart) continue;
            const float s = 0.35f + 0.9f * hashF((juce::uint32)i * 5u + 9u);
            g.setColour(Colour(0xffb8b0a0).withAlpha(0.05f + 0.12f * hashF((juce::uint32)i + 77u)));
            g.fillEllipse(p.x, p.y, s, s * (0.7f + 0.5f * hashF((juce::uint32)i + 5u)));
        }
    }
    return img;
}

std::atomic<juce::Image *> background{ nullptr };
void releaseBackground() { delete background.exchange(nullptr); }
} // namespace

UiResources::~UiResources()
{
    releaseKnobPictures();
    releaseBackground();
    delete fonts;
    fonts = nullptr;
}

/* ---------------------------------------------------------------------------------------- control --- */
int Control::value() const { return panel.proc.value(param); }
float Control::norm() const
{
    const int lo = gpx::minOf(param), hi = gpx::maxOf(param);
    return (float)(value() - lo) / (float)juce::jmax(1, hi - lo);
}
void Control::setValue(int v)
{
    auto *p = panel.proc.param(param);
    p->setValueNotifyingHost(p->convertTo0to1((float)juce::jlimit(gpx::minOf(param), gpx::maxOf(param), v)));
}
bool Control::hostMenu(const juce::MouseEvent &e)
{
    menuClick = e.mods.isPopupMenu();
    if (!menuClick) return false;
    swtd::MidiLearn::showMenuFor(*this, panel.proc.param(param));
    return true;
}

/* ------------------------------------------------------------------------------------------- knob --- */
bool Knob::hitTest(int x, int y)
{
    const float cx = (float)getWidth() * 0.5f, cy = d * 0.5f + 12.0f;
    return std::hypot((float)x - cx, (float)y - cy) < d * 0.62f || y > (int)(d + 14.0f);
}
void Knob::paint(juce::Graphics &g)
{
    const float n = norm();
    const P2 c((float)getWidth() * 0.5f, d * 0.5f + 12.0f);
    /* the scale on the lacquer: fine gold ticks, the arc lit up to the value */
    const int ticks = gpx::isList(param) ? juce::jmax(2, gpx::listCount(param)) : 11;
    for (int i = 0; i < ticks; ++i) {
        const float a = -SWEEP + 2.0f * SWEEP * (float)i / (float)(ticks - 1);
        const float r0 = d * 0.6f, r1 = d * (i == 0 || i == ticks - 1 ? 0.7f : 0.66f);
        g.setColour(GOLD_DIM.withAlpha(0.75f));
        g.drawLine(c.x + std::sin(a) * r0, c.y - std::cos(a) * r0, c.x + std::sin(a) * r1, c.y - std::cos(a) * r1, 1.0f);
    }
    {
        juce::Path arc;
        const float r = d * 0.6f;
        arc.addCentredArc(c.x, c.y, r, r, 0.0f, -SWEEP, -SWEEP + 2.0f * SWEEP * n, true);
        g.setColour(LIGHT.withAlpha(0.18f));
        g.strokePath(arc, juce::PathStrokeType(3.2f));
        g.setColour(LIGHT.withAlpha(0.65f));
        g.strokePath(arc, juce::PathStrokeType(1.1f));
    }
    paintKnob(g, c, d, -SWEEP + 2.0f * SWEEP * n, variant);
    /* its value under it, in the panel's warm light */
    const R2 vr(0.0f, d + 18.0f, (float)getWidth(), 15.0f);
    g.setColour(hover || dragging ? LIGHT : LIGHT.withAlpha(0.78f));
    fitText(g, shownText, vr, semi(12.5f));
}
void Knob::mouseDown(const juce::MouseEvent &e)
{
    if (hostMenu(e)) return;
    startV = (float)value();
    dragging = true;
    swtd::gestureBegin(panel.proc.param(param));
}
void Knob::mouseDrag(const juce::MouseEvent &e)
{
    if (menuClick || e.mods.isPopupMenu()) return;
    const float range = (float)(gpx::maxOf(param) - gpx::minOf(param));
    float sens = e.mods.isShiftDown() ? 900.0f : 220.0f;
    if (gpx::isList(param)) sens = juce::jmax(60.0f, 22.0f * range);
    const float y = (float)(-e.getDistanceFromDragStartY() + e.getDistanceFromDragStartX() * 0.25f);
    setValue(juce::roundToInt(startV + y / sens * range));
}
void Knob::mouseUp(const juce::MouseEvent &)
{
    dragging = false;
    if (!menuClick) swtd::gestureEnd(panel.proc.param(param));
    menuClick = false;
    repaint();
}
void Knob::mouseDoubleClick(const juce::MouseEvent &e)
{
    if (e.mods.isPopupMenu()) return;
    auto *p = panel.proc.param(param);
    swtd::gestureBegin(p);
    setValue(param < gp::NK ? gp::PRESET_K[panel.proc.program.load() % NPRESET][param] : gpx::defaultOf(param));
    swtd::gestureEnd(p);
}
void Knob::mouseWheelMove(const juce::MouseEvent &, const juce::MouseWheelDetails &w)
{
    const int st = swtd::wheelSteps(this, w);
    if (st == 0) return;
    swtd::gestureTouch(this, panel.proc.param(param));
    const int range = gpx::maxOf(param) - gpx::minOf(param);
    setValue(value() + st * (gpx::isList(param) || range <= 24 ? 1 : 2));
}

/* --------------------------------------------------------------------------------------- buttons --- */
void CapButton::paint(juce::Graphics &g)
{
    const float l = lit ? lit() : 0.0f;
    shown = l;
    auto r = getLocalBounds().toFloat().reduced(3.0f);
    const float cr = r.getHeight() * 0.32f;
    /* its shadow, the gold ring, the black cap */
    g.setColour(Colour(0x70000000));
    g.fillRoundedRectangle(r.translated(0.0f, 1.6f), cr);
    juce::ColourGradient ring(Colour(0xfff0d28a), r.getX(), r.getY(), Colour(0xff7c5d24), r.getX(), r.getBottom(), false);
    g.setGradientFill(ring);
    g.fillRoundedRectangle(r, cr);
    auto cap = r.reduced(1.6f);
    if (down) cap = cap.translated(0.0f, 0.6f);
    juce::ColourGradient cg(Colour(0xff2a272b), cap.getX(), cap.getY(), Colour(0xff09080a), cap.getX(), cap.getBottom(), false);
    g.setGradientFill(cg);
    g.fillRoundedRectangle(cap, cr - 1.0f);
    if (l > 0.01f) {                               /* lit from inside: the middle brightest, deeper to the edge */
        juce::ColourGradient glow(LIGHT.withAlpha(0.55f * l), cap.getCentreX(), cap.getCentreY(),
                                  LIGHT.withAlpha(0.0f), cap.getX(), cap.getY(), true);
        g.setGradientFill(glow);
        g.fillRoundedRectangle(cap, cr - 1.0f);
    }
    /* the cap's gloss: the lamp's softbox as a soft band at the top */
    juce::ColourGradient gl(Colour(0x22ffffff), cap.getX(), cap.getY(), Colour(0x00ffffff), cap.getX(), cap.getY() + cap.getHeight() * 0.5f, false);
    g.setGradientFill(gl);
    g.fillRoundedRectangle(cap.reduced(1.5f, 1.0f).withHeight(cap.getHeight() * 0.5f), cr - 2.0f);
    g.setColour(l > 0.5f ? Colour(0xfffff1cf) : GOLD.withAlpha(0.95f));
    fitText(g, text, cap.reduced(4.0f, 0.0f), semi(13.0f));
}
void CapButton::mouseDown(const juce::MouseEvent &e)
{
    down = true;
    repaint();
    if (onPress) onPress(e);
}

/* ------------------------------------------------------------------------------------------ cloud --- */
void Cloud::step()
{
    proc.view(v);
    ++frame;
    const int w = juce::jmax(8, getWidth() / 2), h = juce::jmax(8, getHeight() / 2);
    if (w != gw || h != gh) { gw = w; gh = h; acc.assign((size_t)(w * h), 0.0f); glow = juce::Image(juce::Image::ARGB, w, h, true, juce::SoftwareImageType()); motes.clear(); }
    for (auto &a : acc) a *= 0.9f;
    const float W = (float)getWidth(), H = (float)getHeight();
    const float top = 34.0f, bot = H - 40.0f, mid = (top + bot) * 0.5f, band = (bot - top) * 0.5f;
    for (int i = 0; i < v.ng; ++i) {
        const float lv = (float)v.glvl[i] / 255.0f;
        if (lv < 0.02f) continue;
        const juce::uint32 hs = hashU((juce::uint32)i * 977u + v.gvoice[i] * 31u);
        const float x = 16.0f + (W - 32.0f) * (float)v.gpos[i] / 255.0f;
        const float lane = ((float)v.gvoice[i] - 3.5f) / 4.0f;
        const float y = mid + band * (0.55f * lane + 0.35f * (hashF(hs) - 0.5f));
        /* the grain's light into the glow (a soft dab) */
        const int cx = (int)(x * 0.5f), cy = (int)(y * 0.5f);
        for (int dy = -5; dy <= 5; ++dy)
            for (int dx = -5; dx <= 5; ++dx) {
                const int px = cx + dx, py = cy + dy;
                if (px < 0 || py < 0 || px >= gw || py >= gh) continue;
                acc[(size_t)(py * gw + px)] += lv * 0.16f * std::exp(-(float)(dx * dx + dy * dy) * 0.14f);
            }
        /* and motes that rise from it, drifting, fading */
        for (int sp = 0; sp < 3; ++sp) if (rnd() < 0.7f * lv && motes.size() < 1400)
            motes.push_back({ x + (rnd() - 0.5f) * 6.0f, y + (rnd() - 0.5f) * 6.0f, (rnd() - 0.5f) * 0.35f, -0.25f - 0.5f * rnd(),
                              1.0f, 0.6f + 1.6f * rnd() * lv, rnd() });
    }
    for (auto &m : motes) {
        m.x += m.vx; m.y += m.vy;
        m.vx += (rnd() - 0.5f) * 0.05f;
        m.life -= 0.012f + 0.01f * m.heat;
    }
    motes.erase(std::remove_if(motes.begin(), motes.end(), [](const Mote &m) { return m.life <= 0.0f; }), motes.end());
    juce::Image::BitmapData bd(glow, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < gh; ++y)
        for (int x = 0; x < gw; ++x) {
            const float a = juce::jmin(1.0f, acc[(size_t)(y * gw + x)]);
            const float t = juce::jmin(1.0f, a * 1.6f);
            bd.setPixelColour(x, y, Colour::fromFloatRGBA(1.0f, 0.62f + 0.3f * t, 0.22f + 0.6f * t * t, a * 0.9f));
        }
    repaint();
}

void Cloud::paint(juce::Graphics &g)
{
    const R2 r = getLocalBounds().toFloat();
    const float W = r.getWidth(), H = r.getHeight();
    /* the screen behind the glass */
    juce::ColourGradient bg(Colour(0xff0b0c12), W * 0.5f, H * 0.45f, Colour(0xff020203), 0.0f, 0.0f, true);
    g.setGradientFill(bg);
    g.fillRect(r);
    const float top = 34.0f, bot = H - 40.0f, mid = (top + bot) * 0.5f, band = (bot - top) * 0.5f;
    /* the sample's outline: the note's loudness along it, mirrored, a faint gold wire */
    {
        juce::Path p, q;
        for (int i = 0; i < 96; ++i) {
            const float x = 16.0f + (W - 32.0f) * (float)i / 95.0f, a = band * 0.92f * (float)v.env[i] / 255.0f;
            if (i == 0) { p.startNewSubPath(x, mid - a); q.startNewSubPath(x, mid + a); }
            else { p.lineTo(x, mid - a); q.lineTo(x, mid + a); }
        }
        g.setColour(GOLD.withAlpha(0.22f));
        g.strokePath(p, juce::PathStrokeType(1.0f));
        g.strokePath(q, juce::PathStrokeType(1.0f));
        g.setColour(GOLD.withAlpha(0.06f));
        g.drawHorizontalLine((int)mid, 16.0f, W - 16.0f);
    }
    /* the voices' places as they scan through their notes */
    for (int i = 0; i < G_NV; ++i) {
        if (!v.von[i]) continue;
        const float x = 16.0f + (W - 32.0f) * (float)v.vpos[i] / 255.0f;
        juce::ColourGradient cg(LIGHT.withAlpha(0.0f), x, top, LIGHT.withAlpha(0.0f), x, bot, false);
        cg.addColour(0.5, LIGHT.withAlpha(0.32f));
        g.setGradientFill(cg);
        g.fillRect(x - 0.6f, top, 1.2f, bot - top);
    }
    /* the grains' light, and the motes */
    if (glow.isValid()) {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(glow, r, juce::RectanglePlacement::stretchToFit);
    }
    for (auto &m : motes) {
        const float a = juce::jlimit(0.0f, 1.0f, m.life) * 0.9f, s = m.size;
        g.setColour(Colour(0xffffc56a).interpolatedWith(Colour(0xfffff3d6), m.heat).withAlpha(a * 0.35f));
        g.fillEllipse(m.x - s * 1.8f, m.y - s * 1.8f, s * 3.6f, s * 3.6f);
        g.setColour(Colour(0xfffff0cc).withAlpha(a));
        g.fillEllipse(m.x - s * 0.5f, m.y - s * 0.5f, s, s);
    }
    /* the words: the preset in the handheld's pixel type, the macros, the tempo */
    g.setColour(LIGHT);
    fitText(g, preset, R2(16.0f, 10.0f, W * 0.6f, 16.0f), pixel(12.0f), juce::Justification::centredLeft);
    g.setColour(INK.withAlpha(0.65f));
    fitText(g, (v.hostTempo ? "DAW " : "") + juce::String(juce::roundToInt(v.bpm)) + " BPM", R2(W - 176.0f, 10.0f, 160.0f, 16.0f),
            semi(13.0f), juce::Justification::centredRight);
    if (v.memory) {
        g.setColour(LIGHT.withAlpha(0.6f + 0.4f * std::sin((float)frame * 0.12f)));
        fitText(g, "MEMORY", R2(W * 0.5f - 60.0f, 10.0f, 120.0f, 16.0f), pixel(10.0f));
    }
    /* the LOOP: its bars, the notes in it, where it is */
    {
        const R2 lr(16.0f, H - 26.0f, W - 32.0f, 12.0f);
        const int bars = juce::jmax(1, v.loopBars);
        g.setColour(GOLD.withAlpha(0.18f));
        g.drawRect(lr, 1.0f);
        for (int b = 1; b < bars; ++b)
            g.fillRect(lr.getX() + lr.getWidth() * (float)b / (float)bars, lr.getY(), 1.0f, lr.getHeight());
        for (int i = 0; i < v.nev; ++i) {
            if (v.evKind[i] != 0) continue;
            const float x = lr.getX() + lr.getWidth() * v.evWhere[i];
            const float y = lr.getBottom() - 2.0f - (lr.getHeight() - 4.0f) * juce::jlimit(0.0f, 1.0f, (v.evPitch[i] - 36.0f) / 60.0f);
            g.setColour(LIGHT.withAlpha(0.8f));
            g.fillRect(x - 1.0f, y - 1.0f, 2.0f, 2.0f);
        }
        if (v.loopPlay || v.loopRec) {
            const float x = lr.getX() + lr.getWidth() * v.loopWhere;
            g.setColour(v.loopRec == 2 ? Colour(0xffff6a4a) : LIGHT);
            g.fillRect(x - 1.0f, lr.getY() - 2.0f, 2.0f, lr.getHeight() + 4.0f);
        }
        g.setColour(INK.withAlpha(0.55f));
        juce::String st = v.loopRec == 1 ? "COUNT-IN" : v.loopRec == 2 ? "REC" : v.loopPlay ? "PLAY" : "LOOP";
        fitText(g, st + "  " + juce::String(bars) + (bars == 1 ? " BAR" : " BARS"), R2(W - 176.0f, H - 44.0f, 160.0f, 14.0f),
                semi(11.5f), juce::Justification::centredRight);
        fitText(g, macro1 + "   " + macro2, R2(16.0f, H - 44.0f, W * 0.6f, 14.0f), semi(11.5f), juce::Justification::centredLeft);
    }
    /* the glass: its reflection (soft, no edges), the bezel's shadow at the top */
    juce::ColourGradient refl(Colour(0x14ffffff), 0.0f, 0.0f, Colour(0x00ffffff), W * 0.45f, H * 0.7f, false);
    g.setGradientFill(refl);
    g.fillRect(r);
    juce::ColourGradient sh(Colour(0x80000000), 0.0f, 0.0f, Colour(0x00000000), 0.0f, 10.0f, false);
    g.setGradientFill(sh);
    g.fillRect(r.withHeight(10.0f));
}

/* ------------------------------------------------------------------------------------------ panel --- */
Panel::Panel(GpProcessor &p) : proc(p), cloud(p)
{
    setSize(W, H);
    build();
    startTimerHz(30);
}
Panel::~Panel() { stopTimer(); }

Knob *Panel::knob(int param, P2 c, float d, const juce::String &label)
{
    auto k = std::make_unique<Knob>(*this, param, d, (juce::uint32)(param * 7 + 3));
    const float w = d < 60.0f ? 78.0f : 150.0f;
    k->setBounds(R2(c.x - w * 0.5f, c.y - d * 0.5f - 12.0f, w, d + 36.0f).toNearestInt());
    k->setName(label);
    labels.push_back({ label, { c.x, c.y - d * 0.5f - 22.0f }, d < 60.0f ? 13.0f : 14.0f, false });
    auto *raw = k.get();
    addAndMakeVisible(*raw);
    knobs.push_back(raw);
    owned.push_back(std::move(k));
    return raw;
}

CapButton *Panel::button(const juce::String &t, R2 r, juce::uint32 v)
{
    auto b = std::make_unique<CapButton>(t, v);
    b->setBounds(r.toNearestInt());
    auto *raw = b.get();
    addAndMakeVisible(*raw);
    buttons.push_back(raw);
    owned.push_back(std::move(b));
    return raw;
}

void Panel::build()
{
    using namespace gp;
    addAndMakeVisible(cloud);
    cloud.setBounds(DISPLAY.toNearestInt());
    /* the macros either side of the cloud */
    knob(K_M1, { 140.0f, 212.0f }, 96.0f, "MACRO 1");
    knob(K_M2, { 1140.0f, 212.0f }, 96.0f, "MACRO 2");

    /* under the cloud: the preset, MEMORY, the LOOP */
    const float by = DISPLAY.getBottom() + 14.0f, bh = 34.0f;
    auto *prev = button(juce::String::fromUTF8("\u25c0"), { DISPLAY.getX(), by, 44.0f, bh }, 1);
    prev->setName("PRESETS");
    prev->onPress = [this](const juce::MouseEvent &) { proc.setCurrentProgram((proc.program.load() + NPRESET - 1) % NPRESET); };
    auto *next = button(juce::String::fromUTF8("\u25b6"), { DISPLAY.getX() + 50.0f, by, 44.0f, bh }, 2);
    next->setName("PRESETS");
    next->onPress = [this](const juce::MouseEvent &) { proc.setCurrentProgram((proc.program.load() + 1) % NPRESET); };
    button("PRESETS", { DISPLAY.getX() + 100.0f, by, 96.0f, bh }, 3)->onPress = [this](const juce::MouseEvent &) { showPresetMenu(); };
    button("SAVE", { DISPLAY.getX() + 202.0f, by, 74.0f, bh }, 4)->onPress = [this](const juce::MouseEvent &) { savePreset(); };
    auto *mem = button("MEMORY", { DISPLAY.getCentreX() - 30.0f, by, 104.0f, bh }, 5);
    mem->setName("MEMORY FREEZE");
    mem->lit = [this] { return proc.value(gpx::X_MEMORY) ? 1.0f : 0.0f; };
    mem->onPress = [this](const juce::MouseEvent &) {
        auto *p = proc.param(gpx::X_MEMORY);
        swtd::gestureBegin(p);
        p->setValueNotifyingHost(proc.value(gpx::X_MEMORY) ? 0.0f : 1.0f);
        swtd::gestureEnd(p);
    };
    const float rx = DISPLAY.getRight();
    auto *clr = button("CLEAR", { rx - 80.0f, by, 80.0f, bh }, 6);
    clr->onPress = [this](const juce::MouseEvent &) { proc.loopClear(); };
    auto *rec = button("REC", { rx - 160.0f, by, 74.0f, bh }, 7);
    rec->onPress = [this](const juce::MouseEvent &) { proc.loopRec(); };
    rec->lit = [this] { GpProcessor::View v; proc.view(v); return v.loopRec == 2 ? 1.0f : v.loopRec == 1 ? ((juce::Time::getMillisecondCounter() / 250u) & 1u ? 1.0f : 0.2f) : 0.0f; };
    auto *play = button("PLAY", { rx - 240.0f, by, 74.0f, bh }, 8);
    play->onPress = [this](const juce::MouseEvent &) { proc.loopPlay(); };
    play->lit = [this] { GpProcessor::View v; proc.view(v); return v.loopPlay ? 1.0f : 0.0f; };

    /* the FM-1's pages as sections, three rows */
    struct Sec { const char *name; std::vector<std::pair<int, const char *>> k; };
    const std::vector<std::vector<Sec>> rows = {
        { { "PIANO", { { K_TONE, "TONE" }, { K_DYN, "DYNAMICS" }, { K_MIX, "MIX" } } },
          { "GRAINS", { { K_SIZE, "SIZE" }, { K_DENS, "DENSITY" }, { K_POS, "POSITION" }, { K_SPRAY, "SPRAY" } } },
          { "ENVELOPE", { { K_ATK, "ATTACK" }, { K_REL, "RELEASE" }, { K_PEDAL, "PEDAL" }, { K_FREEZE, "FREEZE" } } },
          { "MOVEMENT", { { K_LRATE, "RATE" }, { K_LDEPTH, "DEPTH" }, { K_LTARGET, "TARGET" }, { K_WOBBLE, "WOBBLE" } } } },
        { { "ROOM", { { K_RSIZE, "ROOM" }, { K_RMIX, "REVERB" }, { K_DELAY, "DELAY" }, { K_FELT, "FELT" } } },
          { "MAGIC", { { K_REV, "REVERSE" }, { K_HALO, "HALO" }, { K_HAMT, "HALO MIX" }, { K_WIDTH, "WIDTH" } } },
          { "TEXTURE", { { K_TEX, "TEXTURE" }, { K_TLEV, "LEVEL" }, { K_TCHAR, "CHAR" }, { K_TREACT, "REACT" } } },
          { "TOUCH & MEMORY", { { K_PRESS, "PRESSURE" }, { K_PAMT, "AMOUNT" }, { K_MLEV, "MEMORY" }, { K_MSCAN, "WANDER" } } } },
        { { "PULSE", { { K_PULSE, "PULSE" }, { K_SWING, "SWING" }, { K_PUMP, "PUMP" } } },
          { "LOOP", { { gpx::X_LEN, "LENGTH" }, { gpx::X_QUANT, "QUANTIZE" }, { gpx::X_CLICK, "CLICK" }, { gpx::X_TEMPO, "TEMPO" } } },
          { "SCALE", { { gpx::X_SCALE, "SCALE" }, { gpx::X_ROOT, "ROOT" }, { gpx::X_KEYS, "KEYS" } } },
          { "SPLIT", { { gpx::X_SOCT, "SPLIT" }, { gpx::X_SPOINT, "POINT" }, { gpx::X_SLSC, "LEFT SCALE" } } },
          { "OUTPUT", { { gpx::X_VOLUME, "VOLUME" } } } },
    };
    const float x0 = 30.0f, x1 = (float)W - 30.0f, gap = 22.0f, rowH = 146.0f;
    float y = 408.0f;
    for (auto &row : rows) {
        int n = 0;
        for (auto &s : row) n += (int)s.k.size();
        const float slot = (x1 - x0 - gap * (float)(row.size() - 1)) / (float)n;
        float x = x0;
        for (auto &s : row) {
            const float w = slot * (float)s.k.size();
            const R2 area(x, y, w, rowH - 8.0f);
            sections.push_back({ s.name, area });
            labels.push_back({ s.name, { area.getCentreX(), y + 12.0f }, 12.0f, true });
            for (size_t i = 0; i < s.k.size(); ++i)
                knob(s.k[i].first, { x + slot * ((float)i + 0.5f), y + 80.0f }, 44.0f, s.k[i].second);
            x += w + gap;
        }
        y += rowH;
    }
}

void Panel::timerCallback()
{
    const int prog = proc.program.load();
    for (auto *k : knobs) {
        const juce::String t = gpx::valueText(k->index(), k->value(), prog);
        const juce::String shown = (k->index() == gp::K_M1 || k->index() == gp::K_M2)
                                       ? juce::String(gp::MACRO[prog % NPRESET][k->index() - gp::K_M1].name) + "  " + juce::String(k->value())
                                       : t;
        const float n = k->norm();
        if (shown != k->shownText || std::abs(n - k->shownNorm) > 1e-4f) { k->shownText = shown; k->shownNorm = n; k->repaint(); }
    }
    for (auto *b : buttons)
        if (b->lit && std::abs(b->lit() - b->shown) > 0.01f) b->repaint();
    cloud.preset = proc.presetName();
    cloud.macro1 = gp::MACRO[prog % NPRESET][0].name;
    cloud.macro2 = gp::MACRO[prog % NPRESET][1].name;
    cloud.step();
    const int gen = knobPictureGeneration();
    if (gen != seenGeneration) { seenGeneration = gen; for (auto *k : knobs) k->repaint(); }
}

void Panel::paint(juce::Graphics &g)
{
    if (background.load() == nullptr) {
        std::vector<R2> parts;
        for (auto *c : getChildren()) parts.push_back(c->getBounds().toFloat());
        auto *img = new juce::Image(lacquer((int)(W * ART), (int)(H * ART), ART, parts));
        {   /* the print: gold leaf; the inlays; the logo; the cloud's bezel */
            juce::Graphics bg(*img);
            bg.addTransform(juce::AffineTransform::scale(ART));
            /* the bezel round the glass: a thin gold rim in black */
            const R2 bz = DISPLAY.expanded(9.0f);
            bg.setColour(Colour(0xff030304));
            bg.fillRoundedRectangle(bz, 7.0f);
            juce::ColourGradient rim(Colour(0xffe9c879), bz.getX(), bz.getY(), Colour(0xff6c5121), bz.getRight(), bz.getBottom(), false);
            bg.setGradientFill(rim);
            bg.drawRoundedRectangle(bz.reduced(0.5f), 7.0f, 1.3f);
            /* the logo: GRAIN PIANO in the handheld's pixel type, gold leaf */
            goldPrint(bg, "GRAIN PIANO", R2(36.0f, 22.0f, 420.0f, 34.0f), pixel(24.0f), 11, juce::Justification::centredLeft);
            /* the sections: their names between two gold inlay lines, a hairline between neighbours */
            for (auto &l : labels) {
                if (l.title) {
                    const float tw = juce::GlyphArrangement::getStringWidth(wide(l.h), l.text) + 18.0f;
                    goldPrint(bg, l.text, R2(l.at.x - tw * 0.5f, l.at.y - 8.0f, tw, 16.0f), wide(l.h), (juce::uint32)l.at.x);
                    for (auto &s : sections)
                        if (s.name == l.text && std::abs(s.area.getCentreX() - l.at.x) < 1.0f) {
                            juce::ColourGradient ln(GOLD.withAlpha(0.0f), s.area.getX(), 0.0f, GOLD.withAlpha(0.55f), s.area.getCentreX(), 0.0f, false);
                            ln.addColour(1.0, GOLD.withAlpha(0.0f));
                            bg.setGradientFill(ln);
                            bg.fillRect(s.area.getX(), l.at.y, l.at.x - tw * 0.5f - 6.0f - s.area.getX(), 0.8f);
                            bg.fillRect(l.at.x + tw * 0.5f + 6.0f, l.at.y, s.area.getRight() - (l.at.x + tw * 0.5f + 6.0f), 0.8f);
                        }
                } else
                    goldPrint(bg, l.text, R2(l.at.x - 40.0f, l.at.y - 8.0f, 80.0f, 16.0f), semi(l.h), (juce::uint32)(l.at.x * 3.0f + l.at.y));
            }
            for (size_t i = 0; i + 1 < sections.size(); ++i) {
                const auto &a = sections[i].area, &b = sections[i + 1].area;
                if (std::abs(a.getY() - b.getY()) > 1.0f) continue;
                const float x = (a.getRight() + b.getX()) * 0.5f;
                juce::ColourGradient ln(GOLD.withAlpha(0.0f), 0.0f, a.getY() + 20.0f, GOLD.withAlpha(0.28f), 0.0f, a.getCentreY(), false);
                ln.addColour(1.0, GOLD.withAlpha(0.0f));
                bg.setGradientFill(ln);
                bg.fillRect(x - 0.4f, a.getY() + 20.0f, 0.8f, a.getHeight() - 24.0f);
            }
            /* the maker's tag, bottom right */
            auto tag = juce::ImageCache::getFromMemory(BinaryData::swtdr34mztag_png, BinaryData::swtdr34mztag_pngSize);
            if (tag.isValid()) {
                const float th = 16.0f, tw = th * (float)tag.getWidth() / (float)tag.getHeight();
                bg.setOpacity(0.85f);
                bg.drawImage(tag, R2((float)W - 30.0f - tw, (float)H - 24.0f, tw, th), juce::RectanglePlacement::centred);
                bg.setOpacity(1.0f);
            }
        }
        juce::Image *none = nullptr;
        if (!background.compare_exchange_strong(none, img)) delete img;
    }
    g.drawImage(*background.load(), getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
}

std::vector<szoom::Section> Panel::zoomSections() const
{
    std::vector<szoom::Section> v;
    for (auto &s : sections)
        v.push_back({ s.area, R2(s.area.getCentreX() - 70.0f, s.area.getY() + 2.0f, 140.0f, 20.0f) });
    return v;
}

/* the presets: the eight sounds, the player's own (in folders), save, the folder, import */
void Panel::showPresetMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader("GRAIN PIANO");
    for (int i = 0; i < NPRESET; ++i)
        m.addItem(1 + i, gp::PRESET_NAME[i], true, proc.presetName() == gp::PRESET_NAME[i]);
    const auto folder = GpProcessor::presetFolder();
    auto entries = swtd::presets::scan(folder, "*.grainpiano");
    juce::String cat = "-";
    std::vector<juce::File> files;
    for (auto &e : entries) {
        if (e.category != cat) { m.addSectionHeader(e.category.isEmpty() ? "MY PRESETS" : e.category.toUpperCase()); cat = e.category; }
        files.push_back(e.file);
        m.addItem(100 + (int)files.size() - 1, e.file.getFileNameWithoutExtension(), true,
                  proc.presetName() == e.file.getFileNameWithoutExtension().toUpperCase());
    }
    m.addSeparator();
    m.addItem(10, "Save preset...");
    m.addItem(11, "Open preset folder");
    m.addItem(12, "Import presets...");
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(buttons.size() > 2 ? (juce::Component *)buttons[2] : this),
                    [this, files](int r) {
                        if (r >= 1 && r <= NPRESET) proc.setCurrentProgram(r - 1);
                        else if (r >= 100 && r - 100 < (int)files.size()) proc.loadPresetFile(files[(size_t)(r - 100)]);
                        else if (r == 10) savePreset();
                        else if (r == 11) GpProcessor::presetFolder().startAsProcess();
                        else if (r == 12) importPresets();
                    });
}

void Panel::savePreset()
{
    chooser = std::make_unique<juce::FileChooser>("Save preset", GpProcessor::presetFolder().getChildFile(proc.presetName() + ".grainpiano"), "*.grainpiano");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                         juce::FileBrowserComponent::warnAboutOverwriting,
                         [this](const juce::FileChooser &c) {
                             auto f = c.getResult();
                             if (f == juce::File()) return;
                             proc.savePresetFile(f.withFileExtension("grainpiano"));
                         });
}

void Panel::importPresets()
{
    chooser = std::make_unique<juce::FileChooser>("Import presets", juce::File::getSpecialLocation(juce::File::userHomeDirectory), "*.grainpiano");
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles |
                         juce::FileBrowserComponent::canSelectMultipleItems,
                         [](const juce::FileChooser &c) {
                             const auto dest = GpProcessor::presetFolder();
                             for (auto &f : c.getResults()) {
                                 auto t = dest.getChildFile(f.getFileName());
                                 if (!t.exists()) f.copyFileTo(t);   /* (never overwrites) */
                             }
                         });
}

/* --------------------------------------------------------------------------------------- editor --- */
GpEditor::GpEditor(GpProcessor &p) : AudioProcessorEditor(&p), proc(p), panel(p)
{
    const double W = gp_ui::Panel::W, H = gp_ui::Panel::H;
    auto area = juce::Rectangle<int>(0, 0, 1920, 1080);
    if (auto *d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        area = d->userArea;
    const double fit = juce::jlimit(0.3, 1.6, juce::jmin((area.getWidth() - 40) / W, (area.getHeight() - 90) / H));
    /* the first time: at most 100 % and 70 % of the screen (a host's own frame goes round it: FL Studio) */
    const double first = juce::jmin(1.0, 0.7 * area.getWidth() / W, 0.7 * area.getHeight() / H);
    const double kept = (double)proc.uiScale.load();
    double s = kept > 0.1 ? kept : winsize::last(first);
    s = juce::jlimit(0.3, fit, s);
    addAndMakeVisible(panel);
    zoom.setSections(panel.zoomSections());
    setResizable(true, true);
    getConstrainer()->setFixedAspectRatio(W / H);
    setResizeLimits((int)(W * 0.3), (int)(H * 0.3), (int)(W * fit), (int)(H * fit));
    ready = true;
    setSize((int)std::lround(W * s), (int)std::lround(H * s));
    addAndMakeVisible(help);
    help.withZoom(true);
    help.place(0.972f, 0.042f, 0.022f);
    swtd::fitToScreen(*this);
    tips.setFinder([this](juce::Component &c, juce::Point<int>) -> swtd::Found {
        swtd::Found f;
        if (auto *k = dynamic_cast<gp_ui::Control *>(&c)) f.param = proc.param(k->index());
        else if (c.getName().isNotEmpty()) f.label = c.getName();
        return f;
    });
}

GpEditor::~GpEditor() { winsize::remember((double)proc.uiScale.load()); }

void GpEditor::resized()
{
    help.place(0.972f, 0.042f, 0.022f);
    zoom.resized();
    if (ready) proc.uiScale.store((float)getWidth() / (float)gp_ui::Panel::W);
}

namespace { struct UiKeep { juce::SharedResourcePointer<gp_ui::UiResources> r0; }; }

juce::AudioProcessorEditor *GpProcessor::createEditor()
{
    /* the drawn panel kept while the plugin is loaded (closing and opening the editor draws nothing again) */
    if (!uiKeep) uiKeep = std::make_shared<UiKeep>();
    return new GpEditor(*this);
}
