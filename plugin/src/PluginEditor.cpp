#include "PluginEditor.h"

#include "Scenes.h"

namespace {
juce::String utf8(const std::string& s) { return juce::String::fromUTF8(s.c_str()); }
const char* kTabNames[] = {"Séquence", "Voix", "Mixage", "Effets", "Modulation"};
}  // namespace

PenombreEditor::LfoColumn::LfoColumn(PenombreProcessor& p, int k) : proc(p), lfo(k), scope(p, k), dests(p, k) {
    arm.setButtonText(juce::String::fromUTF8("Assigner LFO ") + juce::String(k + 1));
    arm.setClickingTogglesState(false);
    arm.onClick = [this] {
        const int cur = proc.armedLfo.load();
        proc.armedLfo.store(cur == lfo ? -1 : lfo);
    };
    arm.setTooltip(juce::String::fromUTF8("Armez puis tournez n'importe quel bouton : le glissement règle la profondeur de "
                                          "ce LFO sur ce paramètre (double-clic = retirer). Re-cliquez pour désarmer."));
    addAndMakeVisible(arm);
    addAndMakeVisible(scope);
    std::vector<int> idx;
    for (int i = 0; i < pnb::LfoP::Count; ++i) idx.push_back(p.lfoParamFirst(k) + i);
    params = std::make_unique<ParamPanel>(p, "LFO " + juce::String(k + 1), idx);
    addAndMakeVisible(*params);
    addAndMakeVisible(dests);
}
void PenombreEditor::LfoColumn::resized() {
    auto r = getLocalBounds().reduced(4);
    arm.setBounds(r.removeFromTop(30));
    r.removeFromTop(6);
    scope.setBounds(r.removeFromTop(60));
    r.removeFromTop(6);
    params->setBounds(r.removeFromTop(params->preferredHeight(r.getWidth())));
    r.removeFromTop(6);
    dests.setBounds(r);
}
void PenombreEditor::LfoColumn::paint(juce::Graphics& g) {
    const bool armed = proc.armedLfo.load() == lfo;
    arm.setToggleState(armed, juce::dontSendNotification);
    if (armed) {
        g.setColour(theme::lfo[lfo].withAlpha(0.12f));
        g.fillRoundedRectangle(getLocalBounds().toFloat(), 8.f);
    }
}

// ------------------------------------------------------------------------------------------------
PenombreEditor::PenombreEditor(PenombreProcessor& p)
    : juce::AudioProcessorEditor(p), proc_(p), chords_(p), stack_(p),
      keyboard_(p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard) {
    setLookAndFeel(&lnf_);

    title_.setText(juce::String::fromUTF8("PÉNOMBRE"), juce::dontSendNotification);
    title_.setFont(juce::Font(juce::FontOptions(26.f, juce::Font::bold)));
    title_.setColour(juce::Label::textColourId, theme::accent);
    addAndMakeVisible(title_);

    for (int i = 0; i < pnb::numScenes(); ++i) scenes_.addItem(utf8(pnb::scene(i).name), i + 1);
    scenes_.setTextWhenNothingSelected(juce::String::fromUTF8("Scènes…"));
    scenes_.onChange = [this] {
        const int s = scenes_.getSelectedId() - 1;
        if (s >= 0) {
            proc_.applyScene(s);
            scenes_.setTooltip(utf8(pnb::scene(s).description));
            lastAlgo_ = lastEngine_ = -1;
        }
    };
    addAndMakeVisible(scenes_);

    auto g = [&](int gi) { return proc_.globalParam(gi); };
    play_ = std::make_unique<ParamToggle>(p, g(pnb::GlobP::Play));
    tempo_ = std::make_unique<ParamKnob>(p, g(pnb::GlobP::Tempo));
    tonic_ = std::make_unique<ParamChoice>(p, g(pnb::GlobP::Tonic));
    scale_ = std::make_unique<ParamChoice>(p, g(pnb::GlobP::Scale));
    bpb_ = std::make_unique<ParamChoice>(p, g(pnb::GlobP::BeatsPerBar));
    quality_ = std::make_unique<ParamChoice>(p, g(pnb::GlobP::Quality));
    style_ = std::make_unique<ParamChoice>(p, g(pnb::GlobP::ProgStyle));
    bars_ = std::make_unique<ParamChoice>(p, g(pnb::GlobP::BarsPerChord));
    changes_ = std::make_unique<ParamKnob>(p, g(pnb::GlobP::Changes));
    variation_ = std::make_unique<ParamKnob>(p, g(pnb::GlobP::Variation));
    mutation_ = std::make_unique<ParamKnob>(p, g(pnb::GlobP::Mutation));
    keyChord_ = std::make_unique<ParamToggle>(p, g(pnb::GlobP::KeyChord));
    for (juce::Component* c : std::initializer_list<juce::Component*>{play_.get(), tempo_.get(), tonic_.get(), scale_.get(), bpb_.get(),
                                                      quality_.get(), style_.get(), bars_.get(), changes_.get(),
                                                      variation_.get(), mutation_.get(), keyChord_.get()})
        addAndMakeVisible(c);
    addAndMakeVisible(chords_);

    for (int t = 0; t < pnb::kNumTracks; ++t) {
        rows_.push_back(std::make_unique<TrackRow>(p, t, [this](int tr) { selectTrack(tr); }));
        addAndMakeVisible(*rows_.back());
    }
    for (int i = 0; i < NumTabs; ++i) {
        tabButtons_[i].setButtonText(juce::String::fromUTF8(kTabNames[i]));
        tabButtons_[i].setRadioGroupId(1001);
        tabButtons_[i].setClickingTogglesState(true);
        tabButtons_[i].onClick = [this, i] { showTab(i); };
        addAndMakeVisible(tabButtons_[i]);
    }
    addAndMakeVisible(stack_);
    keyboard_.setColour(juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour(0xffd8d0c4));
    keyboard_.setColour(juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour(0xff1b191e));
    keyboard_.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, theme::accent.withAlpha(0.6f));
    keyboard_.setLowestVisibleKey(36);
    addAndMakeVisible(keyboard_);

    selected_ = proc_.selectedTrack.load();
    rows_[(size_t)selected_]->setSelected(true);
    tabButtons_[TabSeq].setToggleState(true, juce::dontSendNotification);

    setResizable(true, true);
    setResizeLimits(1100, 720, 2400, 1600);
    setSize(1360, 880);
    rebuild();
    startTimerHz(30);
}

PenombreEditor::~PenombreEditor() {
    stopTimer();
    proc_.armedLfo.store(-1);
    setLookAndFeel(nullptr);
}

std::vector<int> PenombreEditor::range(int first, int count) const {
    std::vector<int> v;
    for (int i = 0; i < count; ++i) v.push_back(first + i);
    return v;
}

std::vector<std::pair<juce::String, std::vector<int>>> PenombreEditor::groupBySection(int first, int count) const {
    std::vector<std::pair<juce::String, std::vector<int>>> groups;
    for (int i = first; i < first + count; ++i) {
        const juce::String sec = utf8(proc_.layout().def(i).section);
        if (groups.empty() || groups.back().first != sec) groups.push_back({sec, {}});
        groups.back().second.push_back(i);
    }
    return groups;
}

void PenombreEditor::selectTrack(int t) {
    selected_ = t;
    proc_.selectedTrack.store(t);
    for (int i = 0; i < (int)rows_.size(); ++i) rows_[(size_t)i]->setSelected(i == t);
    rebuild();
}

void PenombreEditor::showTab(int tab) {
    tab_ = tab;
    rebuild();
}

void PenombreEditor::rebuild() {
    stack_.clear();
    lfoCols_.clear();
    const int t = selected_;
    lastAlgo_ = (int)proc_.plainValue(proc_.seqParam(t, pnb::SeqP::Algo));
    lastEngine_ = (int)proc_.plainValue(proc_.mixParam(t, pnb::MixP::Engine));
    const juce::String tn = "T" + juce::String(t + 1) + " · ";
    switch (tab_) {
        case TabSeq: {
            stack_.add(tn + juce::String::fromUTF8("Séquence"), range(proc_.seqParam(t, 0), pnb::SeqP::Steps));
            static const int first[4] = {pnb::SeqP::Steps, pnb::SeqP::GFigure, pnb::SeqP::FOstinato, pnb::SeqP::BSource};
            static const int last[4] = {pnb::SeqP::GFigure, pnb::SeqP::FOstinato, pnb::SeqP::BSource, pnb::SeqP::Count};
            static const char* names[4] = {"Euclide (T1)", "Glass — processus", "Frahm — ostinato", "Basse suiveuse"};
            const int a = juce::jlimit(0, 3, lastAlgo_);
            stack_.add(tn + juce::String::fromUTF8(names[a]), range(proc_.seqParam(t, first[a]), last[a] - first[a]));
        } break;
        case TabVoice: {
            stack_.add(tn + "Moteur", {proc_.mixParam(t, pnb::MixP::Engine)});
            const int e = juce::jlimit(0, pnb::kNumEngineTypes - 1, lastEngine_);
            const int f = proc_.engineParamFirst(t, e);
            const int cnt = (e + 1 < pnb::kNumEngineTypes ? proc_.engineParamFirst(t, e + 1) : proc_.lfoParamFirst(0)) - f;
            // engine params end where the next engine starts (or the next track / fx)
            int n = cnt;
            if (e + 1 >= pnb::kNumEngineTypes) {
                n = 0;
                while (f + n < proc_.layout().size() && proc_.layout().def(f + n).page == proc_.layout().def(f).page) ++n;
            }
            for (auto& grp : groupBySection(f, n)) stack_.add(tn + grp.first, grp.second);
        } break;
        case TabMix: {
            stack_.add(tn + "Mixage", range(proc_.mixParam(t, 1), pnb::MixP::Count - 1));
            // bass extraction
            struct Extract : juce::Component {
                Extract(PenombreProcessor& p, int src) : proc(p), source(src) {
                    label.setText(juce::String::fromUTF8("Extraire une basse algorithmique de T") + juce::String(src + 1) +
                                      juce::String::fromUTF8(" vers la piste :"), juce::dontSendNotification);
                    addAndMakeVisible(label);
                    for (int i = 0; i < pnb::kNumTracks; ++i)
                        if (i != src) target.addItem("T" + juce::String(i + 1), i + 1);
                    target.setSelectedId(src == 3 ? 5 : 4, juce::dontSendNotification);
                    addAndMakeVisible(target);
                    go.setButtonText(juce::String::fromUTF8("Extraire la basse"));
                    go.onClick = [this] { proc.extractBass(source, target.getSelectedId() - 1); };
                    addAndMakeVisible(go);
                }
                void resized() override {
                    auto r = getLocalBounds().reduced(10, 8);
                    label.setBounds(r.removeFromLeft(330));
                    target.setBounds(r.removeFromLeft(80).withHeight(26));
                    r.removeFromLeft(10);
                    go.setBounds(r.removeFromLeft(170).withHeight(26));
                }
                void paint(juce::Graphics& g) override {
                    g.setColour(theme::panel);
                    g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(2.f), 8.f);
                    g.setColour(theme::line);
                    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(2.f), 8.f, 1.f);
                }
                PenombreProcessor& proc;
                int source;
                juce::Label label;
                juce::ComboBox target;
                juce::TextButton go;
            };
            stack_.addComponent(std::make_unique<Extract>(proc_, t), 46);
            stack_.add(juce::String::fromUTF8("Retours d'effets"),
                       {proc_.globalParam(pnb::GlobP::EchoReturn), proc_.globalParam(pnb::GlobP::ReverbReturn),
                        proc_.globalParam(pnb::GlobP::EchoToReverb)});
        } break;
        case TabFx: {
            int f = -1, n = 0;
            for (int i = 0; i < proc_.layout().size(); ++i)
                if (proc_.layout().def(i).page == "FX") { if (f < 0) f = i; ++n; }
            if (f >= 0) for (auto& grp : groupBySection(f, n)) stack_.add(grp.first, grp.second);
        } break;
        case TabMod: {
            struct ModPage : juce::Component {
                std::vector<std::unique_ptr<LfoColumn>> cols;
                void resized() override {
                    const int w = getWidth() / (int)std::max<size_t>(1, cols.size());
                    for (size_t i = 0; i < cols.size(); ++i) cols[i]->setBounds((int)i * w, 0, w - 6, getHeight());
                }
            };
            auto page = std::make_unique<ModPage>();
            for (int k = 0; k < pnb::kNumLfos; ++k) {
                page->cols.push_back(std::make_unique<LfoColumn>(proc_, k));
                lfoCols_.push_back(page->cols.back().get());
                page->addAndMakeVisible(*page->cols.back());
            }
            stack_.addComponent(std::move(page), std::max(520, stack_.getHeight() - 8));
        } break;
        default: break;
    }
    stack_.resized();
}

void PenombreEditor::paint(juce::Graphics& g) {
    g.fillAll(theme::bg);
    auto r = getLocalBounds();
    g.setColour(theme::panel);
    g.fillRect(r.removeFromTop(150));
    g.setColour(theme::line);
    g.drawHorizontalLine(150, 0.f, (float)getWidth());
    g.setColour(theme::dim);
    g.setFont(juce::Font(juce::FontOptions(11.f)));
    g.drawText(juce::String::fromUTF8("séquenceur algorithmique · voix organiques"), 22, 44, 300, 14, juce::Justification::left);
    // master meter
    const float m = juce::jlimit(0.f, 1.f, proc_.masterMeter.load());
    auto mr = juce::Rectangle<float>((float)getWidth() - 30.f, 14.f, 8.f, 120.f);
    g.setColour(theme::line);
    g.fillRoundedRectangle(mr, 3.f);
    g.setColour(m > 0.97f ? theme::warn : theme::accent2);
    g.fillRoundedRectangle(mr.withTop(mr.getBottom() - mr.getHeight() * m), 3.f);
}

void PenombreEditor::resized() {
    auto r = getLocalBounds();
    auto header = r.removeFromTop(150).reduced(16, 10);
    // row 1: title, scenes, transport, tonality, quality
    auto row1 = header.removeFromTop(70);
    title_.setBounds(row1.removeFromLeft(200).withHeight(36));
    scenes_.setBounds(row1.removeFromLeft(210).withSizeKeepingCentre(200, 28));
    row1.removeFromLeft(8);
    play_->setBounds(row1.removeFromLeft(90).withSizeKeepingCentre(84, 30));
    tempo_->setBounds(row1.removeFromLeft(74));
    tonic_->setBounds(row1.removeFromLeft(90).withSizeKeepingCentre(84, 44));
    scale_->setBounds(row1.removeFromLeft(130).withSizeKeepingCentre(124, 44));
    bpb_->setBounds(row1.removeFromLeft(80).withSizeKeepingCentre(74, 44));
    quality_->setBounds(row1.removeFromLeft(90).withSizeKeepingCentre(84, 44));
    keyChord_->setBounds(row1.removeFromLeft(140).withSizeKeepingCentre(130, 30));
    // row 2: progression
    auto row2 = header;
    style_->setBounds(row2.removeFromLeft(150).withSizeKeepingCentre(140, 44));
    bars_->setBounds(row2.removeFromLeft(100).withSizeKeepingCentre(92, 44));
    changes_->setBounds(row2.removeFromLeft(74).withTrimmedTop(-8));
    variation_->setBounds(row2.removeFromLeft(74).withTrimmedTop(-8));
    mutation_->setBounds(row2.removeFromLeft(74).withTrimmedTop(-8));
    row2.removeFromLeft(12);
    chords_.setBounds(row2.withTrimmedRight(30).reduced(0, 6));

    auto kb = r.removeFromBottom(64);
    keyboard_.setBounds(kb.reduced(8, 4));
    auto left = r.removeFromLeft(270).reduced(8, 8);
    const int rh = std::min(78, left.getHeight() / pnb::kNumTracks);
    for (auto& row : rows_) row->setBounds(left.removeFromTop(rh));
    auto main = r.reduced(4, 8);
    auto tabs = main.removeFromTop(32);
    const int tw = tabs.getWidth() / NumTabs;
    for (int i = 0; i < NumTabs; ++i) tabButtons_[i].setBounds(tabs.removeFromLeft(tw).reduced(3, 0));
    main.removeFromTop(6);
    stack_.setBounds(main);
    if (tab_ == TabMod) rebuild();
}

void PenombreEditor::timerCallback() {
    for (auto& row : rows_) row->repaint();
    chords_.repaint();
    stack_.refresh();
    tempo_->refresh(); changes_->refresh(); variation_->refresh(); mutation_->refresh();
    for (auto* c : lfoCols_) {
        c->scope.push(proc_.lfoValues[c->lfo].load());
        c->dests.repaint();
        c->repaint();
    }
    // rebuild the page if the selected track's algorithm or engine changed
    const int algo = (int)proc_.plainValue(proc_.seqParam(selected_, pnb::SeqP::Algo));
    const int eng = (int)proc_.plainValue(proc_.mixParam(selected_, pnb::MixP::Engine));
    if ((tab_ == TabSeq && algo != lastAlgo_) || (tab_ == TabVoice && eng != lastEngine_)) rebuild();
    repaint(getWidth() - 34, 10, 20, 130);
}
