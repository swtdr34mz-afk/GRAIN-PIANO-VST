/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 swtdr34mz */
/* The window's size: kept with the project (the processor's uiScale), and the last size used anywhere as the start
 * for a new instance - so the window opens as large as it was left, also after closing and reopening the DAW. */
#pragma once
#include <juce_core/juce_core.h>

namespace winsize
{
inline juce::File file()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("GRAIN PIANO").getChildFile("window.txt");
}
/* the scale last used in any instance, or def */
inline double last(double def)
{
    auto f = file();
    if (!f.existsAsFile())
        return def;
    double s = f.loadFileAsString().trim().getDoubleValue();
    return s > 0.1 && s < 4.0 ? s : def;
}
inline void remember(double s)
{
    if (s <= 0.1 || s >= 4.0)
        return;
    auto f = file();
    f.getParentDirectory().createDirectory();
    f.replaceWithText(juce::String(s, 4));
}
} // namespace winsize
