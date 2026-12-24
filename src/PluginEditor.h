/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* GRAIN PIANO's panel, one of the instruments (NACHTEULE, FLUEGELSCHLAG ...), fifty years on: a window into a grand at night, its
 * strings of glass. A key played lights its string, the string swings, and its grains rise from it. Under it the strip with the
 * sound's name, the pages, and glass tubes full of light instead of knobs. Rendered (tools/design), 1280 x 800, scaled to the window. */
#pragma once
#include "PluginProcessor.h"
#include "SectionZoom.h"
#include "SwtdHelp.h"
#include "TipsText.h"
#include "../common/SwtdPicture.h"

namespace gp_ui {

struct UiResources {
    UiResources() = default;
    ~UiResources();
};

class Panel;

/* a control bound to a parameter; a right click opens MIDI learn and the host's menu */
class Control : public juce::Component
{
public:
    Control(Panel &p, int param) : panel(p), param(param) {}
    int index() const { return param; }
    int value() const;
    float norm() const;
    void setValue(int v);
protected:
    bool hostMenu(const juce::MouseEvent &e);
    bool menuClick = false;
    Panel &panel;
    int param;
};

/* a light column: a glass tube that fills with light up to the value, a bright edge on top, motes rising in the
 * light (the more, the higher); a list's tube is cut into cells, the chosen one lit. Its value above, its name below.
 * Drag up and down (shift: fine), a list's cell by a click, double click: the preset's value, right click: MIDI learn */
class Light : public Control
{
public:
    Light(Panel &p, int param, float tubeW, juce::uint32 variant) : Control(p, param), tubeW(tubeW), variant(variant) {}
    void paint(juce::Graphics &) override;
    void mouseDown(const juce::MouseEvent &) override;
    void mouseDrag(const juce::MouseEvent &) override;
    void mouseUp(const juce::MouseEvent &) override;
    void mouseDoubleClick(const juce::MouseEvent &) override;
    void mouseWheelMove(const juce::MouseEvent &, const juce::MouseWheelDetails &) override;
    void mouseEnter(const juce::MouseEvent &) override { hover = true; repaint(); }
    void mouseExit(const juce::MouseEvent &) override { hover = false; repaint(); }
    void step();                                 /* a frame: the motes */
    juce::Rectangle<float> sprite() const, tube() const;
    float tubeW;
    juce::uint32 variant;
    juce::String label, shownText;
    float shownNorm = -1.0f;
    bool big = false;                            /* (the macros: a larger value) */
private:
    struct Mote { float x, y, v, life; };
    std::vector<Mote> motes;
    juce::uint32 rng = 1;
    float startV = 0;
    bool hover = false, dragging = false;
    int cellAt(float y) const;
};

/* a key of dark glass, lit from inside when its state is on; or a page, a word in the display, the name */
class CapButton : public juce::Component
{
public:
    CapButton(juce::String text, juce::uint32 variant) : text(std::move(text)), variant(variant) { setName(this->text); }
    std::function<void(const juce::MouseEvent &)> onPress;
    std::function<float()> lit;                  /* 0 .. 1 */
    void paint(juce::Graphics &) override;
    void mouseDown(const juce::MouseEvent &) override;
    void mouseUp(const juce::MouseEvent &) override { down = false; repaint(); }
    void mouseEnter(const juce::MouseEvent &) override { repaint(); }
    void mouseExit(const juce::MouseEvent &) override { repaint(); }
    enum Kind { KEY, TAB, FLAT, NAME };          /* a glass key; a page's name; a word in the display; the sound's name */
    Kind kind = KEY;
    juce::String text;
    juce::uint32 variant;
    float shown = -1.0f;
private:
    bool down = false;
};

struct TubeArt { int h = 0; juce::Image tube, gloss; };

/* the window: 88 strings of glass in a dark grand. A key's sound lights its string (between the two pictures, "rest" and "lit"),
 * the string swings, its grains rise from it as motes and drift off; across the pins runs the sound's own wave */
class Cloud : public juce::Component
{
public:
    explicit Cloud(GpProcessor &p) : proc(p) { setOpaque(true); }
    void paint(juce::Graphics &) override;
    void step();                                 /* a frame */
    void sweep() { sweepAt = -8.0f; }            /* a light runs over the strings: another sound */
private:
    GpProcessor &proc;
    GpProcessor::View v{};
    struct Mote { float x, y, vx, vy, life, fade, size, heat; };
    std::vector<Mote> motes;
    struct Key { float light = 0, shown = 0, hit = 0, phase = 0; } key[88];
    float sweepAt = -8.0f, wave[256]{}, top = 0.05f, loud = 0, t = 0;
    void fit(float px);                          /* the pictures at this many pixels per unit */
    void blend();                                /* the columns whose light has changed */
    void dab(float x, float y, float rad, float a);
    float made = 0.0f, want = 1.0f, seenWant = 0.0f;
    std::vector<uint8_t> rest, lit;
    std::vector<int> col;                        /* each column's share of "lit", 0..256 */
    juce::Image out, frame;
    void compose();                              /* out, with the light in the air and the motes: frame */
    int litX0 = 0, litX1 = -1, litY0 = 0, litY1 = -1;   /* where there is light in the air */
    static constexpr int GW = 600, GH = 172;     /* the light in the air: half the window's size */
    std::vector<float> acc;
    juce::Image glow;
    bool glowing = false, quiet = false;
    juce::uint32 rng = 12345, lastLoop = 0;
    float rnd() { rng = rng * 1664525u + 1013904223u; return (float)(rng >> 8) / 16777216.0f; }
};

struct Section { juce::String name; juce::Rectangle<float> area; };

class Panel : public juce::Component, private juce::Timer
{
public:
    explicit Panel(GpProcessor &p);
    ~Panel() override;
    void paint(juce::Graphics &) override;
    std::vector<szoom::Section> zoomSections() const;
    void refresh() { timerCallback(); }
    void showPresetMenu();
    GpProcessor &proc;
    static constexpr int W = 1280, H = 800;
    std::vector<Light *> knobs;                  /* (all the light columns: the page's and the macros) */
    std::vector<CapButton *> tabs;
    void showPage(int page);
    int page = 0;
    std::vector<CapButton *> buttons;
    Cloud cloud;
    const TubeArt &tubeArt(float height);
private:
    std::vector<TubeArt> tubes;
    juce::Image back, tag;
    float want = 1.0f, made = 0.0f, seenWant = 0.0f;
    CapButton *name = nullptr;
    void timerCallback() override;
    void build();
    Light *light(int param, juce::Rectangle<float> r, float tubeW, const juce::String &label);
    CapButton *button(const juce::String &t, juce::Rectangle<float> r, juce::uint32 v);
    void savePreset();
    void importPresets();
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<Section> sections;
    struct Label { juce::String text; juce::Point<float> at; float h; bool title; };
    std::vector<Label> labels;
    int seenGeneration = -1;
    std::unique_ptr<juce::FileChooser> chooser;
};

} // namespace gp_ui

class GpEditor : public juce::AudioProcessorEditor
{
public:
    explicit GpEditor(GpProcessor &);
    ~GpEditor() override;
    void resized() override;
    void paint(juce::Graphics &g) override { g.fillAll(juce::Colour(0xff050506)); }
    gp_ui::Panel &getPanel() { return panel; }
private:
    GpProcessor &proc;
    juce::SharedResourcePointer<gp_ui::UiResources> resources;
    gp_ui::Panel panel;
    szoom::Driver zoom{ *this, panel, (float)gp_ui::Panel::W, (float)gp_ui::Panel::H, juce::Colour(0xff00d4ff), juce::Colour(0xffe9eef0) };
    bool ready = false;
    swtd::Tips tips { this, "grain-piano-vst", kTips };
    swtd::ValueEntry values { this, tips };
    swtd::HelpButton help { "grain-piano-vst" };
    swtd::SoftWindow softWindow{*this};          /* Windows: drawn in software (SwtdPicture.h) */
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GpEditor)
};
