/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
/* GRAIN PIANO's panel: the SWTD look (as D4WN): night, plain dark panels, the segment ring knobs, one light (cyan); in the middle, behind glass,
 * the cloud: the sample's outline and every grain as a mote of warm light, drifting up as it fades. Over it the two
 * macros of the preset, under it the preset, MEMORY and the LOOP; then the FM-1's pages as sections, three rows.
 * Drawn at 1280 x 880, scaled to the window. */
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

class Knob : public Control
{
public:
    Knob(Panel &p, int param, float d, juce::uint32 variant) : Control(p, param), d(d), variant(variant) {}
    void paint(juce::Graphics &) override;
    void mouseDown(const juce::MouseEvent &) override;
    void mouseDrag(const juce::MouseEvent &) override;
    void mouseUp(const juce::MouseEvent &) override;
    void mouseDoubleClick(const juce::MouseEvent &) override;
    void mouseWheelMove(const juce::MouseEvent &, const juce::MouseWheelDetails &) override;
    void mouseEnter(const juce::MouseEvent &) override { hover = true; repaint(); }
    void mouseExit(const juce::MouseEvent &) override { hover = false; repaint(); }
    bool hitTest(int x, int y) override;
    float d;
    juce::uint32 variant;
    juce::String shownText;
    float shownNorm = -1.0f;
private:
    float startV = 0;
    bool hover = false, dragging = false;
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
    static constexpr int W = 1280, H = 880;
    std::vector<Knob *> knobs;
    std::vector<CapButton *> buttons;
    Cloud cloud;
private:
    void timerCallback() override;
    void build();
    Knob *knob(int param, juce::Point<float> c, float d, const juce::String &label);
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
