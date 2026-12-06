// Penombre — look & feel: warm dark "half-light" theme.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace theme {
const juce::Colour bg{0xff121014};
const juce::Colour panel{0xff1b191e};
const juce::Colour panel2{0xff232027};
const juce::Colour line{0xff332f38};
const juce::Colour text{0xffe9e2d6};
const juce::Colour dim{0xff8f8798};
const juce::Colour accent{0xffe2a458};   // amber candle light
const juce::Colour accent2{0xff7fb7a6};  // patina green
const juce::Colour warn{0xffd9695f};
const juce::Colour lfo[4] = {juce::Colour(0xff7fb7a6), juce::Colour(0xffb48ad6), juce::Colour(0xffd6c36a), juce::Colour(0xff6aa0d6)};
}  // namespace theme

class PenombreLookAndFeel : public juce::LookAndFeel_V4 {
public:
    PenombreLookAndFeel();
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end,
                          juce::Slider&) override;
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawComboBox(juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override { return juce::Font(juce::FontOptions(13.0f)); }
    juce::Font getPopupMenuFont() override { return juce::Font(juce::FontOptions(14.0f)); }
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return juce::Font(juce::FontOptions(13.0f)); }
};
