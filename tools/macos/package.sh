#!/bin/bash
# Penombre — macOS installer and disk image (run on macOS, after the plugin build).
#
#   tools/macos/package.sh <artefacts dir> <version> <output dir>
#
# <artefacts dir> is build/plugin/Penombre_artefacts/Release. It writes <output dir>/Penombre-macOS.dmg and
# Penombre-macOS.dmg.sha256. The disk image holds "Install Penombre.pkg" (app in /Applications, Audio Unit
# and VST3 in /Library/Audio/Plug-Ins), a read-me and the licences.
#
# Signing is optional and taken from the environment:
#   MACOS_SIGN_APP        "Developer ID Application: Name (TEAMID)"  (else ad-hoc signatures)
#   MACOS_SIGN_INSTALLER  "Developer ID Installer: Name (TEAMID)"    (else unsigned package)
#   NOTARY_APPLE_ID, NOTARY_TEAM_ID, NOTARY_PASSWORD (app-specific password): notarize and staple
set -euo pipefail

ART="$1"; VERSION="$2"; OUT="$3"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$OUT"

APP="$ART/Standalone/Penombre.app"
AU="$ART/AU/Penombre.component"
VST3="$ART/VST3/Penombre.vst3"
for b in "$APP" "$AU" "$VST3"; do [ -d "$b" ] || { echo "missing $b" >&2; exit 1; }; done

# ---- signatures (inside out: --deep is not used with a Developer ID)
sign() {
    if [ -n "${MACOS_SIGN_APP:-}" ]; then
        codesign --force --timestamp --options runtime --entitlements "$ROOT/tools/macos/entitlements.plist" \
            --sign "$MACOS_SIGN_APP" "$1"
    else
        codesign --force --deep --sign - "$1"
    fi
}
for b in "$APP" "$AU" "$VST3"; do sign "$b"; codesign --verify --strict --verbose=1 "$b"; done

# ---- one component package per bundle, installed exactly where it belongs (not relocatable)
component() {  # <bundle> <install location> <identifier> [scripts dir]
    local name; name="$(basename "$1")"
    mkdir -p "$WORK/root-$3"
    ditto "$1" "$WORK/root-$3/$name"
    pkgbuild --analyze --root "$WORK/root-$3" "$WORK/$3.plist" >/dev/null
    local i=0  # the component list is an array, one entry per bundle found under the root
    while /usr/libexec/PlistBuddy -c "Print :$i" "$WORK/$3.plist" >/dev/null 2>&1; do
        for key in BundleIsRelocatable BundleIsVersionChecked; do  # set it, or add it where pkgbuild left it out
            /usr/libexec/PlistBuddy -c "Set :$i:$key false" "$WORK/$3.plist" 2>/dev/null ||
                /usr/libexec/PlistBuddy -c "Add :$i:$key bool false" "$WORK/$3.plist"
        done
        i=$((i + 1))
    done
    if [ -n "${4:-}" ]; then
        pkgbuild --root "$WORK/root-$3" --component-plist "$WORK/$3.plist" --install-location "$2" \
            --identifier "com.penombre.synth.$3" --version "$VERSION" --scripts "$4" "$WORK/$3.pkg"
    else
        pkgbuild --root "$WORK/root-$3" --component-plist "$WORK/$3.plist" --install-location "$2" \
            --identifier "com.penombre.synth.$3" --version "$VERSION" "$WORK/$3.pkg"
    fi
}
mkdir -p "$WORK/scripts-au"
cat > "$WORK/scripts-au/postinstall" <<'SH'
#!/bin/sh
# hosts see the new Audio Unit without a restart of the system
killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true
exit 0
SH
chmod +x "$WORK/scripts-au/postinstall"
component "$APP" /Applications app
component "$AU" /Library/Audio/Plug-Ins/Components au "$WORK/scripts-au"
component "$VST3" /Library/Audio/Plug-Ins/VST3 vst3

# ---- product archive: one installer with the three parts (each can be unticked)
cat > "$WORK/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
    <title>Pénombre $VERSION</title>
    <welcome file="welcome.html" mime-type="text/html"/>
    <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>
    <domains enable_localSystem="true"/>
    <os-version min="11.0"/>
    <choices-outline>
        <line choice="app"/>
        <line choice="au"/>
        <line choice="vst3"/>
    </choices-outline>
    <choice id="app" title="Application" description="Pénombre.app, in Applications"><pkg-ref id="com.penombre.synth.app"/></choice>
    <choice id="au" title="Audio Unit" description="Logic, GarageBand, MainStage… (/Library/Audio/Plug-Ins/Components)"><pkg-ref id="com.penombre.synth.au"/></choice>
    <choice id="vst3" title="VST3" description="Ableton Live, Bitwig, Cubase, Reaper… (/Library/Audio/Plug-Ins/VST3)"><pkg-ref id="com.penombre.synth.vst3"/></choice>
    <pkg-ref id="com.penombre.synth.app" version="$VERSION">app.pkg</pkg-ref>
    <pkg-ref id="com.penombre.synth.au" version="$VERSION">au.pkg</pkg-ref>
    <pkg-ref id="com.penombre.synth.vst3" version="$VERSION">vst3.pkg</pkg-ref>
</installer-gui-script>
XML
mkdir -p "$WORK/resources"
cat > "$WORK/resources/welcome.html" <<HTML
<html><body style="font-family:-apple-system,Helvetica;font-size:13px">
<h2>Pénombre $VERSION</h2>
<p>Synthétiseur et séquenceur génératif à six pistes. Ce programme installe l’application, l’Audio Unit et le VST3.</p>
<p>Quittez votre logiciel de musique avant l’installation, puis relancez-le.</p>
<p>Generative six-track synthesizer and sequencer. This installs the app, the Audio Unit and the VST3. Quit your DAW first, then restart it.</p>
</body></html>
HTML
PKG="$WORK/dmg/Install Penombre.pkg"
mkdir -p "$WORK/dmg"
if [ -n "${MACOS_SIGN_INSTALLER:-}" ]; then
    productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK" --resources "$WORK/resources" \
        --sign "$MACOS_SIGN_INSTALLER" --timestamp "$PKG"
else
    productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK" --resources "$WORK/resources" "$PKG"
fi

notarize() {
    [ -n "${NOTARY_APPLE_ID:-}" ] && [ -n "${NOTARY_TEAM_ID:-}" ] && [ -n "${NOTARY_PASSWORD:-}" ] || return 0
    xcrun notarytool submit "$1" --apple-id "$NOTARY_APPLE_ID" --team-id "$NOTARY_TEAM_ID" \
        --password "$NOTARY_PASSWORD" --wait
    xcrun stapler staple "$1"
}
if [ -n "${MACOS_SIGN_INSTALLER:-}" ]; then notarize "$PKG"; fi

# ---- disk image
cp "$ROOT/tools/macos/LISEZ-MOI.txt" "$WORK/dmg/LISEZ-MOI - READ ME.txt"
mkdir -p "$WORK/dmg/Licences"
cp "$ROOT/assets/ir/LICENCES.md" "$WORK/dmg/Licences/Reponses impulsionnelles.md"
cp "$ROOT/third_party/clouds/LICENSE" "$WORK/dmg/Licences/Clouds (MIT).txt" 2>/dev/null || true
cp "$ROOT/third_party/mts-esp/LICENSE" "$WORK/dmg/Licences/MTS-ESP (0BSD).txt" 2>/dev/null || true
DMG="$OUT/Penombre-macOS.dmg"
rm -f "$DMG"
hdiutil create -volname "Pénombre $VERSION" -srcfolder "$WORK/dmg" -fs HFS+ -format UDZO -imagekey zlib-level=9 -ov "$DMG"
if [ -n "${MACOS_SIGN_APP:-}" ]; then
    codesign --force --timestamp --sign "$MACOS_SIGN_APP" "$DMG"
    notarize "$DMG"
fi
( cd "$OUT" && shasum -a 256 Penombre-macOS.dmg > Penombre-macOS.dmg.sha256 )
cat "$OUT/Penombre-macOS.dmg.sha256"
ls -l "$OUT"
