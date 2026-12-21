/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* GRAIN PIANO's panel: the SWTD look (as D4WN), fifty years on: no knobs, light. On top the cloud behind
 * glass (the sample's outline, every grain a mote of light drifting up as it fades); under it the FM-1's pages as tabs,
 * each a few light columns, and the preset's two macros always at hand. Drawn at 1280 x 800, scaled to the window. */
#pragma once
#include "PluginProcessor.h"
#include "SectionZoom.h"
#include "SwtdHelp.h"
#include "TipsText.h"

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
    juce::Rectangle<float> tube() const;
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

/* a black cap in a gold ring; lit (from inside, warm) when its state is on */
class CapButton : public juce::Component
{
public:
    CapButton(juce::String text, juce::uint32 variant) : text(std::move(text)), variant(variant) { setName(this->text); }
    std::function<void(const juce::MouseEvent &)> onPress;
    std::function<float()> lit;                  /* 0 .. 1 */
    void paint(juce::Graphics &) override;
    void mouseDown(const juce::MouseEvent &) override;
    void mouseUp(const juce::MouseEvent &) override { down = false; repaint(); }
    juce::String text;
    juce::uint32 variant;
    float shown = -1.0f;
private:
    bool down = false;
};

/* the cloud behind glass */
class Cloud : public juce::Component
{
public:
    explicit Cloud(GpProcessor &p) : proc(p) {}
    void paint(juce::Graphics &) override;
    void step();                                 /* a frame: the grains' light, the motes drift and fade */
    juce::String preset, macro1, macro2;
private:
    GpProcessor &proc;
    GpProcessor::View v;
    struct Mote { float x, y, vx, vy, life, size, heat; };
    std::vector<Mote> motes;
    juce::Image glow;                            /* the light the grains leave (fades each frame) */
    std::vector<float> acc;
    int gw = 0, gh = 0;
    juce::uint32 frame = 0, rng = 12345;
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
private:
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
    szoom::Driver zoom{ *this, panel, (float)gp_ui::Panel::W, (float)gp_ui::Panel::H, juce::Colour(0xfff0b54a), juce::Colour(0xffe8dcc0) };
    bool ready = false;
    swtd::Tips tips { this, "grain-piano-vst", kTips };
    swtd::ValueEntry values { this, tips };
    swtd::HelpButton help { "grain-piano-vst" };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GpEditor)
};
