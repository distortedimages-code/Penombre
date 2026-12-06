// Penombre — editor widgets: parameter controls (with S-4 style modulation editing), panels, track rows,
// chord strip, LFO scope.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

#include "PluginProcessor.h"
#include "Theme.h"

/// Rotary knob bound to one parameter. When an LFO is armed, dragging sets that LFO's depth instead.
class ParamKnob : public juce::Component {
public:
    ParamKnob(PenombreProcessor& p, int index);
    void resized() override;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void refresh();  // called by the editor timer (modulation ring)
    int index() const { return index_; }

private:
    struct ModSlider : juce::Slider {
        ParamKnob* owner = nullptr;
        float dragStartAmount = 0.f;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent&) override;
        void mouseUp(const juce::MouseEvent&) override;
        void mouseDoubleClick(const juce::MouseEvent&) override;
    };
    PenombreProcessor& proc_;
    int index_;
    ModSlider slider_;
    juce::Label name_, value_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att_;
    float lastModNorm_ = -1.f;
    bool lastArmed_ = false;
};

class ParamChoice : public juce::Component {
public:
    ParamChoice(PenombreProcessor& p, int index);
    void resized() override;

private:
    juce::Label name_;
    juce::ComboBox box_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> att_;
};

class ParamToggle : public juce::Component {
public:
    ParamToggle(PenombreProcessor& p, int index);
    void resized() override;

private:
    juce::ToggleButton button_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att_;
};

/// A titled group of parameter controls laid out on a flowing grid.
class ParamPanel : public juce::Component {
public:
    ParamPanel(PenombreProcessor& p, juce::String title, const std::vector<int>& indices, int columns = 0);
    void resized() override;
    void paint(juce::Graphics&) override;
    void refresh();
    /// height needed for a given width
    int preferredHeight(int width) const;

private:
    PenombreProcessor& proc_;
    juce::String title_;
    std::vector<std::unique_ptr<juce::Component>> controls_;
    std::vector<ParamKnob*> knobs_;
    int columns_;
};

/// Vertical stack of ParamPanels inside a viewport.
class PanelStack : public juce::Component {
public:
    explicit PanelStack(PenombreProcessor& p) : proc_(p) { addAndMakeVisible(view_); view_.setViewedComponent(&content_, false); view_.setScrollBarsShown(true, false); }
    void clear();
    void add(juce::String title, const std::vector<int>& indices, int columns = 0);
    void addComponent(std::unique_ptr<juce::Component> c, int height);
    void resized() override;
    void refresh();

private:
    PenombreProcessor& proc_;
    juce::Viewport view_;
    juce::Component content_;
    std::vector<std::unique_ptr<ParamPanel>> panels_;
    std::vector<std::pair<std::unique_ptr<juce::Component>, int>> extras_;
    void layoutContent();
};

/// Track list entry: number, engine & algorithm, pattern ring, activity, meter, mute.
class TrackRow : public juce::Component {
public:
    TrackRow(PenombreProcessor& p, int track, std::function<void(int)> onSelect);
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void setSelected(bool s) { selected_ = s; repaint(); }

private:
    PenombreProcessor& proc_;
    int track_;
    bool selected_ = false;
    std::function<void(int)> onSelect_;
    juce::ToggleButton mute_;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteAtt_;
};

class ChordStrip : public juce::Component {
public:
    explicit ChordStrip(PenombreProcessor& p) : proc_(p) {}
    void paint(juce::Graphics&) override;

private:
    PenombreProcessor& proc_;
};

class LfoScope : public juce::Component {
public:
    LfoScope(PenombreProcessor& p, int lfo) : proc_(p), lfo_(lfo) { hist_.assign(120, 0.f); }
    void paint(juce::Graphics&) override;
    void push(float v) { hist_[(size_t)(pos_++ % (int)hist_.size())] = v; repaint(); }

private:
    PenombreProcessor& proc_;
    int lfo_;
    std::vector<float> hist_;
    int pos_ = 0;
};

/// List of an LFO's destinations with their depth.
class ModDestList : public juce::Component {
public:
    ModDestList(PenombreProcessor& p, int lfo) : proc_(p), lfo_(lfo) {}
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;

private:
    PenombreProcessor& proc_;
    int lfo_;
    std::vector<std::pair<int, float>> current() const;
};
