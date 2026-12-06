#include "Theme.h"

PenombreLookAndFeel::PenombreLookAndFeel() {
    setColour(juce::ResizableWindow::backgroundColourId, theme::bg);
    setColour(juce::Label::textColourId, theme::text);
    setColour(juce::ComboBox::backgroundColourId, theme::panel2);
    setColour(juce::ComboBox::textColourId, theme::text);
    setColour(juce::ComboBox::outlineColourId, theme::line);
    setColour(juce::ComboBox::arrowColourId, theme::accent);
    setColour(juce::PopupMenu::backgroundColourId, theme::panel2);
    setColour(juce::PopupMenu::textColourId, theme::text);
    setColour(juce::PopupMenu::highlightedBackgroundColourId, theme::accent.withAlpha(0.25f));
    setColour(juce::PopupMenu::highlightedTextColourId, theme::text);
    setColour(juce::TextButton::buttonColourId, theme::panel2);
    setColour(juce::TextButton::buttonOnColourId, theme::accent.withAlpha(0.35f));
    setColour(juce::TextButton::textColourOffId, theme::text);
    setColour(juce::TextButton::textColourOnId, theme::text);
    setColour(juce::Slider::textBoxTextColourId, theme::text);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::TooltipWindow::backgroundColourId, theme::panel2);
    setColour(juce::TooltipWindow::textColourId, theme::text);
}

void PenombreLookAndFeel::drawRotarySlider(juce::Graphics& g, int x, int y, int w, int h, float pos, float start,
                                           float end, juce::Slider& s) {
    const auto bounds = juce::Rectangle<float>((float)x, (float)y, (float)w, (float)h).reduced(3.f);
    const float r = std::min(bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float angle = start + pos * (end - start);
    // track
    juce::Path bgArc;
    bgArc.addCentredArc(c.x, c.y, r - 2.f, r - 2.f, 0.f, start, end, true);
    g.setColour(theme::line);
    g.strokePath(bgArc, juce::PathStrokeType(3.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    // value arc (from the bipolar centre when the range crosses zero)
    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float from = bipolar ? (start + end) * 0.5f : start;
    juce::Path valArc;
    valArc.addCentredArc(c.x, c.y, r - 2.f, r - 2.f, 0.f, std::min(from, angle), std::max(from, angle), true);
    g.setColour(s.isEnabled() ? theme::accent : theme::dim);
    g.strokePath(valArc, juce::PathStrokeType(3.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    // knob body
    const float kr = r - 7.f;
    g.setGradientFill(juce::ColourGradient(theme::panel2.brighter(0.15f), c.x, c.y - kr, theme::panel.darker(0.3f), c.x, c.y + kr, false));
    g.fillEllipse(c.x - kr, c.y - kr, kr * 2.f, kr * 2.f);
    g.setColour(theme::line);
    g.drawEllipse(c.x - kr, c.y - kr, kr * 2.f, kr * 2.f, 1.f);
    // pointer
    juce::Path p;
    p.addRoundedRectangle(-1.5f, -kr + 2.f, 3.f, kr * 0.55f, 1.5f);
    g.setColour(theme::text);
    g.fillPath(p, juce::AffineTransform::rotation(angle).translated(c.x, c.y));
}

void PenombreLookAndFeel::drawToggleButton(juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool) {
    auto r = b.getLocalBounds().toFloat().reduced(1.f);
    const bool on = b.getToggleState();
    g.setColour(on ? theme::accent.withAlpha(0.85f) : theme::panel2.brighter(highlighted ? 0.1f : 0.f));
    g.fillRoundedRectangle(r, r.getHeight() * 0.5f);
    g.setColour(on ? theme::accent : theme::line);
    g.drawRoundedRectangle(r, r.getHeight() * 0.5f, 1.f);
    g.setColour(on ? theme::bg : theme::text);
    g.setFont(juce::Font(juce::FontOptions(12.5f)));
    g.drawFittedText(b.getButtonText(), b.getLocalBounds().reduced(6, 0), juce::Justification::centred, 1);
}

void PenombreLookAndFeel::drawButtonBackground(juce::Graphics& g, juce::Button& b, const juce::Colour&, bool highlighted,
                                               bool down) {
    auto r = b.getLocalBounds().toFloat().reduced(0.5f);
    auto col = b.getToggleState() ? theme::accent.withAlpha(0.35f) : theme::panel2;
    if (highlighted) col = col.brighter(0.08f);
    if (down) col = col.brighter(0.15f);
    g.setColour(col);
    g.fillRoundedRectangle(r, 5.f);
    g.setColour(b.getToggleState() ? theme::accent : theme::line);
    g.drawRoundedRectangle(r, 5.f, 1.f);
}

void PenombreLookAndFeel::drawComboBox(juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) {
    auto r = juce::Rectangle<float>(0.f, 0.f, (float)w, (float)h).reduced(0.5f);
    g.setColour(theme::panel2);
    g.fillRoundedRectangle(r, 5.f);
    g.setColour(box.hasKeyboardFocus(false) ? theme::accent : theme::line);
    g.drawRoundedRectangle(r, 5.f, 1.f);
    juce::Path arrow;
    const float ax = (float)w - 12.f, ay = (float)h * 0.5f;
    arrow.addTriangle(ax - 4.f, ay - 2.f, ax + 4.f, ay - 2.f, ax, ay + 3.f);
    g.setColour(theme::accent);
    g.fillPath(arrow);
}
