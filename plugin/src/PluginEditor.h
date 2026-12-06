// Penombre — plugin editor.
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include "PluginProcessor.h"
#include "Theme.h"
#include "Widgets.h"

class PenombreEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit PenombreEditor(PenombreProcessor&);
    ~PenombreEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    enum Tab { TabSeq = 0, TabVoice, TabMix, TabFx, TabMod, NumTabs };
    void timerCallback() override;
    void selectTrack(int t);
    void showTab(int tab);
    void rebuild();
    std::vector<int> range(int first, int count) const;
    std::vector<std::pair<juce::String, std::vector<int>>> groupBySection(int first, int count) const;

    PenombreProcessor& proc_;
    PenombreLookAndFeel lnf_;
    juce::TooltipWindow tooltips_{this, 700};

    // header
    juce::Label title_;
    juce::ComboBox scenes_;
    std::vector<std::unique_ptr<juce::Component>> headerControls_;
    std::unique_ptr<ParamToggle> play_;
    std::unique_ptr<ParamKnob> tempo_, changes_, variation_, mutation_;
    std::unique_ptr<ParamChoice> tonic_, scale_, bpb_, quality_, style_, bars_;
    std::unique_ptr<ParamToggle> keyChord_;
    ChordStrip chords_;

    // tracks
    std::vector<std::unique_ptr<TrackRow>> rows_;
    int selected_ = 0;

    // tabs
    juce::TextButton tabButtons_[NumTabs];
    int tab_ = TabSeq;
    PanelStack stack_;
    int lastAlgo_ = -1, lastEngine_ = -1;

    // modulation page
    struct LfoColumn : juce::Component {
        LfoColumn(PenombreProcessor& p, int k);
        void resized() override;
        void paint(juce::Graphics&) override;
        PenombreProcessor& proc;
        int lfo;
        juce::TextButton arm;
        LfoScope scope;
        std::unique_ptr<ParamPanel> params;
        ModDestList dests;
    };
    std::vector<LfoColumn*> lfoCols_;

    juce::MidiKeyboardComponent keyboard_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PenombreEditor)
};
