#!/bin/sh
# Starts the relay with the Mac (launchd) and restarts it if it stops.
#   sh relay/install.sh               install and start
#   sh relay/install.sh --uninstall   stop and remove
# Real weather (optional): HUNT_LAT=48.85 HUNT_LON=2.35 sh relay/install.sh
# Log: ~/Library/Logs/local.creature-hunt.relay.log
set -e
cd "$(dirname "$0")"
HERE="$(pwd)"
LABEL=local.creature-hunt.relay
PLIST="$HOME/Library/LaunchAgents/$LABEL.plist"
launchctl bootout "gui/$(id -u)/$LABEL" 2>/dev/null || true
if [ "$1" = "--uninstall" ]; then rm -f "$PLIST"; echo "Relay removed."; exit 0; fi

NODE="$(command -v node || true)"
[ -n "$NODE" ] || { echo "Node not found (https://nodejs.org)."; exit 1; }
python3 -c "import PIL" 2>/dev/null || { echo "Pillow is missing: pip3 install pillow"; exit 1; }
WEATHER=""
if [ -n "$HUNT_LAT" ] && [ -n "$HUNT_LON" ]; then
  WEATHER="<key>HUNT_LAT</key><string>$HUNT_LAT</string><key>HUNT_LON</key><string>$HUNT_LON</string>"
fi
mkdir -p "$HOME/Library/LaunchAgents"
cat > "$PLIST" <<PL
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>Label</key><string>$LABEL</string>
  <key>ProgramArguments</key><array><string>$NODE</string><string>$HERE/relay.mjs</string></array>
  <key>WorkingDirectory</key><string>$HERE</string>
  <key>EnvironmentVariables</key><dict><key>PATH</key><string>$(dirname "$NODE"):$(dirname "$(command -v python3)"):/usr/bin:/bin</string>$WEATHER</dict>
  <key>RunAtLoad</key><true/><key>KeepAlive</key><true/>
  <key>StandardOutPath</key><string>$HOME/Library/Logs/$LABEL.log</string>
  <key>StandardErrorPath</key><string>$HOME/Library/Logs/$LABEL.log</string>
</dict></plist>
PL
sleep 1; launchctl bootstrap "gui/$(id -u)" "$PLIST" || { sleep 2; launchctl bootstrap "gui/$(id -u)" "$PLIST"; }
echo "Relay installed. Dex: http://127.0.0.1:8766/  ·  test: node relay/relay.mjs force"
