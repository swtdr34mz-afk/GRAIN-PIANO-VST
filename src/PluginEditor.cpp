/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
#include "PluginEditor.h"
#include "SwtdGesture.h"
#include "SwtdMidiLearn.h"
#include "SwtdPresets.h"
#include "BinaryData.h"
#include "WindowSize.h"
#include "Pictures.h"
#include <cmath>
#include <atomic>
#include "../common/SwtdPicture.h"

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
/* the layout is that of tools/design/front.py */
const R2 WINDOW(40.0f, 28.0f, 1200.0f, 344.0f), TAGBOX(40.0f, 395.0f, 250.0f, 34.0f), NAMEBOX(968.0f, 395.0f, 272.0f, 34.0f);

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

/* a key of dark glass over a lamp: off, the light only creeps along its lower edge; on, it fills from inside and spills over */
void cap(juce::Graphics &g, R2 r, float on, bool over, juce::uint32 seed)
{
    const float rad = 4.0f;
    const Colour l = lampTint(GLOW, seed, 0).withMultipliedBrightness(0.92f + 0.1f * breath);
    if (on > 0.0f)
        for (auto [e, a] : { std::pair<float, float>{ 3.5f, 0.05f }, { 2.2f, 0.09f }, { 1.0f, 0.16f } }) { g.setColour(l.withAlpha(a * on)); g.fillRoundedRectangle(r.expanded(e), rad + e); }
    g.setGradientFill(juce::ColourGradient(Colour(0xff1b242d), r.getX(), r.getY(), Colour(0xff0a0f14), r.getX(), r.getBottom(), false));
    g.fillRoundedRectangle(r, rad);
    if (on > 0.0f) {
        juce::ColourGradient q(l.interpolatedWith(juce::Colours::white, 0.45f).withAlpha(0.95f * on), r.getCentreX(), r.getCentreY(), l.withMultipliedBrightness(0.55f).withAlpha(0.9f * on), r.getX() - r.getWidth() * 0.08f, r.getY(), true);
        q.addColour(0.5, l.withAlpha(0.92f * on));
        g.setGradientFill(q);
        g.fillRoundedRectangle(r.reduced(1.0f), rad - 1.0f);
    } else {
        g.setGradientFill(juce::ColourGradient(l.withAlpha(over ? 0.34f : 0.17f), r.getCentreX(), r.getBottom(), l.withAlpha(0.0f), r.getCentreX(), r.getY() + r.getHeight() * 0.35f, false));
        g.fillRoundedRectangle(r.reduced(1.0f), rad - 1.0f);
    }
    g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.10f), r.getX(), r.getY(), juce::Colours::transparentWhite, r.getX(), r.getCentreY(), false));
    g.fillRoundedRectangle(r.reduced(1.5f).withHeight(r.getHeight() * 0.42f), rad - 1.0f);
    g.setGradientFill(juce::ColourGradient(Colour(0xff5b6c7b).withAlpha(0.8f), r.getX(), r.getY(), l.withAlpha(over ? 0.8f : 0.42f), r.getX(), r.getBottom(), false));
    g.drawRoundedRectangle(r.reduced(0.5f), rad, 1.0f);
    dust(g, r.reduced(3.0f), seed, 0.4f);
}
/* a picture scaled to exact pixels, put where it belongs in units */
void put(juce::Graphics &g, const juce::Image &im, R2 r)
{
    if (!im.isValid()) return;
    g.setOpacity(1.0f);
    g.drawImageTransformed(im, juce::AffineTransform::scale(r.getWidth() / (float)im.getWidth(), r.getHeight() / (float)im.getHeight()).translated(r.getX(), r.getY()));
}
float pixels(juce::Graphics &g) { return juce::jlimit(0.25f, 2.0f, g.getInternalContext().getPhysicalPixelScaleFactor()); }
} // namespace

UiResources::~UiResources()
{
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
/* the rendered tube: 76 x 236 units, the glass between its sockets at 10 .. 66, 31 .. 205 */
R2 Light::sprite() const
{
    const float top = big ? 36.0f : 32.0f, h = (float)getHeight() - top - 24.0f, w = h * 76.0f / 236.0f;
    return { (float)getWidth() * 0.5f - w * 0.5f, top, w, h };
}
R2 Light::tube() const
{
    const auto r = sprite();
    const float k = r.getHeight() / 236.0f;
    return { r.getX() + 10.0f * k, r.getY() + 31.0f * k, 56.0f * k, 174.0f * k };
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
    const bool list = gpx::isList(param);
    const int n = list ? gpx::listCount(param) : 0;
    /* the value above it, its name below */
    float vh = big ? 22.0f : 18.0f;          /* (a long name and value: smaller, never cut) */
    const float tw = juce::GlyphArrangement::getStringWidth(font(vh), shownText);
    if (tw > (float)getWidth() - 4.0f) vh = juce::jmax(12.0f, vh * ((float)getWidth() - 4.0f) / tw);
    glowText(g, shownText, R2(0.0f, 2.0f, (float)getWidth(), big ? 30.0f : 26.0f), juce::Justification::centred, vh,
             hover || dragging ? Colour(0xff7ff0ff) : GLOW);
    g.setColour(hover || dragging ? TEXT : TEXT.withAlpha(0.78f));
    fitText(g, label, R2(0.0f, (float)getHeight() - 20.0f, (float)getWidth(), 18.0f), font(big ? 15.0f : 14.0f));
    const auto &art = panel.tubeArt(sprite().getHeight() * pixels(g));
    const float lit = list ? 0.35f : v;
    {   /* what it throws on the deck */
        const R2 a = R2(t.getWidth() * 2.9f, t.getHeight() * 1.3f).withCentre({ t.getCentreX(), t.getBottom() - t.getHeight() * 0.5f * juce::jmax(0.25f, lit) });
        juce::Graphics::ScopedSaveState keep(g);
        g.addTransform(juce::AffineTransform::scale(a.getWidth() / a.getHeight(), 1.0f, a.getCentreX(), a.getCentreY()));
        juce::ColourGradient q(GLOW.withAlpha(0.13f * lit), a.getCentreX(), a.getCentreY(), GLOW.withAlpha(0.0f), a.getCentreX(), a.getY(), true);
        q.addColour(0.5, GLOW.withAlpha(0.045f * lit));
        g.setGradientFill(q);
        g.fillEllipse(a.withSizeKeepingCentre(a.getHeight(), a.getHeight()));
    }
    put(g, art.tube, sprite());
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
        /* the light stands in the glass like a liquid: hot in the middle, deep at the walls, a bright skin on top, motes rising */
        const float y = t.getBottom() - v * t.getHeight();
        const R2 beam(t.getX(), y, t.getWidth(), t.getBottom() - y);
        g.setGradientFill(juce::ColourGradient(l.withAlpha(0.92f), t.getX(), y, l.withMultipliedBrightness(0.62f).withAlpha(0.80f), t.getX(), t.getBottom() + 30.0f, false));
        g.fillRect(beam);
        {
            juce::ColourGradient q(Colour(0xd8000a12), t.getX(), y, Colour(0xe0000a12), t.getRight(), y, false);
            q.addColour(0.16, Colour(0x70001420)); q.addColour(0.36, Colour(0x00001420)); q.addColour(0.62, Colour(0x00001420)); q.addColour(0.86, Colour(0x80001420));
            g.setGradientFill(q);
            g.fillRect(beam);
            juce::ColourGradient c(Colour(0x00eafcff), t.getX(), y, Colour(0x00eafcff), t.getRight(), y, false);
            c.addColour(0.26, Colour(0x00eafcff)); c.addColour(0.48, Colour(0x9ceafcff)); c.addColour(0.70, Colour(0x00eafcff));
            g.setGradientFill(c);
            g.fillRect(beam);
        }
        for (auto &m : motes) {
            g.setColour(Colour(0xfff4feff).withAlpha(juce::jlimit(0.0f, 1.0f, m.life) * 0.85f));
            g.fillEllipse(m.x - 1.0f, m.y - 1.0f, 2.0f, 2.0f);
        }
        const float up = juce::jmin(26.0f, y - t.getY());
        if (up > 1.0f) {                /* its shine on the empty glass above */
            g.setGradientFill(juce::ColourGradient(l.withAlpha(0.34f), t.getCentreX(), y, l.withAlpha(0.0f), t.getCentreX(), y - up, false));
            g.fillRect(t.getX() + 2.0f, y - up, t.getWidth() - 4.0f, up);
        }
        g.setColour(l.interpolatedWith(juce::Colours::white, 0.35f).withAlpha(0.55f));
        g.fillEllipse(t.getX() + 1.0f, y - 3.2f, t.getWidth() - 2.0f, 6.4f);
        g.setColour(Colour(0xfff2fdff));
        g.fillEllipse(t.getX() + 4.0f, y - 1.5f, t.getWidth() - 8.0f, 3.0f);
    }
    put(g, art.gloss, sprite());
    /* the scale: fine marks beside the tube */
    if (!list)
        for (int i = 0; i <= 10; ++i) {
            const float yy = t.getBottom() - t.getHeight() * (float)i / 10.0f;
            g.setColour(LINE_HI.withAlpha(i % 5 == 0 ? 1.0f : 0.6f));
            g.fillRect(t.getRight() + 9.0f, yy - 0.5f, i % 5 == 0 ? 7.0f : 4.0f, 1.0f);
        }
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
    const bool over = isMouseOver();
    if (kind == KEY) {
        cap(g, r, l > 0.01f ? 0.85f * l : 0.0f, over, variant * 977u + 13u);
        if (down) { g.setColour(juce::Colours::black.withAlpha(0.25f)); g.fillRoundedRectangle(r, 4.0f); }
    } else if (kind == TAB) {           /* a page: its name, and light in the joint under it */
        const float a = l > 0.01f ? 1.0f : over ? 0.4f : 0.0f;
        const R2 u(r.getX() + 2.0f, r.getBottom() - 1.0f, r.getWidth() - 4.0f, 2.0f);
        g.setColour(Colour(0xff2a3742)); g.fillRoundedRectangle(u, 1.0f);
        if (a > 0.0f) {
            g.setGradientFill(juce::ColourGradient(GLOW.withAlpha(0.30f * a), r.getCentreX(), r.getBottom(), GLOW.withAlpha(0.0f), r.getCentreX(), r.getY(), false));
            g.fillRect(r.getX() + 2.0f, r.getY(), r.getWidth() - 4.0f, r.getHeight());
            for (auto [e, k] : { std::pair<float, float>{ 3.0f, 0.10f }, { 1.5f, 0.25f } }) { g.setColour(GLOW.withAlpha(k * a)); g.fillRoundedRectangle(u.expanded(e * 0.5f, e), 1.0f + e); }
            g.setColour(GLOW.interpolatedWith(juce::Colours::white, 0.55f).withAlpha(a)); g.fillRoundedRectangle(u, 1.0f);
        }
        if (l > 0.5f) { glowText(g, text, r.withTrimmedBottom(3.0f), juce::Justification::centred, 14.0f); return; }
        g.setColour(over ? TEXT : Colour(0xffa3b3bf));
        fitText(g, text, r.withTrimmedBottom(3.0f), font(13.5f));
        return;
    } else if (kind == NAME) {          /* the sound's name, in the display */
        float h = 17.0f;
        const float tw = juce::GlyphArrangement::getStringWidth(mono(h), text);
        if (tw > r.getWidth()) h = juce::jmax(10.0f, h * r.getWidth() / tw);
        glowText(g, text, r, juce::Justification::centred, h, over ? Colour(0xff7ff0ff) : GLOW);
        return;
    }
    if (kind == FLAT && over) { g.setColour(GLOW.withAlpha(0.12f)); g.fillRoundedRectangle(r.expanded(2.0f), 3.0f); }
    if (kind == FLAT && text != "<" && text != ">") { g.setColour(GLOW.withAlpha(0.6f)); g.drawRoundedRectangle(r.withSizeKeepingCentre(r.getWidth(), 20.0f), 4.0f, 1.0f); }
    g.setColour(l > 0.5f ? Colour(0xff02060a) : GLOW.interpolatedWith(TEXT, 0.45f));
    if (text == "<" || text == ">") {   /* the arrows drawn, not as text: the font has no such glyph on every system */
        const float cx = r.getCentreX(), cy = r.getCentreY(), w = 5.0f, h = 6.0f, d = text == "<" ? -1.0f : 1.0f;
        juce::Path tri;
        tri.addTriangle(cx + d * w, cy, cx - d * w, cy - h, cx - d * w, cy + h);
        g.fillPath(tri);
        return;
    }
    fitText(g, text, r.reduced(3.0f, 0.0f), font(13.5f));
}
void CapButton::mouseDown(const juce::MouseEvent &e)
{
    down = true;
    repaint();
    if (onPress) onPress(e);
}

/* ----------------------------------------------------------------------------------------- the window --- */
namespace {
/* where tools/design/strings.py's camera sees key i's string (units of the window) */
constexpr float KP = 13.72f / 88.0f * 1200.0f / 14.0f, KX0 = 600.0f - 44.0f * KP, SY = 62.69f, PINS = 172.0f + 1.64f * SY, HAMMER = 172.0f + 0.98f * SY;
float keyX(int i) { return KX0 + KP * ((float)i + 0.5f); }
float bridgeY(int i) { return 172.0f - (-0.44f + 2.72f * std::pow(1.0f - (float)i / 87.0f, 1.55f)) * SY; }
}

void Cloud::fit(float px)
{
    made = px;
    const int w = juce::roundToInt(1200.0f * px), h = juce::roundToInt(344.0f * px);
    pics::Rgb a[2];
    pics::each(2, [&](int i) { a[i] = pics::sized(i ? "strings_lit_jpg" : "strings_rest_jpg", w, h); });
    rest = std::move(a[0].p); lit = std::move(a[1].p);
    out = juce::Image(juce::Image::RGB, w, h, true, juce::SoftwareImageType());
    frame = juce::Image(juce::Image::RGB, w, h, true, juce::SoftwareImageType());
    col.assign((size_t)w, -1);
}

/* light is not only the string's: a little of it falls on the neighbours */
void Cloud::blend()
{
    if (!out.isValid()) return;
    float k[88 + 8] = {};
    static const float F[5] = { 1.0f, 0.26f, 0.12f, 0.05f, 0.02f };
    for (int i = 0; i < 88; ++i)
        if (key[i].light > 0.002f)
            for (int d = -4; d <= 4; ++d) k[i + 4 + d] += key[i].light * F[std::abs(d)];
    const int w = out.getWidth(), h = out.getHeight();
    std::vector<int> todo;
    for (int x = 0; x < w; ++x) {
        const float u = (((float)x + 0.5f) / made - KX0) / KP - 0.5f;
        const int a = (int)std::floor(u);
        const float m = juce::jlimit(0.0f, 1.0f, (u - (float)a - 0.5f) / 0.3f + 0.5f);
        const float q = k[juce::jlimit(0, 95, a + 4)] * (1.0f - m) + k[juce::jlimit(0, 95, a + 5)] * m;
        const int c = juce::roundToInt(256.0f * juce::jmin(1.0f, q));
        if (c != col[(size_t)x]) { col[(size_t)x] = c; todo.push_back(x); }
    }
    if (todo.empty()) return;
    juce::Image::BitmapData o(out, juce::Image::BitmapData::readWrite);
    for (int y = 0; y < h; ++y) {
        const uint8_t *r = &rest[(size_t)y * (size_t)w * 3], *l = &lit[(size_t)y * (size_t)w * 3];
        uint8_t *d = o.getLinePointer(y);
        for (int x : todo) {
            const int c = col[(size_t)x];
            const uint8_t *p = r + x * 3, *q = l + x * 3;
            auto *z = d + x * o.pixelStride;
            z[juce::PixelRGB::indexR] = (uint8_t)(p[0] + ((q[0] - p[0]) * c >> 8));
            z[juce::PixelRGB::indexG] = (uint8_t)(p[1] + ((q[1] - p[1]) * c >> 8));
            z[juce::PixelRGB::indexB] = (uint8_t)(p[2] + ((q[2] - p[2]) * c >> 8));
        }
    }
}

/* the picture of this moment: the strings, the light in the air and the motes over them, all in one image (drawn one by one through
 * the graphics they cost ten times as much) */
void Cloud::compose()
{
    const int w = out.getWidth(), h = out.getHeight();
    const juce::Image::BitmapData o(out, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData f(frame, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < h; ++y) std::memcpy(f.getLinePointer(y), o.getLinePointer(y), (size_t)(w * o.pixelStride));
    constexpr int R = juce::PixelRGB::indexR, G = juce::PixelRGB::indexG, B = juce::PixelRGB::indexB;
    if (glowing && litX1 >= litX0) {
        const float s = (float)GW / (float)w;
        const juce::Image::BitmapData q(glow, juce::Image::BitmapData::readOnly);
        const int x0 = juce::jlimit(0, w, (int)((float)(litX0 - 1) / s)), x1 = juce::jlimit(0, w, (int)((float)(litX1 + 2) / s) + 1);
        const int y0 = juce::jlimit(0, h, (int)((float)(litY0 - 1) / s)), y1 = juce::jlimit(0, h, (int)((float)(litY1 + 2) / s) + 1);
        for (int y = y0; y < y1; ++y) {
            const float v = juce::jlimit(0.0f, (float)GH - 1.001f, ((float)y + 0.5f) * s - 0.5f);
            const int j = (int)v, fy = (int)((v - (float)j) * 256.0f);
            const auto *a = reinterpret_cast<const juce::PixelARGB *>(q.getLinePointer(j)), *b = reinterpret_cast<const juce::PixelARGB *>(q.getLinePointer(j + 1));
            uint8_t *d = f.getLinePointer(y) + x0 * f.pixelStride;
            for (int x = x0; x < x1; ++x, d += f.pixelStride) {
                const float u = juce::jlimit(0.0f, (float)GW - 1.001f, ((float)x + 0.5f) * s - 0.5f);
                const int i = (int)u;
                if (!(a[i].getAlpha() | a[i + 1].getAlpha() | b[i].getAlpha() | b[i + 1].getAlpha())) continue;
                const int fx = (int)((u - (float)i) * 256.0f), k11 = fx * fy >> 8, k10 = fx - k11, k01 = fy - k11, k00 = 256 - fx - fy + k11;
                auto mix = [&](int p0, int p1, int p2, int p3) { return (p0 * k00 + p1 * k10 + p2 * k01 + p3 * k11) >> 8; };
                const int al = 256 - mix(a[i].getAlpha(), a[i + 1].getAlpha(), b[i].getAlpha(), b[i + 1].getAlpha());
                d[R] = (uint8_t)juce::jmin(255, (d[R] * al >> 8) + mix(a[i].getRed(), a[i + 1].getRed(), b[i].getRed(), b[i + 1].getRed()));
                d[G] = (uint8_t)juce::jmin(255, (d[G] * al >> 8) + mix(a[i].getGreen(), a[i + 1].getGreen(), b[i].getGreen(), b[i + 1].getGreen()));
                d[B] = (uint8_t)juce::jmin(255, (d[B] * al >> 8) + mix(a[i].getBlue(), a[i + 1].getBlue(), b[i].getBlue(), b[i + 1].getBlue()));
            }
        }
    }
    for (auto &m : motes) {
        if (m.size > 5.0f) continue;
        const float al = 0.9f * juce::jmin(1.0f, (1.0f - m.life) * 8.0f) * juce::jlimit(0.0f, 1.0f, m.life * 1.5f), rad = 0.5f * m.size * made, cx = m.x * made, cy = m.y * made;
        const Colour c = GLOW.interpolatedWith(Colour(0xfff4feff), 0.45f + 0.55f * m.heat);
        for (int y = juce::jmax(0, (int)(cy - rad - 1.0f)); y <= juce::jmin(h - 1, (int)(cy + rad + 1.0f)); ++y)
            for (int x = juce::jmax(0, (int)(cx - rad - 1.0f)); x <= juce::jmin(w - 1, (int)(cx + rad + 1.0f)); ++x) {
                const float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy, in = juce::jlimit(0.0f, 1.0f, rad + 0.5f - std::sqrt(dx * dx + dy * dy)) * juce::jmin(1.0f, rad * 2.0f);
                const int k = (int)(256.0f * al * in);
                if (k <= 0) continue;
                uint8_t *d = f.getLinePointer(y) + x * f.pixelStride;
                d[R] = (uint8_t)(d[R] + ((c.getRed() - d[R]) * k >> 8)); d[G] = (uint8_t)(d[G] + ((c.getGreen() - d[G]) * k >> 8)); d[B] = (uint8_t)(d[B] + ((c.getBlue() - d[B]) * k >> 8));
            }
    }
    /* the sound itself: its wave runs over the pins, whatever is played; a hot line in a soft shine */
    if (loud > 0.0f) {
        const float y0 = PINS + 16.0f, wu = (float)w / made, amp = 26.0f * std::pow(juce::jmin(1.0f, loud * 1.4f), 0.35f), a = std::sqrt(juce::jmin(1.0f, loud * 2.5f));
        auto at = [&](int x) {                  /* (between the samples a smooth curve) */
            const float u = juce::jlimit(0.0f, 1.0f, ((float)x / made - 6.0f) / (wu - 12.0f)), q = u * 255.0f, fr = q - std::floor(q);
            const int n = (int)q;
            auto z = [&](int k) { return juce::jlimit(-1.0f, 1.0f, wave[juce::jlimit(0, 255, k)]); };
            const float m = z(n - 1), b = z(n), c = z(n + 1), d = z(n + 2), e = std::sqrt(std::sin(PI * u));
            return (y0 - amp * (e > 0.0f ? e : 0.0f) * (b + 0.5f * fr * (c - m + fr * (2.0f * m - 5.0f * b + 4.0f * c - d + fr * (3.0f * (b - c) + d - m))))) * made;
        };
        const int x0 = (int)(6.0f * made), x1 = w - x0;
        const float reach = 6.0f * made;
        float was = at(x0 - 1), now = at(x0);
        for (int x = x0; x < x1; ++x) {
            const float next = at(x + 1), sl = 0.5f * (next - was), k = 1.0f / std::sqrt(1.0f + sl * sl);
            const float end = juce::jmin(1.0f, (float)juce::jmin(x - x0, x1 - x) / (30.0f * made));
            const int ya = juce::jmax(0, (int)(now - reach / k)), yb = juce::jmin(h - 1, (int)(now + reach / k) + 1);
            for (int y = ya; y <= yb; ++y) {
                const float ds = std::abs((float)y + 0.5f - now) * k / made, core = juce::jlimit(0.0f, 1.0f, (0.65f - ds) * made + 0.5f);
                const float sh = juce::jmax(0.0f, 1.0f - ds / 6.0f), soft = 0.36f * sh * sh * sh;
                const int kc = (int)(256.0f * 0.92f * a * end * core), ks = (int)(256.0f * a * end * soft);
                uint8_t *d = f.getLinePointer(y) + x * f.pixelStride;
                d[G] = (uint8_t)(d[G] + ((212 - d[G]) * ks >> 8)); d[B] = (uint8_t)(d[B] + ((255 - d[B]) * ks >> 8));
                d[R] = (uint8_t)(d[R] + ((230 - d[R]) * kc >> 8)); d[G] = (uint8_t)(d[G] + ((251 - d[G]) * kc >> 8)); d[B] = (uint8_t)(d[B] + ((255 - d[B]) * kc >> 8));
            }
            was = now; now = next;
        }
    }
}

/* a soft spot of light in the air */
void Cloud::dab(float x, float y, float rad, float a)
{
    const float cx = x * 0.5f, cy = y * 0.5f, r = rad * 0.5f;
    const int x0 = juce::jmax(0, (int)(cx - r)), x1 = juce::jmin(GW - 1, (int)(cx + r) + 1), y0 = juce::jmax(0, (int)(cy - r)), y1 = juce::jmin(GH - 1, (int)(cy + r) + 1);
    for (int j = y0; j <= y1; ++j)
        for (int i = x0; i <= x1; ++i) {
            const float dx = (float)i + 0.5f - cx, dy = (float)j + 0.5f - cy, q = 1.0f - (dx * dx + dy * dy) / (r * r);
            if (q > 0.0f) acc[(size_t)(j * GW + i)] += a * q * q;
        }
}

void Cloud::step()
{
    proc.view(v);
    constexpr float dt = 1.0f / 40.0f;
    t += dt;
    if (acc.empty()) { acc.assign((size_t)(GW * GH), 0.0f); glow = juce::Image(juce::Image::ARGB, GW, GH, true, juce::SoftwareImageType()); }
    if (made > 0.0f && std::abs(want - made) > 0.001f && want == seenWant) { fit(want); quiet = false; }
    seenWant = want;
    /* the strings: at once bright, then as the sound fades */
    bool busy = false;
    if (sweepAt < 96.0f) { sweepAt += 116.0f * dt; busy = true; }
    for (int i = 0; i < 88; ++i) {
        Key &k = key[i];
        const float lv = std::pow(juce::jlimit(0.0f, 1.0f, v.key[i] * 1.8f), 0.45f);
        if (lv > k.shown + 0.12f) k.hit = 1.0f;
        k.shown += (lv - k.shown) * (lv > k.shown ? 0.9f : 0.18f);
        k.hit *= 0.86f;
        k.phase += (0.9f + 0.011f * (float)i) * 1.9f;
        const float d = ((float)i - sweepAt) / 5.0f, sw = sweepAt < 96.0f ? 0.75f * std::exp(-d * d) : 0.0f;
        k.light = juce::jmin(1.0f, juce::jmax(sw, 0.95f * k.shown + 0.3f * k.hit * k.shown));
        if (k.shown < 0.004f) k.shown = 0.0f;
        busy |= k.light > 0.002f;
    }
    /* the wave */
    loud += (juce::jmin(1.0f, v.level * 3.0f) - loud) * (v.level * 3.0f > loud ? 0.5f : 0.08f);
    float pk = 0.02f;
    for (float x : v.wave) pk = juce::jmax(pk, std::abs(x));
    top += (pk - top) * (pk > top ? 0.6f : 0.04f);           /* (a quiet sound fills the line too: its brightness tells how loud) */
    for (int i = 0; i < 256; ++i) wave[i] += (v.wave[i] / top - wave[i]) * 0.7f;
    if (loud < 0.002f) loud = 0.0f; else busy = true;
    /* the grains: each leaves the string of its key, where on the string is where in the note it plays */
    for (auto &a : acc) a *= 0.86f;
    for (int i = 0; i < v.ng; ++i) {
        const float lv = (float)v.glvl[i] / 255.0f;
        if (lv < 0.02f) continue;
        const int k = juce::jlimit(0, 87, (int)v.vnote[v.gvoice[i] % G_NV] - 21);
        const float top = bridgeY(k), y = HAMMER + (top - HAMMER) * (float)v.gpos[i] / 255.0f, x = keyX(k);
        /* (its light lies along the string, and many grains in one place shine, they do not burn a hole) */
        const float a = 0.05f * lv / (1.0f + 1.5f * acc[(size_t)(juce::jlimit(0, GH - 1, (int)(y * 0.5f)) * GW + juce::jlimit(0, GW - 1, (int)(x * 0.5f)))]);
        for (float d : { -22.0f, -9.0f, 0.0f, 9.0f, 22.0f }) dab(x, y + d, 13.0f - 0.2f * std::abs(d), a * (1.0f - 0.028f * std::abs(d)));
        for (int sp = 0; sp < 2; ++sp)
            if (rnd() < 0.75f * lv && motes.size() < 900) {
                const bool far = rnd() < 0.10f;      /* now and then one close to the eye: large, soft */
                motes.push_back({ x + (rnd() - 0.5f) * 5.0f, y + (rnd() - 0.5f) * 14.0f, (rnd() - 0.5f) * 0.9f, -0.5f - 1.1f * rnd(), 1.0f, 0.005f + 0.011f * rnd(),
                                  far ? 6.0f + 9.0f * rnd() : 0.7f + 1.5f * rnd() * (0.4f + lv), rnd() });
            }
    }
    for (auto &m : motes) {             /* a slow draught carries them up under the lid */
        const float a = std::sin(m.x * 0.011f + t * 0.35f) + std::sin(m.y * 0.019f - t * 0.27f + m.x * 0.004f);
        m.vx += (0.35f * a - m.vx) * 0.03f + (rnd() - 0.5f) * 0.05f;
        m.vy += (-0.55f - 0.35f * m.heat - m.vy) * 0.03f;
        m.x += m.vx; m.y += m.vy; m.life -= m.fade;
        const float in = juce::jmin(1.0f, (1.0f - m.life) * 8.0f) * juce::jmax(0.0f, m.life);
        if (m.size > 5.0f) dab(m.x, m.y, m.size * 2.0f, 0.030f * in);
        else dab(m.x, m.y, 7.0f, 0.035f * in);
    }
    motes.erase(std::remove_if(motes.begin(), motes.end(), [](const Mote &m) { return m.life <= 0.0f || m.y < -12.0f; }), motes.end());
    busy |= !motes.empty() || v.ng > 0;
    if (busy || glowing) {
        glowing = false;
        litX0 = GW; litX1 = -1; litY0 = GH; litY1 = -1;
        juce::Image::BitmapData bd(glow, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < GH; ++y) {
            auto *p = reinterpret_cast<juce::PixelARGB *>(bd.getLinePointer(y));
            for (int x = 0; x < GW; ++x) {
                const float q = acc[(size_t)(y * GW + x)];
                if (q < 0.004f) { p[x].setARGB(0, 0, 0, 0); continue; }
                glowing = true;
                litX0 = juce::jmin(litX0, x); litX1 = juce::jmax(litX1, x); litY0 = juce::jmin(litY0, y); litY1 = juce::jmax(litY1, y);
                const float a = q / (1.0f + q), h = a * a, al = 230.0f * a;
                p[x].setARGB((uint8_t)al, (uint8_t)(al * juce::jmin(0.82f, 0.02f + 1.05f * h)), (uint8_t)(al * (0.74f + 0.22f * a)), (uint8_t)al);
            }
        }
    }
    const auto loopNow = (juce::uint32)(v.loopWhere * 1000.0f) * 31u + (juce::uint32)(v.loopPlay * 4 + v.loopRec) + (juce::uint32)v.nev * 100003u + (juce::uint32)juce::roundToInt(v.bpm) * 7919u + (juce::uint32)v.loopBars * 15485863u;
    if (busy || glowing || !quiet || loopNow != lastLoop) repaint();     /* (nothing sounds: nothing is drawn) */
    quiet = !busy && !glowing;
    lastLoop = loopNow;
}

void Cloud::paint(juce::Graphics &g)
{
    const R2 r = getLocalBounds().toFloat();
    const float W = r.getWidth(), H = r.getHeight();
    want = pixels(g);
    if (made <= 0.0f) fit(want);
    blend();
    const bool air = glowing || !motes.empty() || loud > 0.0f;
    if (air) compose();
    put(g, air ? frame : out, r);
    int many = 0;
    for (auto &k : key) many += k.shown >= 0.03f;
    /* the strings swing: a few positions of each at once, as the eye sees it */
    for (int i = 0; i < 88; ++i) {
        const Key &k = key[i];
        if (k.shown < 0.03f) continue;
        const float x = keyX(i), y1 = bridgeY(i), len = PINS - y1, amp = (1.2f + 4.6f * (1.0f - (float)i / 87.0f)) * k.shown * (0.7f + 0.6f * k.hit);
        for (int q = 0; q < (many > 10 ? 1 : 3); ++q) {
            const float ph = k.phase + (float)q * 2.1f, a1 = amp * std::sin(ph), a2 = 0.45f * amp * std::sin(ph * 2.03f + 1.0f), a3 = 0.22f * amp * std::sin(ph * 3.1f);
            juce::Path p;
            for (int j = 0; j <= 18; ++j) {
                const float u = (float)j / 18.0f, px = x + a1 * std::sin(PI * u) + a2 * std::sin(2.0f * PI * u) + a3 * std::sin(3.0f * PI * u), py = y1 + len * u;
                if (j == 0) p.startNewSubPath(px, py); else p.lineTo(px, py);
            }
            if (q == 0) { g.setColour(GLOW.withAlpha(0.13f * k.shown)); g.strokePath(p, juce::PathStrokeType(5.0f)); }
            g.setColour(GLOW.interpolatedWith(juce::Colours::white, 0.55f).withAlpha((q == 0 ? 0.75f : 0.38f) * k.shown));
            g.strokePath(p, juce::PathStrokeType(q == 0 ? 1.1f : 0.8f));
        }
    }
    /* the LOOP along the sill: its bars, the notes in it, where it is */
    g.setGradientFill(juce::ColourGradient(Colour(0x00020508), 0.0f, H - 40.0f, Colour(0xe6020508), 0.0f, H - 18.0f, false));
    g.fillRect(0.0f, H - 40.0f, W, 40.0f);
    {
        const R2 lr(150.0f, H - 17.0f, W - 300.0f, 9.0f);
        const int bars = juce::jmax(1, v.loopBars);
        g.setColour(GLOW.withAlpha(0.05f)); g.fillRect(lr);
        g.setColour(Colour(0xff2c3b47)); g.drawRect(lr, 1.0f);
        for (int b = 1; b < bars; ++b) g.fillRect(lr.getX() + lr.getWidth() * (float)b / (float)bars, lr.getY(), 1.0f, lr.getHeight());
        for (int i = 0; i < v.nev; ++i) {
            if (v.evKind[i] != 0) continue;
            const float x = lr.getX() + lr.getWidth() * v.evWhere[i], y = lr.getBottom() - 2.0f - (lr.getHeight() - 4.0f) * juce::jlimit(0.0f, 1.0f, (v.evPitch[i] - 36.0f) / 60.0f);
            g.setColour(GLOW.withAlpha(0.9f)); g.fillRect(x - 1.0f, y - 1.0f, 2.0f, 2.0f);
        }
        if (v.loopPlay || v.loopRec) {
            const Colour c = v.loopRec == 2 ? Colour(0xffff3b4e) : GLOW;
            const float x = lr.getX() + lr.getWidth() * v.loopWhere;
            g.setColour(c.withAlpha(0.25f)); g.fillRect(x - 3.0f, lr.getY() - 3.0f, 6.0f, lr.getHeight() + 6.0f);
            g.setColour(c); g.fillRect(x - 1.0f, lr.getY() - 3.0f, 2.0f, lr.getHeight() + 6.0f);
        }
        const juce::String st = v.loopRec == 1 ? "COUNT-IN" : v.loopRec == 2 ? "REC" : v.loopPlay ? "PLAY" : "LOOP";
        g.setColour(Colour(0xff9fb2c0));
        fitText(g, st + "  " + juce::String(bars) + (bars == 1 ? " BAR" : " BARS"), R2(18.0f, H - 21.0f, 124.0f, 16.0f), mono(12.5f), juce::Justification::centredLeft);
        fitText(g, (v.hostTempo ? "DAW  " : "") + juce::String(juce::roundToInt(v.bpm)) + " BPM", R2(W - 142.0f, H - 21.0f, 124.0f, 16.0f), mono(12.5f), juce::Justification::centredRight);
    }
    /* the glass: a soft reflection */
    {
        juce::Path p;
        p.addQuadrilateral(W * 0.60f, 0.0f, W * 0.78f, 0.0f, W * 0.66f, H, W * 0.48f, H);
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(0.016f), W * 0.7f, 0.0f, juce::Colours::transparentWhite, W * 0.56f, H, false));
        g.fillPath(p);
    }
}

/* ------------------------------------------------------------------------------------------ panel --- */
Panel::Panel(GpProcessor &p) : proc(p), cloud(p)
{
    setSize(W, H);
    build();
    tag = swtd::soft(juce::ImageCache::getFromMemory(BinaryData::swtdr34mztag_png, BinaryData::swtdr34mztag_pngSize));
    startTimerHz(40);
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
        { "KEYS", { { gpx::X_SCALE, "SCALE" }, { gpx::X_ROOT, "ROOT" }, { gpx::X_KEYS, "KEYS" }, { gpx::X_VLIMIT, "VOICE LIMIT" } } },
        { "SPLIT", { { gpx::X_LOW, "LOW SPLIT" }, { gpx::X_LPOINT, "LOW POINT" }, { gpx::X_LLEV, "LOW LEVEL" }, { gpx::X_SOCT, "OCTAVE" }, { gpx::X_SPOINT, "POINT" }, { gpx::X_SLSC, "LEFT SCALE" } } },
    };
    return P;
}
const R2 PAGE(30.0f, 498.0f, 976.0f, 286.0f), MACROS(1022.0f, 456.0f, 228.0f, 328.0f), TABS(30.0f, 452.0f, 976.0f, 40.0f);
}

void Panel::build()
{
    using namespace gp;
    addAndMakeVisible(cloud);
    cloud.setBounds(WINDOW.toNearestInt());
    /* the strip: MEMORY, PANIC, the LOOP, the display with the sound's name */
    const float by = 393.0f, bh = 38.0f;
    auto flat = [](CapButton *b, CapButton::Kind k) { b->kind = k; return b; };
    auto *prev = flat(button("<", { NAMEBOX.getX(), by, 34.0f, bh }, 1), CapButton::FLAT);
    prev->setName("PRESETS");
    prev->onPress = [this](const juce::MouseEvent &) { proc.setCurrentProgram((proc.program.load() + NPRESET - 1) % NPRESET); };
    auto *next = flat(button(">", { NAMEBOX.getRight() - 34.0f, by, 34.0f, bh }, 2), CapButton::FLAT);
    next->setName("PRESETS");
    next->onPress = [this](const juce::MouseEvent &) { proc.setCurrentProgram((proc.program.load() + 1) % NPRESET); };
    name = flat(button("PRESETS", { NAMEBOX.getX() + 32.0f, by, 150.0f, bh }, 3), CapButton::NAME);
    name->onPress = [this](const juce::MouseEvent &) { showPresetMenu(); };
    flat(button("SAVE", { NAMEBOX.getRight() - 90.0f, by, 56.0f, bh }, 4), CapButton::FLAT)->onPress = [this](const juce::MouseEvent &) { savePreset(); };
    auto *mem = button("MEMORY", { 304.0f, by, 92.0f, bh }, 5);
    mem->setName("MEMORY FREEZE");
    mem->lit = [this] { return proc.value(gpx::X_MEMORY) ? 1.0f : 0.0f; };
    mem->onPress = [this](const juce::MouseEvent &) {
        auto *p = proc.param(gpx::X_MEMORY);
        swtd::gestureBegin(p);
        p->setValueNotifyingHost(proc.value(gpx::X_MEMORY) ? 0.0f : 1.0f);
        swtd::gestureEnd(p);
    };
    auto *pan = button("PANIC", { 398.0f, by, 80.0f, bh }, 9);
    pan->onPress = [this](const juce::MouseEvent &) {
        if (auto *p = proc.param(gpx::X_MEMORY); p->getValue() > 0.5f) { swtd::gestureBegin(p); p->setValueNotifyingHost(0.0f); swtd::gestureEnd(p); }
        proc.panic();
    };
    auto *play = button("PLAY", { 768.0f, by, 62.0f, bh }, 8);
    play->onPress = [this](const juce::MouseEvent &) { proc.loopPlay(); };
    play->lit = [this] { GpProcessor::View v; proc.view(v); return v.loopPlay ? 1.0f : 0.0f; };
    auto *rec = button("REC", { 832.0f, by, 54.0f, bh }, 7);
    rec->onPress = [this](const juce::MouseEvent &) { proc.loopRec(); };
    rec->lit = [this] { GpProcessor::View v; proc.view(v); return v.loopRec == 2 ? 1.0f : v.loopRec == 1 ? ((juce::Time::getMillisecondCounter() / 250u) & 1u ? 1.0f : 0.2f) : 0.0f; };
    button("CLEAR", { 888.0f, by, 66.0f, bh }, 6)->onPress = [this](const juce::MouseEvent &) { proc.loopClear(); };

    /* the macros: always at hand */
    for (int m = 0; m < 2; ++m) {
        auto *l = light(K_M1 + m, R2(MACROS.getX() + 14.0f + (float)m * 104.0f, MACROS.getY() + 30.0f, 96.0f, MACROS.getHeight() - 36.0f), 58.0f,
                        m == 0 ? "MACRO 1" : "MACRO 2");
        l->big = true;
    }
    /* the pages: tabs, and each page's columns (only the chosen page's are shown) */
    const auto &P = pages();
    const float tw = TABS.getWidth() / (float)P.size();
    for (size_t i = 0; i < P.size(); ++i) {
        auto *t = button(P[i].name, R2(TABS.getX() + tw * (float)i, TABS.getY(), tw, TABS.getHeight()), 40u + (juce::uint32)i);
        t->kind = CapButton::TAB;
        t->setName("PAGE " + juce::String(P[i].name));
        t->lit = [this, i] { return page == (int)i ? 1.0f : 0.0f; };
        t->onPress = [this, i](const juce::MouseEvent &) { showPage((int)i); };
        tabs.push_back(t);
        const int n = (int)P[i].k.size();
        const float slot = juce::jmin(200.0f, (PAGE.getWidth() - 40.0f) / (float)n), x0 = PAGE.getCentreX() - slot * (float)n * 0.5f;
        for (int j = 0; j < n; ++j) {
            auto *l = light(P[i].k[(size_t)j].first, R2(x0 + slot * (float)j, PAGE.getY() + 8.0f, slot, PAGE.getHeight() - 14.0f), 56.0f,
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
    if (name->text != proc.presetName()) { name->text = proc.presetName(); name->repaint(); cloud.sweep(); }
    if (std::abs(want - made) > 0.001f && want == seenWant) { back = {}; repaint(); }   /* (the window's size stands still again: sharp pictures) */
    seenWant = want;
    cloud.step();
}

/* the front, rendered (tools/design/front.py), at the window's own pixels */
void Panel::paint(juce::Graphics &g)
{
    want = pixels(g);
    if (!back.isValid()) { made = want; back = pics::image(pics::sized("panel_jpg", juce::roundToInt(W * made), juce::roundToInt(H * made))); }
    put(g, back, getLocalBounds().toFloat());
    if (tag.isValid()) {
        const float th = 19.0f;
        g.setOpacity(0.85f);
        g.drawImage(tag, R2(TAGBOX.getX() + 14.0f, TAGBOX.getCentreY() - th * 0.5f, 160.0f, th), juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid);
        g.setOpacity(1.0f);
    }
    g.setGradientFill(juce::ColourGradient(GLOW.withAlpha(0.07f), NAMEBOX.getCentreX(), NAMEBOX.getCentreY(), GLOW.withAlpha(0.0f), NAMEBOX.getX(), NAMEBOX.getY(), true));
    g.fillRoundedRectangle(NAMEBOX, 3.0f);
    g.setColour(GLOW.withAlpha(0.85f));
    fitText(g, "MACROS", R2(MACROS.getX(), MACROS.getY() + 8.0f, MACROS.getWidth(), 16.0f), font(13.0f));
    g.setColour(GLOW.withAlpha(0.25f));
    for (float x : { MACROS.getX() + 14.0f, MACROS.getRight() - 78.0f }) g.fillRect(x, MACROS.getY() + 16.0f, 64.0f, 1.0f);
}

/* the glass tube at this height in pixels, and what shines on its glass alone (over the light in it) */
const TubeArt &Panel::tubeArt(float height)
{
    const int h = juce::jmax(20, juce::roundToInt(height)), w = juce::jmax(6, juce::roundToInt((float)h * 76.0f / 236.0f));
    for (auto &a : tubes) if (a.h == h) return a;
    if (tubes.size() > 6) tubes.erase(tubes.begin());
    TubeArt a;
    a.h = h;
    const auto src = pics::load("tube_png").convertedToFormat(juce::Image::ARGB);
    auto blank = [&] { return juce::Image(juce::Image::ARGB, w, h, true, juce::SoftwareImageType()); };
    a.tube = blank(); a.gloss = blank();
    std::vector<uint8_t> in((size_t)(src.getWidth() * src.getHeight() * 4)), out((size_t)(w * h * 4));
    {
        const juce::Image::BitmapData b(src, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < b.height; ++y) std::memcpy(&in[(size_t)(y * b.width * 4)], b.getLinePointer(y), (size_t)b.width * 4);
    }
    pics::scale(in.data(), src.getWidth(), src.getHeight(), src.getWidth() * 4, out.data(), w, h, 4);
    juce::Image::BitmapData t(a.tube, juce::Image::BitmapData::writeOnly), q(a.gloss, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < h; ++y) {
        std::memcpy(t.getLinePointer(y), &out[(size_t)(y * w * 4)], (size_t)w * 4);
        const float v = ((float)y + 0.5f) / (float)h * 236.0f;
        for (int x = 0; x < w; ++x) {
            const float u = ((float)x + 0.5f) / (float)w * 76.0f;
            const auto *c = reinterpret_cast<const juce::PixelARGB *>(t.getPixelPointer(x, y));
            const bool glass = v > 31.0f && v < 205.0f && u > 10.0f && u < 66.0f;
            const auto l = (uint8_t)juce::roundToInt(0.8f * (float)juce::jmax(c->getRed(), c->getGreen(), c->getBlue()));
            if (glass) reinterpret_cast<juce::PixelARGB *>(q.getPixelPointer(x, y))->setARGB(l, (uint8_t)(l * 220 / 255), (uint8_t)(l * 245 / 255), l);
        }
    }
    tubes.push_back(std::move(a));
    return tubes.back();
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
    help.place(233.0f / 1280.0f, 412.0f / 800.0f, 21.0f / 1280.0f);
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
    help.place(233.0f / 1280.0f, 412.0f / 800.0f, 21.0f / 1280.0f);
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
