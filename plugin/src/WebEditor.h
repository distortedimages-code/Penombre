// Penombre — plugin editor showing the web interface (web/: index.html, app.js, style.css, assets/) in a
// WebView, wired to the engine by the message protocol of docs/UI_BRIDGE.md. Built when JUCE_WEB_BROWSER is
// enabled; otherwise the native PenombreEditor is used.
#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>

#include "PluginProcessor.h"
#include "Updater.h"

#if JUCE_WEB_BROWSER

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class WebEditor : public juce::AudioProcessorEditor, private juce::Timer, private juce::ChangeListener {
public:
    explicit WebEditor(PenombreProcessor&);
    ~WebEditor() override;

    /// False where the page could not be shown (Windows without the WebView2 runtime, Linux without an X
    /// display or WebKitGTK): the caller then falls back to PenombreEditor.
    static bool isSupported();

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    struct Browser : juce::WebBrowserComponent {
        using juce::WebBrowserComponent::WebBrowserComponent;
        bool pageAboutToLoad(const juce::String& url) override;
    };
    static juce::WebBrowserComponent::Options platformOptions();
    juce::WebBrowserComponent::Options browserOptions();
    static std::optional<juce::WebBrowserComponent::Resource> getResource(const juce::String& url);

    void timerCallback() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override { if (ready_) sendUpdate(); }
    void sendUpdate();
    void onMessage(const juce::var& msg);
    void send(const juce::var& msg);
    void setParam(const juce::var& index, const juce::var& value);
    void setGesture(int index, bool on);
    void releaseHeldNotes();
    void sendLayout();
    void sendState();
    void sendParamChanges();
    void sendFrame();
    void sendTuning();
    void openTuningFiles();
    float watchedValue(size_t k) const;

    PenombreProcessor& proc_;
    const int numParams_;
    std::vector<float> known_;              // normalised value of each parameter as the page knows it
    std::vector<uint8_t> gesture_;          // change gestures opened by the page
    std::vector<int> watch_;                // `watch` list, in the page's order
    std::vector<std::pair<int, float>> held_;  // notes held on the page keyboard (track, note)
    std::array<float, pnb::Engine::kUiFrameSize> frame_{};
    uint32_t frameSerial_ = 0, stateSerial_ = 0, previewSerial_ = 0;
    std::array<float, pnb::Engine::kPreviewSize> preview_{};
    std::string chords_;                    // last chord list sent
    uint32_t tuningSerial_ = 0;             // tuning the page knows (PenombreProcessor::tuningSerial)
    std::unique_ptr<juce::FileChooser> chooser_;
    juce::SharedResourcePointer<pnb::UpdateService> updates_;  // one per process, shared by every instance
    bool ready_ = false;                    // the page said hello
    Browser browser_;                       // last: its options capture `this`

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WebEditor)
};

#endif
