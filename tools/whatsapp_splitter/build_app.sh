#!/bin/bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TOOLS="$ROOT/tools/whatsapp_splitter"
BUILD_DIR="${BUILD_DIR:-$ROOT/build}"
DIST_DIR="$ROOT/dist"
APP="$DIST_DIR/WhatsApp Splitter.app"

cd "$ROOT"

if [ ! -x "$BUILD_DIR/whatsapp-splitter" ] || [ "${REBUILD:-0}" = "1" ]; then
  cmake -S "$ROOT" -B "$BUILD_DIR" >/dev/null
  cmake --build "$BUILD_DIR" --target whatsapp-splitter --parallel
fi

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$BUILD_DIR/whatsapp-splitter" "$APP/Contents/MacOS/WhatsApp Splitter"
chmod 755 "$APP/Contents/MacOS/WhatsApp Splitter"

cat > "$APP/Contents/Info.plist" <<'PLIST'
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
  <string>com.taushi.whatsapp-splitter</string>
  <key>CFBundleInfoDictionaryVersion</key>
  <string>6.0</string>
  <key>CFBundleName</key>
  <string>WhatsApp Splitter</string>
  <key>CFBundlePackageType</key>
  <string>APPL</string>
  <key>CFBundleShortVersionString</key>
  <string>1.0</string>
  <key>CFBundleVersion</key>
  <string>1</string>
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
  python3 "$TOOLS/make_icon.py" "$APP/Contents/Resources/AppIcon.icns"
fi

FFMPEG="${FFMPEG:-$(command -v ffmpeg || true)}"
if [ -n "$FFMPEG" ] && [ -x "$FFMPEG" ]; then
  python3 "$TOOLS/bundle_ffmpeg.py" "$APP/Contents/Resources" "$FFMPEG"
else
  echo "warning: ffmpeg not found; the app will look for it on PATH at runtime" >&2
fi

codesign --force --deep --sign - "$APP" >/dev/null
codesign --verify --deep --strict "$APP"

DMG="$DIST_DIR/WhatsApp Splitter.dmg"
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
rm -f "$DMG"
hdiutil create -volname "WhatsApp Splitter" -srcfolder "$STAGE" \
  -ov -format UDZO "$DMG" >/dev/null

echo "Built: $APP"
echo "Built: $DMG"
