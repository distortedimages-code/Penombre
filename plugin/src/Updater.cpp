// Penombre — update check and installation (see Updater.h).
#include "Updater.h"

#include <juce_cryptography/juce_cryptography.h>

#include "Version.h"

namespace pnb {
namespace {

constexpr juce::int64 kDayMs = 24 * 60 * 60 * 1000;
constexpr int kTimeoutMs = 8000;

const char* stateName(UpdateService::State s) {
    switch (s) {
        case UpdateService::State::Idle: return "idle";
        case UpdateService::State::Checking: return "checking";
        case UpdateService::State::UpToDate: return "uptodate";
        case UpdateService::State::Available: return "available";
        case UpdateService::State::Downloading: return "downloading";
        case UpdateService::State::Opening: return "opening";
        case UpdateService::State::Opened: return "opened";
        case UpdateService::State::Error: return "error";
    }
    return "idle";
}

juce::String userAgent() { return "User-Agent: Penombre-Updater/" + UpdateService::currentVersion(); }

juce::URL::InputStreamOptions requestOptions(int* status, const juce::String& extraHeaders = {}) {
    juce::String headers = userAgent();
    if (extraHeaders.isNotEmpty()) headers << "\r\n" << extraHeaders;
    return juce::URL::InputStreamOptions(juce::URL::ParameterHandling::inAddress)
        .withExtraHeaders(headers)
        .withConnectionTimeoutMs(kTimeoutMs)
        .withNumRedirectsToFollow(8)
        .withStatusCode(status);
}

/// Release files must come from this repository's releases (the API answer is not trusted blindly).
bool isReleaseFile(const juce::String& url) {
    return url.startsWith(juce::String("https://github.com/") + UpdateService::kRepo + "/releases/download/");
}

void openInBrowser(const juce::String& url) {
    if (!url.startsWith("https://")) return;
    juce::MessageManager::callAsync([url] { juce::URL(url).launchInDefaultBrowser(); });
}

}  // namespace

UpdateService::UpdateService() : juce::Thread("Penombre updater") {
    // the last answer is kept, so an available update is announced again without waiting for the network
    auto& s = settings();
    latest_ = s.getValue("updates.latest");
    notes_ = s.getValue("updates.notes");
    page_ = s.getValue("updates.page");
    dmgUrl_ = s.getValue("updates.dmg");
    shaUrl_ = s.getValue("updates.sha");
    size_ = s.getValue("updates.size").getLargeIntValue();
    if (latest_.isNotEmpty() && compareVersions(latest_, currentVersion()) > 0 && latest_ != s.getValue("updates.skip"))
        state_ = State::Available;
}

UpdateService::~UpdateService() {
    signalThreadShouldExit();
    stopThread(3 * kTimeoutMs);
    cancelPendingUpdate();
}

juce::PropertiesFile& UpdateService::settings() {
    if (settings_ == nullptr) {
        juce::PropertiesFile::Options o;
        o.applicationName = "Penombre";
        o.filenameSuffix = ".settings";
        o.folderName = "Penombre";
        o.osxLibrarySubFolder = "Application Support";
        o.storageFormat = juce::PropertiesFile::storeAsXML;
        settings_ = std::make_unique<juce::PropertiesFile>(o);
    }
    return *settings_;
}

juce::String UpdateService::currentVersion() { return kVersion; }

int UpdateService::compareVersions(const juce::String& a, const juce::String& b) {
    auto parts = [](const juce::String& v) {
        const juce::String core = v.trim().trimCharactersAtStart("vV").upToFirstOccurrenceOf("-", false, false);
        juce::StringArray t = juce::StringArray::fromTokens(core, ".", "");
        while (t.size() < 3) t.add("0");
        return t;
    };
    const auto pa = parts(a), pb = parts(b);
    for (int i = 0; i < juce::jmax(pa.size(), pb.size()); ++i) {
        const int x = pa[i].getIntValue(), y = pb[i].getIntValue();
        if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}

void UpdateService::checkIfDue() {
    bool due;
    {
        const juce::ScopedLock sl(lock_);
        auto& s = settings();
        const juce::int64 last = s.getValue("updates.lastCheck").getLargeIntValue();
        due = s.getBoolValue("updates.auto", true) && juce::Time::currentTimeMillis() - last > kDayMs;
    }
    if (due) {
        { const juce::ScopedLock sl(lock_); manual_ = false; }
        start(Job::Check);
    }
}

void UpdateService::check() {
    { const juce::ScopedLock sl(lock_); manual_ = true; }
    start(Job::Check);
}

void UpdateService::install() {
    { const juce::ScopedLock sl(lock_); if (state_ != State::Available && state_ != State::Error) return; }
    start(Job::Install);
}

void UpdateService::skip() {
    {
        const juce::ScopedLock sl(lock_);
        settings().setValue("updates.skip", latest_);
        settings().saveIfNeeded();
        if (state_ == State::Available) state_ = State::UpToDate;
    }
    sendChangeMessage();
}

void UpdateService::setAuto(bool on) {
    {
        const juce::ScopedLock sl(lock_);
        settings().setValue("updates.auto", on);
        settings().saveIfNeeded();
    }
    sendChangeMessage();
}

void UpdateService::start(Job job) {
    {
        const juce::ScopedLock sl(lock_);
        if (isThreadRunning()) return;
        job_ = job;
    }
    startThread(juce::Thread::Priority::low);
}

void UpdateService::set(State s, const juce::String& error) {
    {
        const juce::ScopedLock sl(lock_);
        state_ = s;
        error_ = error;
    }
    triggerAsyncUpdate();
}

void UpdateService::run() {
    Job job;
    bool manual;
    {
        const juce::ScopedLock sl(lock_);
        job = job_;
        manual = manual_;
    }
    if (job == Job::Check) runCheck(manual);
    else if (job == Job::Install) runInstall();
}

void UpdateService::runCheck(bool manual) {
    set(State::Checking);
    int status = 0;
    const juce::URL api(juce::String("https://api.github.com/repos/") + kRepo + "/releases/latest");
    std::unique_ptr<juce::InputStream> in(api.createInputStream(requestOptions(&status, "Accept: application/vnd.github+json")));
    if (in == nullptr) { set(State::Error, "No connection to GitHub"); return; }
    const juce::String text = in->readEntireStreamAsString();
    if (threadShouldExit()) return;
    {
        const juce::ScopedLock sl(lock_);
        settings().setValue("updates.lastCheck", juce::String(juce::Time::currentTimeMillis()));
        settings().saveIfNeeded();
    }
    if (status == 404) { set(State::UpToDate); return; }  // no release published yet
    if (status != 200) { set(State::Error, "GitHub answered " + juce::String(status)); return; }

    const juce::var j = juce::JSON::parse(text);
    const juce::String version = j["tag_name"].toString().trimCharactersAtStart("vV");
    if (version.isEmpty()) { set(State::Error, "Unreadable release list"); return; }
    juce::String dmg, sha;
    juce::int64 size = 0;
    if (const auto* assets = j["assets"].getArray()) {
        for (const auto& a : *assets) {
            const juce::String name = a["name"].toString(), url = a["browser_download_url"].toString();
            if (!isReleaseFile(url)) continue;
            if (name == kAsset) { dmg = url; size = (juce::int64)a["size"]; }
            else if (name == juce::String(kAsset) + ".sha256") sha = url;
        }
    }
    juce::String page = j["html_url"].toString();
    if (!page.startsWith(juce::String("https://github.com/") + kRepo + "/")) page = juce::String("https://github.com/") + kRepo + "/releases";

    bool newer, skipped;
    {
        const juce::ScopedLock sl(lock_);
        latest_ = version;
        notes_ = j["body"].toString().substring(0, 4000);
        page_ = page;
        dmgUrl_ = dmg;
        shaUrl_ = sha;
        size_ = size;
        auto& s = settings();
        s.setValue("updates.latest", latest_);
        s.setValue("updates.notes", notes_);
        s.setValue("updates.page", page_);
        s.setValue("updates.dmg", dmgUrl_);
        s.setValue("updates.sha", shaUrl_);
        s.setValue("updates.size", juce::String(size_));
        s.saveIfNeeded();
        newer = compareVersions(version, currentVersion()) > 0;
        skipped = !manual && version == s.getValue("updates.skip");
    }
    set(newer && !skipped ? State::Available : State::UpToDate);
}

void UpdateService::runInstall() {
    juce::String latest, dmgUrl, shaUrl, page;
    juce::int64 size;
    {
        const juce::ScopedLock sl(lock_);
        latest = latest_; dmgUrl = dmgUrl_; shaUrl = shaUrl_; page = page_; size = size_;
        progress_ = 0.f;
    }
#if JUCE_MAC
    if (dmgUrl.isEmpty() || shaUrl.isEmpty()) {
        openInBrowser(page);
        set(State::Opened);
        return;
    }
    set(State::Downloading);

    // the checksum published beside the disk image: 64 hex digits, then the file name
    int status = 0;
    juce::String expected;
    if (auto in = juce::URL(shaUrl).createInputStream(requestOptions(&status)))
        expected = in->readEntireStreamAsString().trim().upToFirstOccurrenceOf(" ", false, false).toLowerCase();
    if (status != 200 || expected.length() != 64 || !expected.containsOnly("0123456789abcdef")) {
        set(State::Error, "No checksum published for this release");
        return;
    }

    juce::File dir = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getChildFile("Downloads");
    if (!dir.isDirectory()) dir = juce::File::getSpecialLocation(juce::File::tempDirectory);
    const juce::File target = dir.getChildFile("Penombre-" + latest + "-macOS.dmg");
    const juce::File part = dir.getChildFile(target.getFileName() + ".part");
    part.deleteFile();

    status = 0;
    auto in = juce::URL(dmgUrl).createInputStream(requestOptions(&status));
    if (in == nullptr || status != 200) {
        set(State::Error, in == nullptr ? juce::String("No connection to GitHub") : "Download refused (" + juce::String(status) + ")");
        return;
    }
    const juce::int64 total = size > 0 ? size : in->getTotalLength();
    juce::int64 done = 0;
    {
        juce::FileOutputStream out(part);
        if (!out.openedOk()) { set(State::Error, "Cannot write to " + dir.getFullPathName()); return; }
        juce::HeapBlock<char> buf(1 << 16);
        float shown = 0.f;
        while (!in->isExhausted()) {
            if (threadShouldExit()) { out.flush(); part.deleteFile(); return; }
            const int n = in->read(buf.getData(), 1 << 16);
            if (n <= 0) break;
            if (!out.write(buf.getData(), (size_t)n)) { set(State::Error, "Disk full?"); part.deleteFile(); return; }
            done += n;
            if (total > 0) {
                const float p = (float)((double)done / (double)total);
                if (p - shown >= 0.01f) {
                    shown = p;
                    { const juce::ScopedLock sl(lock_); progress_ = juce::jlimit(0.f, 1.f, p); }
                    triggerAsyncUpdate();
                }
            }
        }
        out.flush();
    }
    if (done < 4096 || (total > 0 && done != total)) {
        part.deleteFile();
        set(State::Error, "Download interrupted");
        return;
    }
    if (juce::SHA256(part).toHexString().toLowerCase() != expected) {
        part.deleteFile();
        set(State::Error, "The download is damaged (checksum mismatch)");
        return;
    }
    target.deleteFile();
    if (!part.moveFileTo(target)) { set(State::Error, "Cannot write " + target.getFullPathName()); return; }

    // mount the disk image and open the installer package it holds (Installer.app asks for confirmation)
    set(State::Opening);
    juce::File pkg;
    juce::ChildProcess hdiutil;
    if (hdiutil.start(juce::StringArray{"/usr/bin/hdiutil", "attach", "-noautoopen", target.getFullPathName()},
                      juce::ChildProcess::wantStdOut)) {
        const juce::String output = hdiutil.readAllProcessOutput();
        hdiutil.waitForProcessToFinish(60000);
        for (const auto& line : juce::StringArray::fromLines(output)) {
            const int at = line.indexOf("/Volumes/");
            if (at < 0) continue;
            const juce::File volume(line.substring(at).trimEnd());
            const auto found = volume.findChildFiles(juce::File::findFiles, false, "*.pkg");
            if (!found.isEmpty()) pkg = found.getFirst();
        }
    }
    juce::ChildProcess opener;
    const juce::String what = pkg.existsAsFile() ? pkg.getFullPathName() : target.getFullPathName();
    if (!opener.start(juce::StringArray{"/usr/bin/open", what})) { set(State::Error, "Cannot open " + what); return; }
    opener.waitForProcessToFinish(10000);
    set(State::Opened);
#else
    juce::ignoreUnused(dmgUrl, shaUrl, size);
    openInBrowser(page.isNotEmpty() ? page : juce::String("https://github.com/") + kRepo + "/releases/latest");
    set(State::Opened);
#endif
}

juce::var UpdateService::toVar() const {
    const juce::ScopedLock sl(lock_);
    auto* o = new juce::DynamicObject();
    auto& s = const_cast<UpdateService*>(this)->settings();
    o->setProperty("state", stateName(state_));
    o->setProperty("current", currentVersion());
    o->setProperty("latest", latest_);
    o->setProperty("notes", notes_);
    o->setProperty("page", page_);
    o->setProperty("site", kSite);
    o->setProperty("size", (double)size_);
    o->setProperty("progress", progress_);
    o->setProperty("error", error_);
    o->setProperty("manual", manual_);
    o->setProperty("auto", s.getBoolValue("updates.auto", true));
    o->setProperty("lastCheck", (double)s.getValue("updates.lastCheck").getLargeIntValue());
#if JUCE_MAC
    o->setProperty("canInstall", dmgUrl_.isNotEmpty() && shaUrl_.isNotEmpty());
#else
    o->setProperty("canInstall", false);
#endif
    return juce::var(o);
}

}  // namespace pnb
