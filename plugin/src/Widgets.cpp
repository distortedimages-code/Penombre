#include "Widgets.h"

namespace {
juce::String utf8(const std::string& s) { return juce::String::fromUTF8(s.c_str()); }
constexpr int kKnobW = 74, kKnobH = 86, kRowH = 30;

juce::String formatValue(const pnb::ParamDef& d, float v) {
    juce::String s;
    if (d.type == pnb::ParamType::Int) s = juce::String((int)std::lround(v));
    else if (std::abs(v) >= 100.f) s = juce::String(v, 0);
    else if (std::abs(v) >= 10.f) s = juce::String(v, 1);
    else s = juce::String(v, 2);
    if (!d.unit.empty()) s << " " << utf8(d.unit);
    return s;
}
}  // namespace

// ------------------------------------------------------------------------------------------------
ParamKnob::ParamKnob(PenombreProcessor& p, int index) : proc_(p), index_(index) {
    const auto& d = p.layout().def(index);
    slider_.owner = this;
    slider_.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    slider_.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    slider_.setRotaryParameters(juce::MathConstants<float>::pi * 1.2f, juce::MathConstants<float>::pi * 2.8f, true);
    slider_.setPopupDisplayEnabled(false, false, nullptr);
    addAndMakeVisible(slider_);
    att_ = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.state(), utf8(d.id), slider_);
    name_.setText(utf8(d.name), juce::dontSendNotification);
    name_.setJustificationType(juce::Justification::centred);
    name_.setFont(juce::Font(juce::FontOptions(12.0f)));
    name_.setColour(juce::Label::textColourId, theme::dim);
    name_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(name_);
    value_.setJustificationType(juce::Justification::centred);
    value_.setFont(juce::Font(juce::FontOptions(11.5f)));
    value_.setInterceptsMouseClicks(false, false);
    addAndMakeVisible(value_);
    slider_.onValueChange = [this] { value_.setText(formatValue(proc_.layout().def(index_), (float)slider_.getValue()), juce::dontSendNotification); };
    slider_.onValueChange();
    slider_.setTooltip(utf8(d.section + " · " + d.name) + (d.modulatable ? juce::String::fromUTF8("\nArmez un LFO puis tournez ce bouton pour le moduler.") : juce::String()));
}

void ParamKnob::resized() {
    auto r = getLocalBounds();
    name_.setBounds(r.removeFromTop(15));
    value_.setBounds(r.removeFromBottom(15));
    slider_.setBounds(r.reduced(4, 0));
}

void ParamKnob::paint(juce::Graphics&) {}

void ParamKnob::paintOverChildren(juce::Graphics& g) {
    // modulation ranges (one arc per LFO) + live modulated position
    const auto sb = slider_.getBounds().toFloat().reduced(3.f);
    const float r = std::min(sb.getWidth(), sb.getHeight()) * 0.5f + 1.5f;
    const auto c = sb.getCentre();
    const auto rp = slider_.getRotaryParameters();
    const float a0 = rp.startAngleRadians, a1 = rp.endAngleRadians;
    const float base = (float)slider_.valueToProportionOfLength(slider_.getValue());
    bool any = false;
    for (int k = 0; k < pnb::kNumLfos; ++k) {
        const float amt = proc_.getModAmount(k, index_);
        if (std::abs(amt) < 1e-4f) continue;
        any = true;
        const float lo = juce::jlimit(0.f, 1.f, base - std::abs(amt)), hi = juce::jlimit(0.f, 1.f, base + std::abs(amt));
        juce::Path arc;
        arc.addCentredArc(c.x, c.y, r + 2.5f * (float)k, r + 2.5f * (float)k, 0.f, a0 + lo * (a1 - a0), a0 + hi * (a1 - a0), true);
        g.setColour(theme::lfo[k].withAlpha(0.8f));
        g.strokePath(arc, juce::PathStrokeType(1.6f));
    }
    if (any) {
        const float m = proc_.modulatedNorm(index_);
        const float ang = a0 + m * (a1 - a0) - juce::MathConstants<float>::halfPi;
        g.setColour(theme::text);
        g.fillEllipse(c.x + std::cos(ang) * (r - 2.f) - 2.5f, c.y + std::sin(ang) * (r - 2.f) - 2.5f, 5.f, 5.f);
    }
    const int armed = proc_.armedLfo.load();
    if (armed >= 0 && proc_.layout().def(index_).modulatable) {
        g.setColour(theme::lfo[armed].withAlpha(0.35f));
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.f), 6.f, 1.2f);
    }
}

void ParamKnob::refresh() {
    const int armed = proc_.armedLfo.load();
    const bool isArmed = armed >= 0;
    float m = -1.f;
    if (proc_.isModulated(index_)) m = proc_.modulatedNorm(index_);
    if (m != lastModNorm_ || isArmed != lastArmed_) {
        lastModNorm_ = m;
        lastArmed_ = isArmed;
        repaint();
    }
}

void ParamKnob::ModSlider::mouseDown(const juce::MouseEvent& e) {
    const int armed = owner->proc_.armedLfo.load();
    if (armed >= 0 && owner->proc_.layout().def(owner->index_).modulatable) {
        dragStartAmount = owner->proc_.getModAmount(armed, owner->index_);
        return;
    }
    juce::Slider::mouseDown(e);
}
void ParamKnob::ModSlider::mouseDrag(const juce::MouseEvent& e) {
    const int armed = owner->proc_.armedLfo.load();
    if (armed >= 0 && owner->proc_.layout().def(owner->index_).modulatable) {
        const float delta = (float)(e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY()) / 150.f;
        owner->proc_.setModAmount(armed, owner->index_, juce::jlimit(-1.f, 1.f, dragStartAmount + delta));
        owner->repaint();
        return;
    }
    juce::Slider::mouseDrag(e);
}
void ParamKnob::ModSlider::mouseUp(const juce::MouseEvent& e) {
    if (owner->proc_.armedLfo.load() >= 0) return;
    juce::Slider::mouseUp(e);
}
void ParamKnob::ModSlider::mouseDoubleClick(const juce::MouseEvent& e) {
    const int armed = owner->proc_.armedLfo.load();
    if (armed >= 0) { owner->proc_.setModAmount(armed, owner->index_, 0.f); owner->repaint(); return; }
    // double click resets to default
    const auto& d = owner->proc_.layout().def(owner->index_);
    owner->proc_.setPlainValue(owner->index_, d.def);
    juce::ignoreUnused(e);
}

// ------------------------------------------------------------------------------------------------
ParamChoice::ParamChoice(PenombreProcessor& p, int index) {
    const auto& d = p.layout().def(index);
    name_.setText(utf8(d.name), juce::dontSendNotification);
    name_.setFont(juce::Font(juce::FontOptions(12.0f)));
    name_.setColour(juce::Label::textColourId, theme::dim);
    addAndMakeVisible(name_);
    for (size_t i = 0; i < d.choices.size(); ++i) box_.addItem(utf8(d.choices[i]), (int)i + 1);
    addAndMakeVisible(box_);
    att_ = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(p.state(), utf8(d.id), box_);
}
void ParamChoice::resized() {
    auto r = getLocalBounds();
    name_.setBounds(r.removeFromTop(15));
    box_.setBounds(r.reduced(0, 2).withHeight(24));
}

ParamToggle::ParamToggle(PenombreProcessor& p, int index) {
    const auto& d = p.layout().def(index);
    button_.setButtonText(utf8(d.name));
    addAndMakeVisible(button_);
    att_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(p.state(), utf8(d.id), button_);
}
void ParamToggle::resized() { button_.setBounds(getLocalBounds().withSizeKeepingCentre(getWidth() - 6, 24)); }

// ------------------------------------------------------------------------------------------------
ParamPanel::ParamPanel(PenombreProcessor& p, juce::String title, const std::vector<int>& indices, int columns)
    : proc_(p), title_(std::move(title)), columns_(columns) {
    for (int i : indices) {
        const auto& d = p.layout().def(i);
        std::unique_ptr<juce::Component> c;
        if (d.type == pnb::ParamType::Choice) c = std::make_unique<ParamChoice>(p, i);
        else if (d.type == pnb::ParamType::Bool) c = std::make_unique<ParamToggle>(p, i);
        else {
            auto k = std::make_unique<ParamKnob>(p, i);
            knobs_.push_back(k.get());
            c = std::move(k);
        }
        addAndMakeVisible(*c);
        controls_.push_back(std::move(c));
    }
}

int ParamPanel::preferredHeight(int width) const {
    // knobs flow in rows, choices/toggles in their own rows of 2-4 columns
    const int inner = width - 16;
    const int perRow = std::max(1, inner / kKnobW);
    int nk = 0, nc = 0;
    for (auto& c : controls_) {
        if (dynamic_cast<ParamKnob*>(c.get())) ++nk; else ++nc;
    }
    const int choiceCols = std::max(1, inner / 150);
    return 28 + ((nk + perRow - 1) / perRow) * kKnobH + ((nc + choiceCols - 1) / choiceCols) * (kRowH + 14) + 8;
}

void ParamPanel::resized() {
    auto r = getLocalBounds().reduced(8, 0);
    r.removeFromTop(26);
    const int inner = r.getWidth();
    const int choiceCols = std::max(1, inner / 150);
    const int cw = inner / choiceCols;
    int i = 0;
    // choices / toggles first
    int row = 0, col = 0;
    for (auto& c : controls_) {
        if (dynamic_cast<ParamKnob*>(c.get())) continue;
        c->setBounds(r.getX() + col * cw, r.getY() + row * (kRowH + 14), cw - 8, kRowH + 12);
        if (++col >= choiceCols) { col = 0; ++row; }
        ++i;
    }
    int y = r.getY() + (row + (col > 0 ? 1 : 0)) * (kRowH + 14);
    const int perRow = std::max(1, inner / kKnobW);
    const int kw = inner / perRow;
    int k = 0;
    for (auto& c : controls_) {
        if (!dynamic_cast<ParamKnob*>(c.get())) continue;
        c->setBounds(r.getX() + (k % perRow) * kw, y + (k / perRow) * kKnobH, kw, kKnobH);
        ++k;
    }
}

void ParamPanel::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(2.f);
    g.setColour(theme::panel);
    g.fillRoundedRectangle(r, 8.f);
    g.setColour(theme::line);
    g.drawRoundedRectangle(r, 8.f, 1.f);
    g.setColour(theme::accent);
    g.setFont(juce::Font(juce::FontOptions(13.5f, juce::Font::bold)));
    g.drawText(title_.toUpperCase(), getLocalBounds().reduced(12, 6).removeFromTop(16), juce::Justification::left);
}

void ParamPanel::refresh() { for (auto* k : knobs_) k->refresh(); }

void PanelStack::clear() {
    panels_.clear();
    extras_.clear();
    content_.removeAllChildren();
}
void PanelStack::add(juce::String title, const std::vector<int>& indices, int columns) {
    if (indices.empty()) return;
    auto p = std::make_unique<ParamPanel>(proc_, std::move(title), indices, columns);
    content_.addAndMakeVisible(*p);
    panels_.push_back(std::move(p));
    layoutContent();
}
void PanelStack::addComponent(std::unique_ptr<juce::Component> c, int height) {
    content_.addAndMakeVisible(*c);
    extras_.push_back({std::move(c), height});
    layoutContent();
}
void PanelStack::resized() { view_.setBounds(getLocalBounds()); layoutContent(); }
void PanelStack::layoutContent() {
    const int w = std::max(200, getWidth() - 12);
    int y = 0;
    for (auto& e : extras_) { e.first->setBounds(0, y, w, e.second); y += e.second + 6; }
    for (auto& p : panels_) {
        const int h = p->preferredHeight(w);
        p->setBounds(0, y, w, h);
        y += h + 6;
    }
    content_.setSize(w, std::max(y, 10));
}
void PanelStack::refresh() { for (auto& p : panels_) p->refresh(); }

// ------------------------------------------------------------------------------------------------
TrackRow::TrackRow(PenombreProcessor& p, int track, std::function<void(int)> onSelect)
    : proc_(p), track_(track), onSelect_(std::move(onSelect)) {
    mute_.setButtonText("M");
    addAndMakeVisible(mute_);
    muteAtt_ = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        p.state(), utf8(p.layout().def(p.seqParam(track, pnb::SeqP::Mute)).id), mute_);
    mute_.setTooltip(juce::String::fromUTF8("Muet"));
}

void TrackRow::resized() { mute_.setBounds(getWidth() - 34, getHeight() / 2 - 11, 28, 22); }

void TrackRow::mouseDown(const juce::MouseEvent&) { if (onSelect_) onSelect_(track_); }

void TrackRow::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(2.f, 2.f);
    g.setColour(selected_ ? theme::panel2.brighter(0.08f) : theme::panel);
    g.fillRoundedRectangle(r, 8.f);
    g.setColour(selected_ ? theme::accent : theme::line);
    g.drawRoundedRectangle(r, 8.f, selected_ ? 1.5f : 1.f);

    const auto& L = proc_.layout();
    const int algo = (int)proc_.plainValue(proc_.seqParam(track_, pnb::SeqP::Algo));
    const int eng = (int)proc_.plainValue(proc_.mixParam(track_, pnb::MixP::Engine));
    const bool muted = proc_.plainValue(proc_.seqParam(track_, pnb::SeqP::Mute)) > 0.5f;
    const auto& snap = proc_.trackSnap[track_];

    // pattern ring
    const float cx = 34.f, cy = r.getCentreY(), rad = 20.f;
    const int len = std::max(1, std::min(64, snap.cycleLen.load()));
    const uint64_t bits = snap.pattern.load();
    const int step = snap.step.load();
    if (bits != 0) {
        for (int s = 0; s < len; ++s) {
            const float a = juce::MathConstants<float>::twoPi * (float)s / (float)len - juce::MathConstants<float>::halfPi;
            const float px = cx + std::cos(a) * rad, py = cy + std::sin(a) * rad;
            const bool hit = (bits >> s) & 1ull;
            const float d = hit ? 4.5f : 2.5f;
            g.setColour(s == step ? theme::text : (hit ? theme::accent.withAlpha(muted ? 0.3f : 0.9f) : theme::line.brighter(0.2f)));
            g.fillEllipse(px - d / 2, py - d / 2, d, d);
        }
    } else {
        const float prog = (float)(step % len) / (float)len;
        juce::Path arc;
        arc.addCentredArc(cx, cy, rad, rad, 0.f, 0.f, juce::MathConstants<float>::twoPi * prog, true);
        g.setColour(theme::line);
        g.drawEllipse(cx - rad, cy - rad, rad * 2, rad * 2, 1.f);
        g.setColour(theme::accent.withAlpha(muted ? 0.3f : 0.9f));
        g.strokePath(arc, juce::PathStrokeType(2.f));
    }
    const float act = snap.activity.load();
    g.setColour(theme::accent.withAlpha(juce::jlimit(0.f, 1.f, act)));
    g.fillEllipse(cx - 6.f, cy - 6.f, 12.f, 12.f);

    g.setColour(muted ? theme::dim : theme::text);
    g.setFont(juce::Font(juce::FontOptions(15.f, juce::Font::bold)));
    g.drawText("T" + juce::String(track_ + 1) + "  " + utf8(L.def(proc_.mixParam(track_, pnb::MixP::Engine)).choices[(size_t)eng]),
               juce::Rectangle<int>(64, (int)r.getY() + 8, (int)r.getWidth() - 110, 18), juce::Justification::left);
    g.setColour(theme::dim);
    g.setFont(juce::Font(juce::FontOptions(12.5f)));
    g.drawText(utf8(L.def(proc_.seqParam(track_, pnb::SeqP::Algo)).choices[(size_t)algo]),
               juce::Rectangle<int>(64, (int)r.getY() + 27, (int)r.getWidth() - 110, 16), juce::Justification::left);
    // meter
    const float m = juce::jlimit(0.f, 1.f, snap.meter.load() * 1.6f);
    auto mr = juce::Rectangle<float>(64.f, r.getBottom() - 9.f, (r.getWidth() - 110.f), 3.f);
    g.setColour(theme::line);
    g.fillRoundedRectangle(mr, 1.5f);
    g.setColour(m > 0.9f ? theme::warn : theme::accent2);
    g.fillRoundedRectangle(mr.withWidth(mr.getWidth() * m), 1.5f);
}

// ------------------------------------------------------------------------------------------------
void ChordStrip::paint(juce::Graphics& g) {
    const auto names = proc_.getChordNames();
    const int cur = proc_.chordIndex.load();
    const int n = std::max(1, names.size());
    auto r = getLocalBounds().toFloat();
    const float w = r.getWidth() / (float)n;
    for (int i = 0; i < names.size(); ++i) {
        auto cell = juce::Rectangle<float>(r.getX() + w * (float)i, r.getY(), w, r.getHeight()).reduced(3.f, 2.f);
        const bool on = i == cur;
        g.setColour(on ? theme::accent.withAlpha(0.9f) : theme::panel2);
        g.fillRoundedRectangle(cell, 6.f);
        g.setColour(on ? theme::accent : theme::line);
        g.drawRoundedRectangle(cell, 6.f, 1.f);
        g.setColour(on ? theme::bg : theme::text);
        g.setFont(juce::Font(juce::FontOptions(std::min(18.f, cell.getHeight() * 0.45f), juce::Font::bold)));
        g.drawFittedText(names[i], cell.toNearestInt(), juce::Justification::centred, 1);
    }
}

void LfoScope::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(1.f);
    g.setColour(theme::bg);
    g.fillRoundedRectangle(r, 5.f);
    g.setColour(theme::line);
    g.drawHorizontalLine((int)r.getCentreY(), r.getX(), r.getRight());
    juce::Path p;
    const int n = (int)hist_.size();
    for (int i = 0; i < n; ++i) {
        const float v = hist_[(size_t)((pos_ + i) % n)];
        const float x = r.getX() + r.getWidth() * (float)i / (float)(n - 1);
        const float y = r.getCentreY() - v * r.getHeight() * 0.45f;
        if (i == 0) p.startNewSubPath(x, y); else p.lineTo(x, y);
    }
    g.setColour(theme::lfo[lfo_]);
    g.strokePath(p, juce::PathStrokeType(1.6f));
}

std::vector<std::pair<int, float>> ModDestList::current() const {
    std::vector<std::pair<int, float>> v;
    for (int i = 0; i < proc_.layout().size(); ++i) {
        const float a = proc_.getModAmount(lfo_, i);
        if (std::abs(a) > 1e-4f) v.push_back({i, a});
    }
    return v;
}

void ModDestList::paint(juce::Graphics& g) {
    auto r = getLocalBounds();
    g.setColour(theme::bg);
    g.fillRoundedRectangle(r.toFloat(), 5.f);
    const auto items = current();
    g.setFont(juce::Font(juce::FontOptions(12.f)));
    if (items.empty()) {
        g.setColour(theme::dim);
        g.drawFittedText(juce::String::fromUTF8("Armez « Assigner » puis tournez\nn'importe quel bouton."), r.reduced(6), juce::Justification::centred, 3);
        return;
    }
    int y = 4;
    for (auto& it : items) {
        const auto& d = proc_.layout().def(it.first);
        g.setColour(theme::text);
        g.drawText(utf8(d.page + " " + d.section + " · " + d.name), 8, y, getWidth() - 70, 16, juce::Justification::left);
        g.setColour(theme::lfo[lfo_]);
        g.drawText((it.second >= 0 ? "+" : "") + juce::String(it.second * 100.f, 0) + "%", getWidth() - 62, y, 44, 16, juce::Justification::right);
        g.setColour(theme::dim);
        g.drawText("x", getWidth() - 16, y, 12, 16, juce::Justification::centred);
        y += 18;
        if (y > getHeight() - 16) break;
    }
}

void ModDestList::mouseDown(const juce::MouseEvent& e) {
    if (e.x < getWidth() - 20) return;
    const auto items = current();
    const int row = (e.y - 4) / 18;
    if (row >= 0 && row < (int)items.size()) {
        proc_.setModAmount(lfo_, items[(size_t)row].first, 0.f);
        repaint();
    }
}
