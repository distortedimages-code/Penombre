// Penombre — update check and installation, shared by the standalone app and every plugin instance of a
// process (juce::SharedResourcePointer<UpdateService>).
//
// The latest release is read from the GitHub API (repository below). On macOS, "install" downloads the release
// disk image (Penombre-macOS.dmg) to ~/Downloads, checks it against the SHA-256 published beside it
// (Penombre-macOS.dmg.sha256), mounts it and opens the installer package it holds; elsewhere it opens the
// release page. The automatic check runs at most once a day and can be turned off; it sends nothing but
// an HTTPS request for the release list (no identifier, no statistics).
#pragma once

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

#include <atomic>
#include <memory>

namespace pnb {

class UpdateService : public juce::ChangeBroadcaster, private juce::Thread, private juce::AsyncUpdater {
public:
    enum class State { Idle, Checking, UpToDate, Available, Downloading, Opening, Opened, Error };

    static constexpr const char* kRepo = "distortedimages-code/Penombre";
    static constexpr const char* kSite = "https://distortedimages-code.github.io/Penombre/";
    static constexpr const char* kAsset = "Penombre-macOS.dmg";

    UpdateService();
    ~UpdateService() override;

    void checkIfDue();     ///< automatic check: enabled and the last one is more than a day old
    void check();          ///< check now (the interface's "check for updates")
    void install();        ///< download, verify and open the installer of the available version
    void skip();           ///< do not announce this version again
    void setAuto(bool on);

    /// State for the interface (message `update`): state, current, latest, notes, page, size, progress, error,
    /// auto, lastCheck, canInstall. Message thread.
    juce::var toVar() const;

    static juce::String currentVersion();
    /// < 0 if a is older than b, 0 if equal, > 0 if newer ("v" prefix and pre-release suffixes ignored).
    static int compareVersions(const juce::String& a, const juce::String& b);

private:
    enum class Job { None, Check, Install };
    void run() override;
    void handleAsyncUpdate() override { sendChangeMessage(); }
    void start(Job);
    void runCheck(bool manual);
    void runInstall();
    void set(State s, const juce::String& error = {});
    juce::PropertiesFile& settings();

    mutable juce::CriticalSection lock_;   // guards everything below (worker thread / message thread)
    State state_ = State::Idle;
    juce::String latest_, notes_, page_, dmgUrl_, shaUrl_, error_;
    juce::int64 size_ = 0;
    float progress_ = 0.f;
    bool manual_ = false;
    Job job_ = Job::None;
    std::unique_ptr<juce::PropertiesFile> settings_;

    JUCE_DECLARE_NON_COPYABLE(UpdateService)
};

}  // namespace pnb
