#!/bin/sh
# Builds the Creature Hunt Dex menu bar app -> build/Dex.app
#   sh dex-mac/build.sh            build
#   sh dex-mac/build.sh --install  build, copy to ~/Applications and launch at login
set -e
cd "$(dirname "$0")"
OUT=build/Dex.app
mkdir -p "$OUT/Contents/MacOS"
swiftc -O -target arm64-apple-macos13 main.swift -o "$OUT/Contents/MacOS/Dex"
cat > "$OUT/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>Creature Hunt Dex</string>
  <key>CFBundleDisplayName</key><string>Creature Hunt Dex</string>
  <key>CFBundleIdentifier</key><string>local.creature-hunt.dex</string>
  <key>CFBundleExecutable</key><string>Dex</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>1.0</string>
  <key>LSMinimumSystemVersion</key><string>13.0</string>
  <key>LSUIElement</key><true/>
  <key>NSAppTransportSecurity</key><dict><key>NSAllowsLocalNetworking</key><true/></dict>
</dict></plist>
PLIST
codesign --force -s - "$OUT" >/dev/null 2>&1 || true
echo "OK -> $OUT"
if [ "$1" = "--install" ]; then
  mkdir -p "$HOME/Applications" "$HOME/Library/LaunchAgents"
  LABEL=local.creature-hunt.dex
  PLIST="$HOME/Library/LaunchAgents/$LABEL.plist"
  launchctl bootout "gui/$(id -u)/$LABEL" 2>/dev/null || true
  rm -rf "$HOME/Applications/Dex.app"
  cp -R "$OUT" "$HOME/Applications/"
  cat > "$PLIST" <<PL
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>Label</key><string>$LABEL</string>
  <key>ProgramArguments</key><array><string>$HOME/Applications/Dex.app/Contents/MacOS/Dex</string></array>
  <key>RunAtLoad</key><true/>
  <key>KeepAlive</key><dict><key>SuccessfulExit</key><false/></dict>
</dict></plist>
PL
  sleep 1; launchctl bootstrap "gui/$(id -u)" "$PLIST" || { sleep 2; launchctl bootstrap "gui/$(id -u)" "$PLIST"; }
  echo "Installed: ~/Applications/Dex.app (launches at login)"
fi
