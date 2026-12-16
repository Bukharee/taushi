#!/bin/bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TOOLS="$ROOT/tools/whatsapp_splitter"
BUILD_DIR="${BUILD_DIR:-$ROOT/build}"
BUNDLE_ID="com.taushi.whatsapp-splitter"
VERSION="1.1"
BUILD_NUMBER="2"
APP="/Applications/WhatsApp Splitter.app"
LSREGISTER="/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister"

cd "$ROOT"

# Stop the running copy and any encoding child it started.
osascript -e "tell application id \"$BUNDLE_ID\" to quit" >/dev/null 2>&1 || true
sleep 0.5
pkill -x "WhatsApp Splitter" 2>/dev/null || true
pkill -f "WhatsApp Splitter.app/Contents/Resources/bin/ffmpeg" 2>/dev/null || true
if [ -d "/Volumes/WhatsApp Splitter" ]; then
  hdiutil detach "/Volumes/WhatsApp Splitter" >/dev/null 2>&1 || true
fi

# Remove every old installed copy so only one app with this bundle id remains.
for old in "$APP" "$HOME/Applications/WhatsApp Splitter.app" \
    "$ROOT/dist/WhatsApp Splitter.app"; do
  if [ -d "$old" ]; then
    "$LSREGISTER" -u "$old" >/dev/null 2>&1 || true
    rm -rf "$old"
  fi
done
rm -rf "$ROOT/dist"
rm -f "$HOME/Desktop/WhatsApp Splitter.dmg"

if [ ! -x "$BUILD_DIR/whatsapp-splitter" ] || [ "${REBUILD:-0}" = "1" ]; then
  cmake -S "$ROOT" -B "$BUILD_DIR" >/dev/null
  cmake --build "$BUILD_DIR" --target whatsapp-splitter --parallel
fi

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
APP_STAGE="$STAGE/WhatsApp Splitter.app"
mkdir -p "$APP_STAGE/Contents/MacOS" "$APP_STAGE/Contents/Resources"
cp "$BUILD_DIR/whatsapp-splitter" "$APP_STAGE/Contents/MacOS/WhatsApp Splitter"
chmod 755 "$APP_STAGE/Contents/MacOS/WhatsApp Splitter"

cat > "$APP_STAGE/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleDevelopmentRegion</key>
  <string>en</string>
  <key>CFBundleDisplayName</key>
  <string>WhatsApp Splitter</string>
  <key>CFBundleExecutable</key>
  <string>WhatsApp Splitter</string>
  <key>CFBundleIconFile</key>
  <string>AppIcon</string>
  <key>CFBundleIdentifier</key>
  <string>$BUNDLE_ID</string>
  <key>CFBundleInfoDictionaryVersion</key>
  <string>6.0</string>
  <key>CFBundleName</key>
  <string>WhatsApp Splitter</string>
  <key>CFBundlePackageType</key>
  <string>APPL</string>
  <key>CFBundleShortVersionString</key>
  <string>$VERSION</string>
  <key>CFBundleVersion</key>
  <string>$BUILD_NUMBER</string>
  <key>LSApplicationCategoryType</key>
  <string>public.app-category.video</string>
  <key>LSMinimumSystemVersion</key>
  <string>13.0</string>
  <key>NSHighResolutionCapable</key>
  <true/>
  <key>NSPrincipalClass</key>
  <string>NSApplication</string>
  <key>NSHumanReadableCopyright</key>
  <string>Built with taushi and ffmpeg.</string>
  <key>CFBundleDocumentTypes</key>
  <array>
    <dict>
      <key>CFBundleTypeName</key>
      <string>Video</string>
      <key>CFBundleTypeRole</key>
      <string>Viewer</string>
      <key>LSHandlerRank</key>
      <string>Alternate</string>
      <key>LSItemContentTypes</key>
      <array>
        <string>public.movie</string>
      </array>
    </dict>
  </array>
</dict>
</plist>
PLIST

if command -v python3 >/dev/null 2>&1 && python3 -c "import PIL" >/dev/null 2>&1; then
  python3 "$TOOLS/make_icon.py" "$APP_STAGE/Contents/Resources/AppIcon.icns"
fi

FFMPEG="${FFMPEG:-$(command -v ffmpeg || true)}"
if [ -n "$FFMPEG" ] && [ -x "$FFMPEG" ]; then
  python3 "$TOOLS/bundle_ffmpeg.py" "$APP_STAGE/Contents/Resources" "$FFMPEG"
else
  echo "warning: ffmpeg not found; the app will look for it on PATH at runtime" >&2
fi

codesign --force --deep --sign - "$APP_STAGE" >/dev/null
codesign --verify --deep --strict "$APP_STAGE"

# Replace the old install in one shot, then re-register only this copy.
rm -rf "$APP"
cp -R "$APP_STAGE" "$APP"
"$LSREGISTER" -f "$APP" >/dev/null 2>&1 || true
codesign --verify --deep --strict "$APP"

echo "Installed: $APP (id $BUNDLE_ID, version $VERSION build $BUILD_NUMBER)"
