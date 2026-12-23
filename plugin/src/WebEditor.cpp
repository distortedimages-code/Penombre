// Penombre — plugin editor showing the web interface in a WebView (protocol: docs/UI_BRIDGE.md).
#include "WebEditor.h"

#if JUCE_WEB_BROWSER

#include <cmath>
#include <iterator>

#if JUCE_LINUX || JUCE_BSD
 #include <dlfcn.h>
 #include <cstdlib>
#endif

#include "PenombreWebUi.h"       // juce_add_binary_data of web/ (plugin/CMakeLists.txt)
#include "PenombreWebUiPaths.h"  // served path of each embedded file, same order
#include "UiJson.h"

static_assert(std::size(PenombreWebUi::servedPaths) == (size_t)PenombreWebUi::namedResourceListSize,
              "PenombreWebUiPaths.h must list the files of PenombreWebUi in the same order");

namespace {
constexpr int kDesignW = 1360, kDesignH = 860;  // web/style.css design size; the page scales to the window
const juce::Identifier kEvent{"pnb"};
const juce::Colour kBackground{0xff0b0b0c};      // html, body background in web/style.css

const char* mimeType(const juce::String& path) {
    static const std::pair<const char*, const char*> kTypes[] = {
        {"html", "text/html; charset=utf-8"}, {"htm", "text/html; charset=utf-8"},
        {"js", "text/javascript; charset=utf-8"}, {"mjs", "text/javascript; charset=utf-8"},
        {"css", "text/css; charset=utf-8"}, {"json", "application/json; charset=utf-8"},
        {"map", "application/json; charset=utf-8"}, {"txt", "text/plain; charset=utf-8"},
        {"svg", "image/svg+xml"}, {"png", "image/png"}, {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"},
        {"gif", "image/gif"}, {"webp", "image/webp"}, {"ico", "image/x-icon"},
        {"woff2", "font/woff2"}, {"woff", "font/woff"}, {"ttf", "font/ttf"}, {"otf", "font/otf"},
        {"wasm", "application/wasm"}};
    const juce::String ext = path.fromLastOccurrenceOf(".", false, false).toLowerCase();
    for (const auto& t : kTypes)
        if (ext == t.first) return t.second;
    return "application/octet-stream";
}

bool toNumber(const juce::var& v, double& out) {
    if (!(v.isInt() || v.isInt64() || v.isDouble() || v.isBool())) return false;
    out = (double)v;
    return std::isfinite(out);
}

int toInt(const juce::var& v, int fallback = -1) {
    double d = 0.0;
    return toNumber(v, d) && std::abs(d) < 1e9 ? (int)d : fallback;
}

/// Display data only: rounding keeps the JSON of a frame short (JUCE writes up to 15 decimals).
juce::var quantise(float v) { return std::round((double)v * 1e4) / 1e4; }

juce::var message(const char* type) {
    auto* o = new juce::DynamicObject();
    o->setProperty("type", type);
    return juce::var(o);
}

juce::var pair(int i, double v) { return juce::Array<juce::var>{juce::var(i), juce::var(v)}; }
}  // namespace

// ------------------------------------------------------------------------------------------------
WebEditor::WebEditor(PenombreProcessor& p)
    : juce::AudioProcessorEditor(p),
      proc_(p),
      numParams_(p.layout().size()),
      known_((size_t)numParams_, 0.f),
      gesture_((size_t)numParams_, 0),
      browser_(browserOptions()) {
    proc_.addUiFrameConsumer();
    addAndMakeVisible(browser_);
    // by name, not the bare root: WebKitGTK derives the MIME type of a custom-scheme response from the URL
    // path, and without "text/html" it ignores <meta charset> and decodes the page as windows-1252
    browser_.goToURL(juce::WebBrowserComponent::getResourceProviderRoot() + "index.html");

    setResizable(true, true);
    setResizeLimits(kDesignW * 3 / 4, kDesignH * 3 / 4, kDesignW * 2, kDesignH * 2);
    getConstrainer()->setFixedAspectRatio((double)kDesignW / (double)kDesignH);
    setSize(kDesignW, kDesignH);
    updates_->addChangeListener(this);
    startTimerHz(30);
}

WebEditor::~WebEditor() {
    updates_->removeChangeListener(this);
    stopTimer();
    for (int i = 0; i < numParams_; ++i) setGesture(i, false);
    releaseHeldNotes();
    proc_.setUiWatch({});
    proc_.removeUiFrameConsumer();
}

bool WebEditor::isSupported() {
#if JUCE_WINDOWS
    // without the WebView2 runtime JUCE would silently fall back to Internet Explorer
    static const bool webView2 = juce::WebBrowserComponent::areOptionsSupported(platformOptions());
    return webView2;
#elif JUCE_LINUX || JUCE_BSD
    // The page runs in a WebKitGTK child process. Without an X display (e.g. the LV2 helper that writes
    // ui.ttl at build time) the child exits at once and the next write to its pipe raises SIGPIPE; without
    // the WebKitGTK library JUCE shows an empty white view. Same libraries and flags as JUCE's own loader.
    const char* display = std::getenv("DISPLAY");
    if (display == nullptr || *display == 0) return false;
    static const bool webkit = [] {
        for (const char* lib : {"libwebkit2gtk-4.1.so.0", "libwebkit2gtk-4.0.so.37"})
            if (void* h = dlopen(lib, RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE)) { dlclose(h); return true; }
        return false;
    }();
    return webkit;
#else
    return true;
#endif
}

juce::WebBrowserComponent::Options WebEditor::platformOptions() {
    auto options = juce::WebBrowserComponent::Options{}.withKeepPageLoadedWhenBrowserIsHidden();
#if JUCE_WINDOWS
    using Options = juce::WebBrowserComponent::Options;
    // hosts often run from read-only folders: WebView2 needs a writable user data folder
    const auto dataFolder = juce::File::getSpecialLocation(juce::File::windowsLocalAppData)
                                .getChildFile("Penombre")
                                .getChildFile("WebView2");
    options = options.withBackend(Options::Backend::webview2)
                  .withWinWebView2Options(Options::WinWebView2{}
                                              .withUserDataFolder(dataFolder)
                                              .withBackgroundColour(kBackground)
                                              .withStatusBarDisabled());
#endif
    return options;
}

juce::WebBrowserComponent::Options WebEditor::browserOptions() {
    return platformOptions()
        .withNativeIntegrationEnabled()
        .withEventListener(kEvent, [this](const juce::var& msg) { onMessage(msg); })
        .withResourceProvider([](const juce::String& url) { return getResource(url); });
}

bool WebEditor::Browser::pageAboutToLoad(const juce::String& url) {
    const juce::String root = getResourceProviderRoot();
    if (url.startsWith(root.dropLastCharacters(1)) || url == "about:blank" || url.startsWith("data:")) return true;
    // links leaving the interface open in the system browser
    if (url.startsWithIgnoreCase("https://") || url.startsWithIgnoreCase("http://")) juce::URL(url).launchInDefaultBrowser();
    return false;
}

std::optional<juce::WebBrowserComponent::Resource> WebEditor::getResource(const juce::String& url) {
    juce::String path = url.upToFirstOccurrenceOf("?", false, false).upToFirstOccurrenceOf("#", false, false);
    path = juce::URL::removeEscapeChars(path).trimCharactersAtStart("/");
    if (path.isEmpty()) path = "index.html";
    for (int i = 0; i < PenombreWebUi::namedResourceListSize; ++i) {
        if (path != juce::String::fromUTF8(PenombreWebUi::servedPaths[i])) continue;
        int size = 0;
        const char* data = PenombreWebUi::getNamedResource(PenombreWebUi::namedResourceList[i], size);
        if (data == nullptr) return std::nullopt;
        const auto* bytes = reinterpret_cast<const std::byte*>(data);
        return juce::WebBrowserComponent::Resource{std::vector<std::byte>(bytes, bytes + size), mimeType(path)};
    }
    return std::nullopt;
}

void WebEditor::paint(juce::Graphics& g) { g.fillAll(kBackground); }

void WebEditor::resized() { browser_.setBounds(getLocalBounds()); }

// ------------------------------------------------------------------------------------------------
// interface -> engine (message thread)
void WebEditor::onMessage(const juce::var& m) {
    const juce::String type = m["type"].toString();
    if (type == "param") {
        setParam(m["i"], m["v"]);
    } else if (type == "params") {
        if (const auto* list = m["list"].getArray())
            for (const auto& e : *list) setParam(e[0], e[1]);
    } else if (type == "gesture") {
        setGesture(toInt(m["i"]), (bool)m["on"]);
    } else if (type == "noteOn" || type == "noteOff") {
        const int t = toInt(m["t"]);
        double n = 0.0, v = 0.8;
        if (t < 0 || t >= pnb::kNumTracks || !toNumber(m["n"], n) || n < 0.0 || n > 127.0) return;
        const float note = (float)n;
        if (type == "noteOn") {
            toNumber(m["v"], v);
            proc_.queueLiveNote(t, note, juce::jlimit(0.f, 1.f, (float)v), true);
            held_.push_back({t, note});
        } else {
            proc_.queueLiveNote(t, note, 0.f, false);
            for (auto it = held_.begin(); it != held_.end(); ++it)
                if (it->first == t && juce::exactlyEqual(it->second, note)) { held_.erase(it); break; }
        }
    } else if (type == "expr") {
        const int t = toInt(m["t"]);
        double n = 0.0, pr = 0.0, tm = 0.5, b = 0.0;
        if (t < 0 || t >= pnb::kNumTracks || !toNumber(m["n"], n)) return;
        toNumber(m["p"], pr); toNumber(m["tm"], tm); toNumber(m["b"], b);
        proc_.queueExpression(t, (float)n, juce::jlimit(0.f, 1.f, (float)pr), juce::jlimit(0.f, 1.f, (float)tm), juce::jlimit(-48.f, 48.f, (float)b));
    } else if (type == "bow") {
        const int t = toInt(m["t"]);
        double sp = 0.0, pos = 0.5, pr = 0.5;
        if (t < 0 || t >= pnb::kNumTracks) return;
        toNumber(m["speed"], sp); toNumber(m["pos"], pos); toNumber(m["pressure"], pr);
        proc_.queueGesture(t, (bool)m["active"], juce::jlimit(0.f, 1.f, (float)sp), juce::jlimit(0.f, 1.f, (float)pos), juce::jlimit(0.f, 1.f, (float)pr));
    } else if (type == "drone") {
        const int t = toInt(m["t"]);
        if (t >= 0 && t < pnb::kNumTracks) proc_.queueDrone(t, (bool)m["on"]);
    } else if (type == "allOff") {
        held_.clear();
        proc_.queueAllNotesOff();
    } else if (type == "mod") {
        double amount = 0.0;
        if (toNumber(m["amt"], amount)) proc_.setModAmount(toInt(m["lfo"]), toInt(m["i"]), (float)amount);
    } else if (type == "clearMods") {
        proc_.clearModulation();
    } else if (type == "watch") {
        watch_.clear();
        if (const auto* list = m["list"].getArray())
            for (const auto& e : *list) {
                const int i = toInt(e);
                watch_.push_back(i >= 0 && i < numParams_ ? i : -1);  // keeps the page's order
            }
        proc_.setUiWatch(watch_);
    } else if (type == "view") {
        const int t = toInt(m["track"]);
        if (t >= 0 && t < pnb::kNumTracks) proc_.selectedTrack.store(t);  // host MIDI plays the viewed track
        proc_.scopeTrack.store(t >= 0 && t < pnb::kNumTracks ? t : -1);
    } else if (type == "preview") {
        const int t = toInt(m["track"]);
        proc_.previewTrack.store(t >= 0 && t <= pnb::kNumTracks ? t : -1);
    } else if (type == "bass") {
        auto reply = message("bass");
        reply.getDynamicObject()->setProperty(
            "json", juce::String::fromUTF8(proc_.bassChangesJson(toInt(m["src"]), toInt(m["dst"])).c_str()));
        send(reply);
    } else if (type == "tuningImport") {  // Scala text read by the page (file input, drag and drop)
        proc_.importScala(m["scl"].toString(), m["kbm"].toString(), m["name"].toString());
        sendTuning();
    } else if (type == "tuningOpen") {  // native file chooser (.scl, optional .kbm)
        openTuningFiles();
    } else if (type == "tuningClear") {
        proc_.clearImportedTuning();
        sendTuning();
    } else if (type == "midiResync") {
        proc_.requestMidiResync();
    } else if (type == "uiState") {  // the factory preset of each track, kept with the session
        if (m["presets"].isArray()) proc_.setUiPresets(juce::JSON::toString(m["presets"], true));
    } else if (type == "update") {  // About / update menu of the page
        const juce::String action = m["action"].toString();
        if (action == "check") updates_->check();
        else if (action == "install") updates_->install();
        else if (action == "skip") updates_->skip();
        else if (action == "auto") updates_->setAuto((bool)m["on"]);
        sendUpdate();
    } else if (type == "openUrl") {  // links of the About menu: only https pages of the project
        const juce::String url = m["url"].toString();
        if (url.startsWith("https://github.com/" + juce::String(pnb::UpdateService::kRepo)) || url.startsWith(pnb::UpdateService::kSite))
            juce::URL(url).launchInDefaultBrowser();
    } else if (type == "hello") {
        // first load or reload of the page: nothing from a previous page survives
        releaseHeldNotes();
        for (int i = 0; i < numParams_; ++i) setGesture(i, false);
        chords_.clear();
        previewSerial_ = 0;
        ready_ = true;
        sendLayout();
        sendState();
        sendTuning();
        sendUpdate();
        updates_->checkIfDue();
    }
}

void WebEditor::sendUpdate() {
    auto msg = message("update");
    msg.getDynamicObject()->setProperty("info", updates_->toVar());
    send(msg);
}

void WebEditor::openTuningFiles() {
    chooser_ = std::make_unique<juce::FileChooser>("Scala (.scl, .kbm)", juce::File(), "*.scl;*.kbm");
    const int flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles |
                      juce::FileBrowserComponent::canSelectMultipleItems;
    juce::Component::SafePointer<WebEditor> self(this);
    chooser_->launchAsync(flags, [self](const juce::FileChooser& fc) {
        if (self == nullptr) return;
        juce::String scl, kbm, name;
        for (const auto& f : fc.getResults()) {
            if (f.getSize() > (1 << 20)) continue;  // not a scale
            if (f.hasFileExtension("kbm")) kbm = f.loadFileAsString();
            else { scl = f.loadFileAsString(); name = f.getFileName(); }
        }
        if (scl.isNotEmpty()) self->proc_.importScala(scl, kbm, name);
        self->sendTuning();
    });
}

void WebEditor::sendTuning() {
    tuningSerial_ = proc_.tuningSerial();
    auto msg = message("tuning");
    msg.getDynamicObject()->setProperty("json", juce::String::fromUTF8(proc_.tuningJson().c_str()));
    send(msg);
}

void WebEditor::setParam(const juce::var& index, const juce::var& value) {
    const int i = toInt(index);
    double v = 0.0;
    if (i < 0 || i >= numParams_ || !toNumber(value, v)) return;
    auto* p = proc_.param(i);
    if (p == nullptr) return;
    const float norm = juce::jlimit(0.f, 1.f, (float)v);
    if (!juce::exactlyEqual(norm, p->getValue())) p->setValueNotifyingHost(norm);
    known_[(size_t)i] = p->getValue();  // the page already shows it: no echo in the next `params`
}

void WebEditor::setGesture(int i, bool on) {
    if (i < 0 || i >= numParams_ || (gesture_[(size_t)i] != 0) == on) return;
    auto* p = proc_.param(i);
    if (p == nullptr) return;
    gesture_[(size_t)i] = on ? 1 : 0;
    if (on) p->beginChangeGesture();
    else p->endChangeGesture();
}

void WebEditor::releaseHeldNotes() {
    for (const auto& h : held_) proc_.queueLiveNote(h.first, h.second, 0.f, false);
    held_.clear();
}

// ------------------------------------------------------------------------------------------------
// engine -> interface
// What WebBrowserComponent::emitEventIfBrowserIsVisible does, in one pass over the text. JUCE escapes it with
// String::replace, which copies the whole string for every character replaced: on the layout message (all the
// parameters and presets) that kept the message thread busy for minutes and the window stayed empty.
void WebEditor::send(const juce::var& msg) {
    if (!browser_.isVisible()) return;
    const juce::String json = juce::JSON::toString(msg, true);
    std::string js = "window.__JUCE__.backend.emitByBackend(\"" + kEvent.toString().toStdString() + "\", '";
    js.reserve(js.size() + json.getNumBytesAsUTF8() * 5 / 4 + 8);
    for (const char* c = json.toRawUTF8(); *c != 0; ++c) {
        if (*c == '\\' || *c == '\'') js += '\\';
        js += *c;
    }
    js += "');";
    browser_.evaluateJavascript(juce::String::fromUTF8(js.data(), (int)js.size()));
}

void WebEditor::sendLayout() {
    auto msg = message("layout");
    msg.getDynamicObject()->setProperty("json", juce::String::fromUTF8(proc_.layoutJson().c_str()));
    send(msg);
}

void WebEditor::sendState() {
    stateSerial_ = proc_.stateSerial.load();
    juce::Array<juce::var> values;
    values.ensureStorageAllocated(numParams_);
    for (int i = 0; i < numParams_; ++i) {
        const float v = proc_.param(i)->getValue();
        known_[(size_t)i] = v;
        values.add((double)v);
    }
    juce::Array<juce::var> mods;
    for (const auto& a : proc_.modAssignments())
        mods.add(juce::Array<juce::var>{juce::var(a.lfo), juce::var(a.param), juce::var((double)a.amount)});
    auto msg = message("state");
    msg.getDynamicObject()->setProperty("values", values);
    msg.getDynamicObject()->setProperty("mods", mods);
    const juce::String presets = proc_.uiPresets();
    if (presets.isNotEmpty()) msg.getDynamicObject()->setProperty("presets", juce::JSON::parse(presets));
    send(msg);
}

void WebEditor::sendParamChanges() {
    juce::Array<juce::var> list;
    for (int i = 0; i < numParams_; ++i) {
        const float v = proc_.param(i)->getValue();
        if (juce::exactlyEqual(v, known_[(size_t)i])) continue;
        known_[(size_t)i] = v;
        list.add(pair(i, (double)v));
    }
    if (list.isEmpty()) return;
    auto msg = message("params");
    msg.getDynamicObject()->setProperty("list", list);
    send(msg);
}

float WebEditor::watchedValue(size_t k) const {
    const int p = watch_[k];
    if (p < 0) return 0.f;
    // the audio thread refreshes the first kMaxUiWatch watched parameters every block
    if (k < (size_t)PenombreProcessor::kMaxUiWatch || proc_.isModulated(p)) return proc_.modulatedNorm(p);
    return proc_.param(p)->getValue();
}

void WebEditor::sendFrame() {
    if (!proc_.copyUiFrame(frame_.data(), frameSerial_)) return;  // audio not running: nothing new
    juce::Array<juce::var> frame;
    frame.ensureStorageAllocated((int)frame_.size());
    for (float f : frame_) frame.add(quantise(f));
    juce::Array<juce::var> mods;
    mods.ensureStorageAllocated((int)watch_.size());
    for (size_t k = 0; k < watch_.size(); ++k) mods.add(quantise(watchedValue(k)));
    auto msg = message("ui");
    auto* o = msg.getDynamicObject();
    o->setProperty("frame", frame);
    o->setProperty("mods", mods);
    // chords: same JSON as pnb::chordsJson, built from the processor's snapshot
    std::string chords = "[";
    const juce::StringArray names = proc_.getChordNames();
    for (int i = 0; i < names.size(); ++i) {
        if (i) chords += ',';
        pnb::jsonEscape(chords, names[i].toStdString());
    }
    chords += ']';
    if (chords != chords_) {
        chords_ = chords;
        o->setProperty("chords", juce::String::fromUTF8(chords.c_str()));
    }
    if (const int count = proc_.copyPreview(preview_.data(), previewSerial_)) {
        juce::Array<juce::var> list;
        list.ensureStorageAllocated(count);
        for (int i = 0; i < count; ++i) list.add(quantise(preview_[(size_t)i]));
        o->setProperty("preview", list);
    }
    send(msg);
}

void WebEditor::timerCallback() {
    if (!ready_) return;
    if (proc_.stateSerial.load() != stateSerial_) sendState();  // setStateInformation (preset, undo, session)
    else sendParamChanges();                                    // automation, host generic editor, ...
    if (proc_.tuningSerial() != tuningSerial_) sendTuning();
    if (isShowing()) sendFrame();
}

#endif
