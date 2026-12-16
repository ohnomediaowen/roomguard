#!/bin/bash
# Builds dist/RoomGuard-<version>-macOS.pkg: VST3 + AU into /Library/Audio/Plug-Ins, app into /Applications.
set -euo pipefail
VERSION="${1:-1.0.0}"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
ART="$ROOT/build/RoomGuard_artefacts/Release"
STAGE="$(mktemp -d)/root"
mkdir -p "$STAGE/Library/Audio/Plug-Ins/VST3" "$STAGE/Library/Audio/Plug-Ins/Components" "$STAGE/Applications" "$ROOT/dist"

cp -R "$ART/VST3/RoomGuard.vst3"      "$STAGE/Library/Audio/Plug-Ins/VST3/"
cp -R "$ART/AU/RoomGuard.component"   "$STAGE/Library/Audio/Plug-Ins/Components/"
cp -R "$ART/Standalone/RoomGuard.app" "$STAGE/Applications/"

# Ad-hoc sign so Apple Silicon will load the binaries.
for b in "$STAGE/Library/Audio/Plug-Ins/VST3/RoomGuard.vst3" \
         "$STAGE/Library/Audio/Plug-Ins/Components/RoomGuard.component" \
         "$STAGE/Applications/RoomGuard.app"; do
  codesign --force --deep -s - "$b"
done

# Install to the fixed locations (don't let Installer "relocate" bundles it finds elsewhere).
PLIST="$(mktemp -d)/components.plist"
pkgbuild --analyze --root "$STAGE" "$PLIST"
i=0
while /usr/libexec/PlistBuddy -c "Print :$i" "$PLIST" >/dev/null 2>&1; do
  /usr/libexec/PlistBuddy -c "Set :$i:BundleIsRelocatable false" "$PLIST" 2>/dev/null \
    || /usr/libexec/PlistBuddy -c "Add :$i:BundleIsRelocatable bool false" "$PLIST"
  i=$((i+1))
done

COMP="$(mktemp -d)/RoomGuard-component.pkg"
pkgbuild --root "$STAGE" --component-plist "$PLIST" --identifier com.roomguard.roomguard.pkg \
         --version "$VERSION" --install-location / "$COMP"
productbuild --package "$COMP" "$ROOT/dist/RoomGuard-$VERSION-macOS.pkg"
echo "Built dist/RoomGuard-$VERSION-macOS.pkg"
