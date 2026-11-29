#!/bin/zsh
# Builds "G9 Display.app" and installs it to /Applications.
set -e
cd "$(dirname "$0")"
clang -O2 -Wall -mmacosx-version-min=14.0 -c g9core.c -o g9core.o
swiftc -O -parse-as-library -import-objc-header bridge.h main.swift g9core.o -o G9Display \
  -framework IOKit -framework ApplicationServices -framework ServiceManagement -target arm64-apple-macos14
APP="build/G9 Display.app"
rm -rf "$APP"; mkdir -p "$APP/Contents/MacOS"
cp G9Display "$APP/Contents/MacOS/G9Display"
cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleIdentifier</key><string>local.g9edid.G9Display</string>
  <key>CFBundleName</key><string>G9 Display</string>
  <key>CFBundleExecutable</key><string>G9Display</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>1.0</string>
  <key>CFBundleVersion</key><string>1</string>
  <key>LSMinimumSystemVersion</key><string>14.0</string>
  <key>LSUIElement</key><true/>
</dict></plist>
PLIST
codesign --force --sign - "$APP"
rm -rf "/Applications/G9 Display.app"
cp -R "$APP" "/Applications/G9 Display.app"
echo "installed /Applications/G9 Display.app"
