/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
#include "PluginEditor.h"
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
constexpr float SWEEP = 0.75f * PI;              /* a knob's ring: -135 .. +135 degrees */
/* the SWTD look (as in D4WN): night, plain dark panels, recessed wells, hairlines; one light colour, cyan */
const Colour BG(0xff05080c), COAT(0xff0b1015), COAT_HI(0xff111820), WELL(0xff070a0e), LINE(0xff18222b), LINE_HI(0xff243039);
const Colour TEXT(0xffe9eef0), DIM(0xff6f7882), GLOW(0xff00d4ff);
const R2 DISPLAY(30.0f, 76.0f, 1220.0f, 296.0f);

inline juce::uint32 hashU(juce::uint32 x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
inline float hashF(juce::uint32 x) { return (float)(hashU(x) & 0xffffff) / 16777216.0f; }

/* ---- the fonts (made with the first window, freed with the last): Chakra Petch, as D4WN ---- */
struct Fonts { juce::Typeface::Ptr bold, semi, heavy; };
Fonts *fonts = nullptr;
Fonts &F()
{
    if (fonts == nullptr) {
        fonts = new Fonts();
        fonts->bold = juce::Typeface::createSystemTypefaceFor(BinaryData::ChakraPetchSemiBold_ttf, BinaryData::ChakraPetchSemiBold_ttfSize);
        fonts->semi = juce::Typeface::createSystemTypefaceFor(BinaryData::ChakraPetchMedium_ttf, BinaryData::ChakraPetchMedium_ttfSize);
        fonts->heavy = juce::Typeface::createSystemTypefaceFor(BinaryData::ChakraPetchBold_ttf, BinaryData::ChakraPetchBold_ttfSize);
    }
    return *fonts;
}
juce::Font font(float h, bool bold = true) { return juce::Font(juce::FontOptions(bold ? F().bold : F().semi).withHeight(h)); }
juce::Font mono(float h) { return juce::Font(juce::FontOptions(F().heavy).withHeight(h)); }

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

/* worn, lived-in light: no two lamps alike - a little brightness and tint per lamp, now and then a tired one */
float lampLevel(juce::uint32 seed, int i)
{
    juce::Random rnd((juce::int64)seed * 7919 + i * 104729 + 17);
    const float x = rnd.nextFloat();
    return x < 0.08f ? 0.6f + 0.1f * rnd.nextFloat() : 0.84f + 0.2f * rnd.nextFloat();
}
Colour lampTint(Colour c, juce::uint32 seed, int i)
{
    juce::Random rnd((juce::int64)seed * 6151 + i * 3571 + 5);
    const float h = c.getHue() + (rnd.nextFloat() - 0.5f) * 0.022f;
    return Colour::fromHSV(h - std::floor(h), juce::jlimit(0.0f, 1.0f, c.getSaturation() * (0.9f + 0.18f * rnd.nextFloat())),
                           c.getBrightness() * lampLevel(seed, i), c.getFloatAlpha());
}
float breath = 0.5f;                             /* the light breathes, slowly */

/* a few specks of dust and, now and then, a hair - few, faint, never the same twice */
void dust(juce::Graphics &g, R2 r, juce::uint32 seed, float amount = 1.0f)
{
    if (r.isEmpty()) return;
    juce::Random rnd((juce::int64)seed * 2654435761u + (juce::int64)r.getWidth() * 31 + (juce::int64)r.getHeight());
    const int n = juce::jlimit(0, 9, juce::roundToInt(r.getWidth() * r.getHeight() / 5200.0f * amount * (0.5f + rnd.nextFloat())));
    for (int i = 0; i < n; ++i) {
        const float x = r.getX() + rnd.nextFloat() * r.getWidth(), y = r.getY() + rnd.nextFloat() * r.getHeight();
        const float sz = 0.7f + rnd.nextFloat() * rnd.nextFloat() * 1.4f;
        g.setColour(Colour(0xffd8dde0).withAlpha(0.07f + 0.15f * rnd.nextFloat()));
        g.fillEllipse(x, y, sz, sz * (0.7f + 0.5f * rnd.nextFloat()));
    }
    if (rnd.nextFloat() < 0.22f * amount && r.getWidth() > 30 && r.getHeight() > 12) {
        const float x = r.getX() + rnd.nextFloat() * r.getWidth(), y = r.getY() + rnd.nextFloat() * r.getHeight();
        const float len = 6.0f + rnd.nextFloat() * juce::jmin(18.0f, r.getWidth() * 0.3f), a = rnd.nextFloat() * 2.0f * PI;
        const float bend = (rnd.nextFloat() - 0.5f) * len * 0.6f;
        juce::Path p;
        p.startNewSubPath(x, y);
        p.quadraticTo(x + std::cos(a) * len * 0.5f - std::sin(a) * bend, y + std::sin(a) * len * 0.5f + std::cos(a) * bend,
                      x + std::cos(a) * len, y + std::sin(a) * len);
        g.saveState();
        g.reduceClipRegion(r.toNearestInt());
        g.setColour(Colour(0xffcfd4d6).withAlpha(0.13f));
        g.strokePath(p, juce::PathStrokeType(0.6f));
        g.restoreState();
    }
}

void glowText(juce::Graphics &g, const juce::String &t, R2 r, juce::Justification j, float h, Colour c = GLOW)
{
    g.setFont(mono(h));
    const float rad[] = { 3.0f, 1.5f }, al[] = { 0.05f, 0.12f };
    for (int k = 0; k < 2; ++k) {
        g.setColour(c.withAlpha(al[k]));
        for (int i = 0; i < 8; ++i) {
            const float a = (float)i * 2.0f * PI / 8.0f;
            g.drawText(t, r.translated(std::cos(a) * rad[k], std::sin(a) * rad[k]), j, false);
        }
    }
    g.setColour(c.interpolatedWith(juce::Colours::white, 0.4f));
    g.drawText(t, r, j, false);
}

/* the SWTD button: a dark field with a hairline in the light; on, it fills with light from inside */
void cap(juce::Graphics &g, R2 r, float on, juce::uint32 seed)
{
    r = r.reduced(0.5f);
    if (on <= 0.0f) {
        g.setColour(Colour(0xff0c0d10));
        g.fillRect(r);
        g.setColour(GLOW.withAlpha(0.28f));
        g.drawRect(r, 1.0f);
        dust(g, r.reduced(2.0f), seed, 0.6f);
        return;
    }
    const Colour l = lampTint(GLOW, seed, 0).withMultipliedBrightness(0.9f + 0.12f * breath);
    g.setColour(l.withMultipliedBrightness(0.78f).withAlpha(on));
    g.fillRect(r);
    g.setGradientFill(juce::ColourGradient(l.interpolatedWith(juce::Colours::white, 0.18f).withAlpha(on * 0.55f), r.getCentreX(), r.getCentreY(),
                                           l.withAlpha(0.0f), r.getX(), r.getY(), true));
    g.fillRect(r);
    for (auto [e, a] : { std::pair<float, float>{ 1.0f, 0.32f }, { 2.5f, 0.16f }, { 4.5f, 0.08f } }) {
        g.setColour(l.withAlpha(a * on));
        g.drawRoundedRectangle(r.expanded(e), 1.5f + e, e > 1.0f ? 2.2f : 1.0f);
    }
    g.setColour(juce::Colours::black.withAlpha(0.12f));
    g.drawRect(r, 1.0f);
    dust(g, r.reduced(2.0f), seed, 0.5f);
}

/* the SWTD knob: a ring of segments that light up to the value (one soft glow behind them), a dot and a pointer */
void ringKnob(juce::Graphics &g, juce::Point<float> c, float size, float v, juce::uint32 var)
{
    const float a0 = -SWEEP, a1 = SWEEP, av = a0 + (a1 - a0) * v;
    const float cx = c.x, cy = c.y, R = size * 0.5f;
    const int n = juce::jlimit(11, 25, juce::roundToInt(size / 2.6f));
    const float len = juce::jmax(3.0f, R * 0.26f), w = juce::jmax(1.6f, R * 1.5f * PI / (float)n * 0.55f);
    if (av - a0 > 0.01f) {
        const Colour l = GLOW.withMultipliedBrightness(0.92f + 0.1f * breath);
        const float rm = R - len * 0.5f;
        for (auto [extra, a] : { std::pair<float, float>{ 0.55f, 0.05f }, { 0.35f, 0.07f }, { 0.18f, 0.09f } }) {
            juce::Path arc;
            arc.addCentredArc(cx, cy, rm + len * extra * 0.5f, rm + len * extra * 0.5f, 0.0f, a0, av, true);
            g.setColour(l.withAlpha(a));
            g.strokePath(arc, juce::PathStrokeType(len * (1.0f + extra * 2.0f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }
    for (int i = 0; i < n; ++i) {
        const float t = (float)i / (float)(n - 1), a = a0 + (a1 - a0) * t;
        const bool lit = t <= v + 0.5f / (float)n && v > 0.0f;
        const float r0 = R - len, r1 = R;
        juce::Line<float> seg(cx + std::sin(a) * r0, cy - std::cos(a) * r0, cx + std::sin(a) * r1, cy - std::cos(a) * r1);
        if (lit) {
            const Colour l = lampTint(GLOW, var, i);
            g.setColour(l);
            g.drawLine(seg, w);
            g.setColour(l.interpolatedWith(juce::Colours::white, 0.45f).withAlpha(0.6f));
            g.drawLine(seg, juce::jmax(0.7f, w * 0.3f));
        } else {
            g.setColour(LINE_HI.withAlpha(0.85f));
            g.drawLine(seg, w);
        }
    }
    const float dot = juce::jmax(3.0f, R * 0.22f);
    g.setColour(Colour(0xff0b0c0f));
    g.fillEllipse(cx - dot - 1.0f, cy - dot - 1.0f, (dot + 1.0f) * 2.0f, (dot + 1.0f) * 2.0f);
    g.setColour(TEXT);
    g.drawLine(cx, cy, cx + std::sin(av) * (R - len - 2.5f), cy - std::cos(av) * (R - len - 2.5f), juce::jmax(2.0f, R * 0.12f));
    g.fillEllipse(cx - dot, cy - dot, dot * 2.0f, dot * 2.0f);
}

std::atomic<juce::Image *> background{ nullptr };
void releaseBackground() { delete background.exchange(nullptr); }
} // namespace

UiResources::~UiResources()
{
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

/* ------------------------------------------------------------------------------------ light column --- */
R2 Light::tube() const
{
    const float top = big ? 40.0f : 36.0f;
    return { (float)getWidth() * 0.5f - tubeW * 0.5f, top, tubeW, (float)getHeight() - top - 30.0f };
}
int Light::cellAt(float y) const
{
    const auto t = tube();
    const int n = gpx::listCount(param);
    return juce::jlimit(0, n - 1, (int)((t.getBottom() - y) / t.getHeight() * (float)n));
}
void Light::step()
{
    const float v = norm();
    const auto t = tube();
    for (auto &m : motes) { m.y -= m.v; m.life -= 0.006f; }
    motes.erase(std::remove_if(motes.begin(), motes.end(), [&](const Mote &m) { return m.life <= 0.0f || m.y < t.getBottom() - v * t.getHeight(); }), motes.end());
    auto rnd = [this] { rng = rng * 1664525u + 1013904223u; return (float)(rng >> 8) / 16777216.0f; };
    if (v > 0.0f && rnd() < 0.2f + 1.2f * v && motes.size() < 60)
        motes.push_back({ t.getX() + 4.0f + rnd() * (t.getWidth() - 8.0f), t.getBottom() - 2.0f, 0.4f + 1.2f * rnd(), 1.0f });
    if (!motes.empty() || v > 0.0f) repaint(t.expanded(12.0f).toNearestInt());
}
void Light::paint(juce::Graphics &g)
{
    const float v = norm();
    const auto t = tube();
    const float rad = juce::jmin(10.0f, tubeW * 0.22f);
    const bool list = gpx::isList(param);
    const int n = list ? gpx::listCount(param) : 0;
    /* the value above it, its name below */
    float vh = big ? 22.0f : 18.0f;          /* (a long name and value: smaller, never cut) */
    const float tw = juce::GlyphArrangement::getStringWidth(font(vh), shownText);
    if (tw > (float)getWidth() - 4.0f) vh = juce::jmax(12.0f, vh * ((float)getWidth() - 4.0f) / tw);
    glowText(g, shownText, R2(0.0f, 2.0f, (float)getWidth(), big ? 30.0f : 26.0f), juce::Justification::centred, vh,
             hover || dragging ? Colour(0xff7ff0ff) : GLOW);
    g.setColour(hover || dragging ? TEXT : TEXT.withAlpha(0.78f));
    fitText(g, label, R2(0.0f, t.getBottom() + 8.0f, (float)getWidth(), 18.0f), font(big ? 15.0f : 14.0f));
    /* the glass tube */
    g.setColour(WELL);
    g.fillRoundedRectangle(t, rad);
    g.setGradientFill(juce::ColourGradient(Colour(0x70000000), t.getX(), t.getY(), juce::Colours::transparentBlack, t.getX(), t.getY() + 10.0f, false));
    g.fillRoundedRectangle(t, rad);
    const Colour l = lampTint(GLOW, variant, 0).withMultipliedBrightness(0.92f + 0.1f * breath);
    if (list) {
        /* cells: the chosen one full of light, the others a faint line */
        const int sel = juce::roundToInt(v * (float)(n - 1));
        const float ch = t.getHeight() / (float)n;
        for (int i = 0; i < n; ++i) {
            const R2 c(t.getX() + 3.0f, t.getBottom() - ch * (float)(i + 1) + 1.5f, t.getWidth() - 6.0f, ch - 3.0f);
            if (i == sel) {
                for (auto [e, a] : { std::pair<float, float>{ 6.0f, 0.06f }, { 3.0f, 0.12f } }) { g.setColour(l.withAlpha(a)); g.fillRoundedRectangle(c.expanded(e), 3.0f + e); }
                g.setGradientFill(juce::ColourGradient(l.interpolatedWith(juce::Colours::white, 0.35f), c.getCentreX(), c.getCentreY(), l.withAlpha(0.55f), c.getX(), c.getY(), true));
                g.fillRoundedRectangle(c, 3.0f);
            } else {
                g.setColour(LINE_HI.withAlpha(0.7f));
                g.fillRoundedRectangle(c.withSizeKeepingCentre(c.getWidth() * 0.5f, juce::jmin(3.0f, c.getHeight())), 1.5f);
            }
        }
    } else if (v > 0.0f) {
        /* the light: a beam from the floor to the value, its halo, a hot edge on top, motes rising in it */
        const float y = t.getBottom() - v * t.getHeight();
        const R2 beam(t.getX(), y, t.getWidth(), t.getBottom() - y);
        for (auto [e, a] : { std::pair<float, float>{ 9.0f, 0.04f }, { 5.0f, 0.07f }, { 2.0f, 0.1f } }) {
            g.setColour(l.withAlpha(a));
            g.fillRoundedRectangle(beam.expanded(e, 0.0f).withTrimmedTop(-e * 0.5f), rad + e);
        }
        juce::ColourGradient gr(l.interpolatedWith(juce::Colours::white, 0.25f).withAlpha(0.85f), t.getCentreX(), y, l.withAlpha(0.18f), t.getCentreX(), t.getBottom(), false);
        g.setGradientFill(gr);
        g.fillRoundedRectangle(beam.reduced(2.0f, 0.0f), rad * 0.8f);
        g.setColour(l.interpolatedWith(juce::Colours::white, 0.5f).withAlpha(0.35f));   /* the core */
        g.fillRect(t.getCentreX() - 1.0f, y + 3.0f, 2.0f, t.getBottom() - y - 6.0f);
        g.setColour(Colour(0x22000000));                                                    /* the LEDs behind, as fine lines */
        for (float yy = t.getBottom() - 3.0f; yy > y + 4.0f; yy -= 3.0f) g.fillRect(t.getX() + 2.0f, yy, t.getWidth() - 4.0f, 0.7f);
        for (auto &m : motes) {
            g.setColour(Colour(0xffeafcff).withAlpha(juce::jlimit(0.0f, 1.0f, m.life) * 0.8f));
            g.fillEllipse(m.x - 1.0f, m.y - 1.0f, 2.0f, 2.0f);
        }
        g.setColour(Colour(0xffeafcff));
        g.fillRoundedRectangle(t.getX() + 2.0f, y - 1.0f, t.getWidth() - 4.0f, 2.5f, 1.2f);
        g.setColour(l.withAlpha(0.35f));
        g.fillRoundedRectangle(t.getX() - 2.0f, y - 3.0f, t.getWidth() + 4.0f, 6.5f, 3.0f);
    }
    /* the scale: fine marks beside the tube */
    if (!list)
        for (int i = 0; i <= 10; ++i) {
            const float yy = t.getBottom() - t.getHeight() * (float)i / 10.0f;
            g.setColour(LINE_HI.withAlpha(i % 5 == 0 ? 1.0f : 0.6f));
            g.fillRect(t.getRight() + 5.0f, yy - 0.5f, i % 5 == 0 ? 7.0f : 4.0f, 1.0f);
        }
    g.setColour(Colour(0x0dffffff));
    g.drawRoundedRectangle(t.reduced(0.5f), rad, 1.0f);
    g.setGradientFill(juce::ColourGradient(Colour(0x12ffffff), t.getX(), t.getY(), juce::Colours::transparentWhite, t.getX() + t.getWidth() * 0.6f, t.getY(), false));
    g.fillRoundedRectangle(t.withWidth(t.getWidth() * 0.35f).reduced(2.0f), rad * 0.6f);   /* the glass's sheen down one side */
    dust(g, t, variant, 0.7f);
}
void Light::mouseDown(const juce::MouseEvent &e)
{
    if (hostMenu(e)) return;
    dragging = true;
    startV = (float)value();
    swtd::gestureBegin(panel.proc.param(param));
    if (gpx::isList(param) && tube().expanded(8.0f).contains(e.position)) setValue(cellAt(e.position.y));
}
void Light::mouseDrag(const juce::MouseEvent &e)
{
    if (menuClick || e.mods.isPopupMenu()) return;
    if (gpx::isList(param)) { setValue(cellAt(e.position.y)); return; }
    const float range = (float)(gpx::maxOf(param) - gpx::minOf(param));
    const float travel = tube().getHeight() * (e.mods.isShiftDown() ? 4.0f : 1.0f);
    setValue(juce::roundToInt(startV - (float)e.getDistanceFromDragStartY() / travel * range));
}
void Light::mouseUp(const juce::MouseEvent &)
{
    dragging = false;
    if (!menuClick) swtd::gestureEnd(panel.proc.param(param));
    menuClick = false;
    repaint();
}
void Light::mouseDoubleClick(const juce::MouseEvent &e)
{
    if (e.mods.isPopupMenu()) return;
    auto *p = panel.proc.param(param);
    swtd::gestureBegin(p);
    setValue(param < gp::NK ? gp::PRESET_K[panel.proc.program.load() % NPRESET][param] : gpx::defaultOf(param));
    swtd::gestureEnd(p);
}
void Light::mouseWheelMove(const juce::MouseEvent &, const juce::MouseWheelDetails &w)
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
    auto r = getLocalBounds().toFloat().reduced(4.0f);
    cap(g, r, l > 0.01f ? 0.85f * l : 0.0f, variant * 977u + 13u);
    if (down) { g.setColour(juce::Colours::white.withAlpha(0.08f)); g.fillRect(r); }
    g.setColour(l > 0.5f ? Colour(0xff050607) : GLOW.interpolatedWith(TEXT, 0.35f));
    if (text == "<" || text == ">") {   /* the arrows drawn, not as text: the font has no such glyph on every system */
        const float cx = r.getCentreX(), cy = r.getCentreY(), w = 5.0f, h = 6.0f, d = text == "<" ? -1.0f : 1.0f;
        juce::Path tri;
        tri.addTriangle(cx + d * w, cy, cx - d * w, cy - h, cx - d * w, cy + h);
        g.fillPath(tri);
        return;
    }
    fitText(g, text, r.reduced(4.0f, 0.0f), font(13.5f));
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
        const float lane = ((float)(v.gvoice[i] & 7) - 3.5f) / 4.0f;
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
            bd.setPixelColour(x, y, Colour::fromFloatRGBA(0.1f + 0.8f * t * t, 0.75f + 0.25f * t, 1.0f, a * 0.85f));
        }
    repaint();
}

void Cloud::paint(juce::Graphics &g)
{
    const R2 r = getLocalBounds().toFloat();
    const float W = r.getWidth(), H = r.getHeight();
    g.setColour(WELL);
    g.fillRect(r);
    const float top = 34.0f, bot = H - 40.0f, mid = (top + bot) * 0.5f, band = (bot - top) * 0.5f;
    /* the sample's outline: the note's loudness along it, mirrored, a faint line */
    {
        juce::Path p, q;
        for (int i = 0; i < 96; ++i) {
            const float x = 16.0f + (W - 32.0f) * (float)i / 95.0f, a = band * 0.92f * (float)v.env[i] / 255.0f;
            if (i == 0) { p.startNewSubPath(x, mid - a); q.startNewSubPath(x, mid + a); }
            else { p.lineTo(x, mid - a); q.lineTo(x, mid + a); }
        }
        g.setColour(GLOW.withAlpha(0.2f));
        g.strokePath(p, juce::PathStrokeType(1.0f));
        g.strokePath(q, juce::PathStrokeType(1.0f));
        g.setColour(LINE_HI);
        g.drawHorizontalLine((int)mid, 16.0f, W - 16.0f);
    }
    /* the voices' places as they scan through their notes */
    for (int i = 0; i < G_NV; ++i) {
        if (!v.von[i]) continue;
        const float x = 16.0f + (W - 32.0f) * (float)v.vpos[i] / 255.0f;
        juce::ColourGradient cg(GLOW.withAlpha(0.0f), x, top, GLOW.withAlpha(0.0f), x, bot, false);
        cg.addColour(0.5, GLOW.withAlpha(0.35f));
        g.setGradientFill(cg);
        g.fillRect(x - 0.6f, top, 1.2f, bot - top);
    }
    /* the grains' light, and the motes */
    if (glow.isValid()) {
        g.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        g.drawImage(glow, r, juce::RectanglePlacement::stretchToFit);
    }
    for (auto &m : motes) {
        const float a = juce::jlimit(0.0f, 1.0f, m.life) * 0.9f, sz = m.size;
        g.setColour(GLOW.interpolatedWith(Colour(0xffe8fbff), m.heat).withAlpha(a * 0.3f));
        g.fillEllipse(m.x - sz * 1.8f, m.y - sz * 1.8f, sz * 3.6f, sz * 3.6f);
        g.setColour(Colour(0xffeafcff).withAlpha(a));
        g.fillEllipse(m.x - sz * 0.5f, m.y - sz * 0.5f, sz, sz);
    }
    /* the words */
    glowText(g, preset, R2(16.0f, 9.0f, W * 0.6f, 18.0f), juce::Justification::centredLeft, 16.0f);
    g.setColour(DIM);
    fitText(g, (v.hostTempo ? "DAW " : "") + juce::String(juce::roundToInt(v.bpm)) + " BPM", R2(W - 176.0f, 10.0f, 160.0f, 16.0f),
            mono(13.0f), juce::Justification::centredRight);
    if (v.memory) {
        g.setColour(GLOW.withAlpha(0.6f + 0.4f * std::sin((float)frame * 0.12f)));
        fitText(g, "MEMORY", R2(W * 0.5f - 60.0f, 10.0f, 120.0f, 16.0f), mono(13.0f));
    }
    /* the LOOP: its bars, the notes in it, where it is */
    {
        const R2 lr(16.0f, H - 26.0f, W - 32.0f, 12.0f);
        const int bars = juce::jmax(1, v.loopBars);
        g.setColour(LINE_HI);
        g.drawRect(lr, 1.0f);
        for (int b = 1; b < bars; ++b)
            g.fillRect(lr.getX() + lr.getWidth() * (float)b / (float)bars, lr.getY(), 1.0f, lr.getHeight());
        for (int i = 0; i < v.nev; ++i) {
            if (v.evKind[i] != 0) continue;
            const float x = lr.getX() + lr.getWidth() * v.evWhere[i];
            const float y = lr.getBottom() - 2.0f - (lr.getHeight() - 4.0f) * juce::jlimit(0.0f, 1.0f, (v.evPitch[i] - 36.0f) / 60.0f);
            g.setColour(GLOW.withAlpha(0.85f));
            g.fillRect(x - 1.0f, y - 1.0f, 2.0f, 2.0f);
        }
        if (v.loopPlay || v.loopRec) {
            const float x = lr.getX() + lr.getWidth() * v.loopWhere;
            g.setColour(v.loopRec == 2 ? Colour(0xffff3b4e) : GLOW);
            g.fillRect(x - 1.0f, lr.getY() - 2.0f, 2.0f, lr.getHeight() + 4.0f);
        }
        g.setColour(DIM);
        juce::String st = v.loopRec == 1 ? "COUNT-IN" : v.loopRec == 2 ? "REC" : v.loopPlay ? "PLAY" : "LOOP";
        fitText(g, st + "  " + juce::String(bars) + (bars == 1 ? " BAR" : " BARS"), R2(W - 176.0f, H - 44.0f, 160.0f, 14.0f),
                mono(11.5f), juce::Justification::centredRight);
        fitText(g, macro1 + "   " + macro2, R2(16.0f, H - 44.0f, W * 0.6f, 14.0f), mono(11.5f), juce::Justification::centredLeft);
    }
    /* the glass: a soft sheen, faint scanlines, dust */
    g.setGradientFill(juce::ColourGradient(Colour(0x10ffffff), 0.0f, 0.0f, juce::Colours::transparentWhite, W * 0.4f, H, false));
    g.fillRect(r);
    g.setColour(Colour(0x09000000));
    for (float y = 1.0f; y < H; y += 3.0f) g.drawHorizontalLine((int)y, 0.0f, W);
    dust(g, r, 77u, 1.2f);
    g.setColour(LINE);
    g.drawRect(r, 1.0f);
}

/* ------------------------------------------------------------------------------------------ panel --- */
Panel::Panel(GpProcessor &p) : proc(p), cloud(p)
{
    setSize(W, H);
    build();
    startTimerHz(30);
}
Panel::~Panel() { stopTimer(); }

Light *Panel::light(int param, R2 r, float tubeW, const juce::String &label)
{
    auto k = std::make_unique<Light>(*this, param, tubeW, (juce::uint32)(param * 7 + 3));
    k->setBounds(r.toNearestInt());
    k->setName(label);
    k->label = label;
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

namespace {
/* the FM-1's pages, as tabs; each a few light columns */
struct PageDef { const char *name; std::vector<std::pair<int, const char *>> k; };
const std::vector<PageDef> &pages()
{
    using namespace gp;
    static const std::vector<PageDef> P = {   /* (the FM-1's thirteen pages, folded, and the plugin's own) */
        { "PERFORM", { { gpx::X_W1, "MELT" }, { gpx::X_W2, "FLOW" }, { gpx::X_W3, "INFINITE" }, { gpx::X_W4, "GLOW" } } },
        { "PIANO", { { K_TONE, "TONE" }, { K_DYN, "DYNAMICS" }, { K_MIX, "MIX" }, { K_PEDAL, "PEDAL" }, { K_FELT, "FELT" }, { gpx::X_VOLUME, "VOLUME" } } },
        { "INSTRUMENT", { { gpx::X_GRAND, "GRAND" }, { gpx::X_TUNE, "TUNING" }, { gpx::X_BODY, "BODY" }, { gpx::X_STRINGS, "STRINGS" }, { gpx::X_HAMMER, "HAMMER" }, { gpx::X_RESON, "RESONANCE" }, { gpx::X_CHAR, "CHARACTER" } } },
        { "GRAINS", { { K_SIZE, "SIZE" }, { K_DENS, "DENSITY" }, { K_POS, "POSITION" }, { K_SPRAY, "SPRAY" }, { K_FREEZE, "FREEZE" }, { K_WIDTH, "WIDTH" } } },
        { "MOTION", { { K_ATK, "ATTACK" }, { K_REL, "RELEASE" }, { K_LRATE, "RATE" }, { K_LDEPTH, "DEPTH" }, { K_LTARGET, "TARGET" }, { K_WOBBLE, "WOBBLE" } } },
        { "SPACE", { { K_RSIZE, "ROOM" }, { K_RMIX, "REVERB" }, { K_DELAY, "DELAY" }, { K_REV, "REVERSE" }, { K_HALO, "HALO" }, { K_HAMT, "HALO MIX" } } },
        { "TEXTURE", { { K_TEX, "TEXTURE" }, { K_TLEV, "LEVEL" }, { K_TCHAR, "CHAR" }, { K_TREACT, "REACT" }, { K_PRESS, "PRESSURE" }, { K_PAMT, "AMOUNT" } } },
        { "PULSE", { { K_PULSE, "PULSE" }, { K_SWING, "SWING" }, { K_PUMP, "PUMP" }, { K_MLEV, "MEMORY" }, { K_MSCAN, "WANDER" } } },
        { "LOOP", { { gpx::X_LEN, "LENGTH" }, { gpx::X_QUANT, "QUANTIZE" }, { gpx::X_CLICK, "CLICK" }, { gpx::X_TEMPO, "TEMPO" } } },
        { "KEYS", { { gpx::X_SCALE, "SCALE" }, { gpx::X_ROOT, "ROOT" }, { gpx::X_KEYS, "KEYS" } } },
        { "SPLIT", { { gpx::X_LOW, "LOW SPLIT" }, { gpx::X_LPOINT, "LOW POINT" }, { gpx::X_LLEV, "LOW LEVEL" }, { gpx::X_SOCT, "OCTAVE" }, { gpx::X_SPOINT, "POINT" }, { gpx::X_SLSC, "LEFT SCALE" } } },
    };
    return P;
}
const R2 PAGE(30.0f, 438.0f, 976.0f, 334.0f), MACROS(1022.0f, 392.0f, 228.0f, 380.0f), TABS(30.0f, 392.0f, 976.0f, 36.0f);
}

void Panel::build()
{
    using namespace gp;
    addAndMakeVisible(cloud);
    cloud.setBounds(DISPLAY.toNearestInt());
    /* the head: the preset, MEMORY, the LOOP */
    const float by = 18.0f, bh = 36.0f;
    float x = 380.0f;
    auto *prev = button("<", { x, by, 44.0f, bh }, 1);
    prev->setName("PRESETS");
    prev->onPress = [this](const juce::MouseEvent &) { proc.setCurrentProgram((proc.program.load() + NPRESET - 1) % NPRESET); };
    auto *next = button(">", { x + 48.0f, by, 44.0f, bh }, 2);
    next->setName("PRESETS");
    next->onPress = [this](const juce::MouseEvent &) { proc.setCurrentProgram((proc.program.load() + 1) % NPRESET); };
    button("PRESETS", { x + 98.0f, by, 100.0f, bh }, 3)->onPress = [this](const juce::MouseEvent &) { showPresetMenu(); };
    button("SAVE", { x + 202.0f, by, 70.0f, bh }, 4)->onPress = [this](const juce::MouseEvent &) { savePreset(); };
    auto *mem = button("MEMORY", { x + 300.0f, by, 100.0f, bh }, 5);
    mem->setName("MEMORY FREEZE");
    mem->lit = [this] { return proc.value(gpx::X_MEMORY) ? 1.0f : 0.0f; };
    mem->onPress = [this](const juce::MouseEvent &) {
        auto *p = proc.param(gpx::X_MEMORY);
        swtd::gestureBegin(p);
        p->setValueNotifyingHost(proc.value(gpx::X_MEMORY) ? 0.0f : 1.0f);
        swtd::gestureEnd(p);
    };
    x = 830.0f;
    auto *play = button("PLAY", { x, by, 74.0f, bh }, 8);
    play->onPress = [this](const juce::MouseEvent &) { proc.loopPlay(); };
    play->lit = [this] { GpProcessor::View v; proc.view(v); return v.loopPlay ? 1.0f : 0.0f; };
    auto *rec = button("REC", { x + 78.0f, by, 66.0f, bh }, 7);
    rec->onPress = [this](const juce::MouseEvent &) { proc.loopRec(); };
    rec->lit = [this] { GpProcessor::View v; proc.view(v); return v.loopRec == 2 ? 1.0f : v.loopRec == 1 ? ((juce::Time::getMillisecondCounter() / 250u) & 1u ? 1.0f : 0.2f) : 0.0f; };
    button("CLEAR", { x + 148.0f, by, 76.0f, bh }, 6)->onPress = [this](const juce::MouseEvent &) { proc.loopClear(); };

    auto *pan = button("PANIC", { 1090.0f, by, 84.0f, bh }, 9);
    pan->onPress = [this](const juce::MouseEvent &) {
        if (auto *p = proc.param(gpx::X_MEMORY); p->getValue() > 0.5f) { swtd::gestureBegin(p); p->setValueNotifyingHost(0.0f); swtd::gestureEnd(p); }
        proc.panic();
    };

    /* the macros: always at hand */
    for (int m = 0; m < 2; ++m) {
        auto *l = light(K_M1 + m, R2(MACROS.getX() + 14.0f + (float)m * 104.0f, MACROS.getY() + 34.0f, 96.0f, MACROS.getHeight() - 44.0f), 58.0f,
                        m == 0 ? "MACRO 1" : "MACRO 2");
        l->big = true;
    }
    /* the pages: tabs, and each page's columns (only the chosen page's are shown) */
    const auto &P = pages();
    const float tw = TABS.getWidth() / (float)P.size();
    for (size_t i = 0; i < P.size(); ++i) {
        auto *t = button(P[i].name, R2(TABS.getX() + tw * (float)i, TABS.getY(), tw, TABS.getHeight()), 40u + (juce::uint32)i);
        t->setName("PAGE " + juce::String(P[i].name));
        t->lit = [this, i] { return page == (int)i ? 1.0f : 0.0f; };
        t->onPress = [this, i](const juce::MouseEvent &) { showPage((int)i); };
        tabs.push_back(t);
        const int n = (int)P[i].k.size();
        const float slot = (PAGE.getWidth() - 40.0f) / (float)juce::jmax(6, n), x0 = PAGE.getCentreX() - slot * (float)n * 0.5f;
        for (int j = 0; j < n; ++j) {
            auto *l = light(P[i].k[(size_t)j].first, R2(x0 + slot * (float)j, PAGE.getY() + 14.0f, slot, PAGE.getHeight() - 22.0f), 56.0f,
                            P[i].k[(size_t)j].second);
            l->getProperties().set("page", (int)i);
            l->big = i == 0;                /* PERFORM: the big four */
        }
    }
    sections.push_back({ "PAGE", PAGE });
    sections.push_back({ "MACROS", MACROS });
    showPage(0);
}

void Panel::showPage(int p)
{
    page = juce::jlimit(0, (int)pages().size() - 1, p);
    for (auto *l : knobs)
        if (l->getProperties().contains("page")) l->setVisible((int)l->getProperties()["page"] == page);
    for (auto *t : tabs) t->repaint();
}

void Panel::timerCallback()
{
    const int prog = proc.program.load();
    breath = 0.5f + 0.5f * std::sin((float)(juce::Time::getMillisecondCounter() % 6000u) / 6000.0f * 2.0f * PI);
    for (auto *k : knobs) {
        if (!k->isVisible()) continue;
        const juce::String shown = (k->index() == gp::K_M1 || k->index() == gp::K_M2)
                                       ? juce::String(gp::MACRO[prog % NPRESET][k->index() - gp::K_M1].name) + " " + juce::String(k->value())
                                       : gpx::valueText(k->index(), k->value(), prog);
        const float n = k->norm();
        if (shown != k->shownText || std::abs(n - k->shownNorm) > 1e-4f) { k->shownText = shown; k->shownNorm = n; k->repaint(); }
        k->step();
    }
    for (auto *b : buttons)
        if (b->lit && std::abs(b->lit() - b->shown) > 0.01f) b->repaint();
    cloud.preset = proc.presetName();
    cloud.macro1 = gp::MACRO[prog % NPRESET][0].name;
    cloud.macro2 = gp::MACRO[prog % NPRESET][1].name;
    cloud.step();
}

void Panel::paint(juce::Graphics &g)
{
    if (background.load() == nullptr) {
        constexpr float ART = 2.0f;
        auto *img = new juce::Image(juce::Image::RGB, (int)(W * ART), (int)(H * ART), true, juce::SoftwareImageType());
        {
            juce::Graphics bg(*img);
            bg.addTransform(juce::AffineTransform::scale(ART));
            bg.fillAll(BG);
            /* the head: the name, the maker */
            bg.setColour(TEXT);
            fitText(bg, "GRAIN PIANO", R2(32.0f, 12.0f, 300.0f, 40.0f), mono(32.0f), juce::Justification::centredLeft);
            bg.setColour(GLOW);
            bg.fillRect(34.0f, 52.0f, 46.0f, 2.0f);
            bg.setColour(DIM);
            fitText(bg, "GRANULAR GRAND", R2(90.0f, 46.0f, 200.0f, 14.0f), font(12.0f), juce::Justification::centredLeft);
            /* the cloud's frame, the page's and the macros' panels */
            for (auto rr : { DISPLAY.expanded(8.0f), PAGE, MACROS }) {
                bg.setColour(COAT);
                bg.fillRoundedRectangle(rr, 4.0f);
                bg.setColour(LINE);
                bg.drawRoundedRectangle(rr.reduced(0.5f), 4.0f, 1.0f);
                dust(bg, rr, (juce::uint32)(rr.getX() * 7.0f + rr.getY()), 1.0f);
            }
            bg.setColour(GLOW.withAlpha(0.85f));
            fitText(bg, "MACROS", R2(MACROS.getX() + 12.0f, MACROS.getY() + 6.0f, 120.0f, 16.0f), font(12.5f), juce::Justification::centredLeft);
            bg.setColour(GLOW.withAlpha(0.22f));
            bg.fillRect(MACROS.getX() + 12.0f, MACROS.getY() + 23.0f, MACROS.getWidth() - 24.0f, 1.0f);
            auto tag = juce::ImageCache::getFromMemory(BinaryData::swtdr34mztag_png, BinaryData::swtdr34mztag_pngSize);
            if (tag.isValid()) {
                const float th = 15.0f, tw = th * (float)tag.getWidth() / (float)tag.getHeight();
                bg.setOpacity(0.6f);
                bg.drawImage(tag, R2((float)W - 30.0f - tw, (float)H - 22.0f, tw, th), juce::RectanglePlacement::centred);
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
