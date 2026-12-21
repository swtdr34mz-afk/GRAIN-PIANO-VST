/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 swtdr34mz */
#pragma once
#include <juce_graphics/juce_graphics.h>
#include <juce_events/juce_events.h>

namespace gp_ui {
/* the glossy black seven-lobed knob, lit by the lamp; its body turns with its value (angle in radians from straight up) */
void paintKnob(juce::Graphics &g, juce::Point<float> c, float d, float angle, juce::uint32 variant);
float knobLineAngle(float rot);
int knobPictureGeneration();          /* goes up as pictures made in the background arrive */
void waitForKnobPictures();           /* (tools) */
void releaseKnobPictures();           /* with the last window */
}
