<div align="center">

![DeskDex: catch creatures at your desk](docs/banner.png)

# DeskDex

**Catch creatures at your desk. One tap. Bring your own designs.**

A tiny ESP32 screen next to your keyboard, a dex in your Mac's menu bar, and creatures that show
up while you work.

[![by Cusmar.dev](https://img.shields.io/badge/by-Cusmar.dev-111111?style=flat-square)](https://github.com/cusmardev)
![ESP32-C6](https://img.shields.io/badge/ESP32--C6-Arduino-00979D?style=flat-square)
![macOS](https://img.shields.io/badge/macOS-13%2B-000000?style=flat-square&logo=apple)
![Node](https://img.shields.io/badge/Node.js-18%2B-339933?style=flat-square&logo=node.js&logoColor=white)
![License: MIT](https://img.shields.io/badge/license-MIT-blue?style=flat-square)

<img src="docs/gameplay.gif" width="640" alt="An encounter on the board: the creature appears, one tap throws the orb, it wobbles, caught. Then night mode.">

<sub>A full encounter on the board, then night mode. Recorded from the web prototype.</sub>

</div>

---

## Ready to play, or make it yours

![Ready to play with 1024 creatures, or fill it with your own animations](docs/ready-or-custom.png)

### 🎮 Ready to play

DeskDex comes with **1024 original creatures**, drawn by code. Flash the board, start the relay, and
the first one shows up within minutes. Nothing else to download.

### 🎨 Make it yours

**Use the animations of your favorite universes.** Your own characters, your studio's mascots, the
pixel-art sprites you love: one animated GIF per creature in `pack/creatures/`, one command, and
they're the ones walking onto your desk.

> **DeskDex ships no artwork other than its own starter pack.** Whatever you add stays on your Mac
> and is yours to manage: keep third-party art for your own desk, and only share or publish images
> you have the rights to.

Full guide: [Use your own designs](#use-your-own-designs).

## What it is

![A desk with the board on its stand, a USB-C cable and a Mac: a creature shows up on the board, one tap throws the orb, and the catch flies to the Mac's menu bar](docs/desk-setup.gif)

DeskDex turns a small touch screen next to your Mac into a creature-catching game that
lives alongside your workday.

Every 10 to 30 minutes, a creature shows up on the board. **Tap the screen to throw the orb.** You
get three tries. When you catch it, the orb leaves the board, flies across your Mac's screen and
lands in the menu bar, where your collection (the "dex") grows. A creature you already caught never
shows up again, so every encounter moves your dex forward.

It's built to hold **your designs**. Drop in your own characters, your studio's mascots, or artwork
from a license you hold, and they become the creatures you catch at your desk. A starter pack of
1024 original creatures is included, so it works out of the box.

## Highlights

| | |
|---|---|
| 🎨 **Bring your own creatures** | One animated GIF per creature, plus an optional shiny. One command builds the pack. |
| 👆 **One-tap gameplay** | Tap to throw, three tries per encounter. Ignore it for 5 minutes and the creature wanders off. |
| 🕰️ **Made for the workday** | One encounter every 10 to 30 min by default, adjustable from the menu bar. |
| 🆕 **Always something new** | Creatures you already caught never come back. Missed ones can return for a second chance. |
| 🌙 **Night mode** | Swipe left to right: the screen turns off and encounters pause, so nothing slips away while you're gone. Tap to wake. |
| ✨ **Rarity and surprises** | Five rarities, shinies (1 in 256), and legendaries that only appear at a given time of day in given weather. |
| 🌄 **Living landscapes** | 13 pixel-art biomes. The sky follows the real time (dawn, day, dusk, night) and the weather changes who shows up. |
| 🔌 **No network** | The board talks to your Mac over the USB cable only. Its Wi-Fi and Bluetooth are never turned on. |

## How it works

![The Mac sends landscapes, creatures, time and weather to the board over USB; the board sends back taps and catches](docs/how-it-talks.png)

- **The board** (`firmware/`) shows the landscape and the creature, handles your taps and plays the
  throw, shake and catch animations. It keeps the current encounter in memory, so unplugging it
  doesn't lose anything.
- **The relay** (`relay/`) runs in the background on your Mac. It picks when and which creature
  appears, renders the landscape for the current time and weather, converts your GIFs for the
  board, and saves your dex.
- **The Dex app** (`dex-mac/`) sits in the menu bar. It shows your progress, plays the flying orb
  animation after each catch, and holds the settings.

## What you need

| | |
|---|---|
| Board | Waveshare **ESP32-C6-Touch-LCD-1.47** (172×320 touch screen) and a USB-C cable |
| Mac | macOS 13+ (Apple Silicon for the menu bar app as is) |
| Software | [Node.js](https://nodejs.org) 18+, Python 3 + Pillow (`pip3 install pillow`), [arduino-cli](https://arduino.github.io/arduino-cli/), Xcode Command Line Tools (`xcode-select --install`) |

> **No board yet?** The web prototype runs the same game in your browser:
> `node proto/server.mjs`, then open http://127.0.0.1:8765/

## Setup

### 1. Flash the board

Install the ESP32 core and the display library once:

```bash
arduino-cli core install esp32:esp32
```
```bash
arduino-cli lib install "GFX Library for Arduino@1.6.7"
```

Plug the board in, find its port with `arduino-cli board list`, then build and upload:

```bash
arduino-cli compile --upload -p /dev/cu.usbmodem* --fqbn "esp32:esp32:esp32c6:CDCOnBoot=cdc,FlashSize=4M,PartitionScheme=huge_app,CPUFreq=160" firmware/DeskDex
```

Flashing replaces whatever program is already on the board.

### 2. Start the relay

```bash
sh relay/install.sh
```

It now starts with your Mac and restarts itself if it stops. To run it by hand instead:
`node relay/relay.mjs`. To remove it: `sh relay/install.sh --uninstall`.

### 3. Install the menu bar app

```bash
sh dex-mac/build.sh --install
```

That's it: an orb icon with your count appears in the menu bar, and the first creature shows up
within the next few minutes.

## Use your own designs

1. Put one animated GIF per creature in `pack/creatures/`. **The file name becomes the creature's
   name.**
2. Optional: shiny versions with the same file names in `pack/shiny/`, and your own orb in
   `pack/orb/`.
3. Build the pack, then restart the relay:

```bash
node tools/pack.mjs
```

Rarity, activity time, types, biome and legendary conditions are set per creature in
`pack/pack.json`. To rename creatures in bulk, fill in a spreadsheet:
`python3 tools/names_xlsx.py create`. Full guide: [`pack/README.md`](pack/README.md).

> Only publish images you have the right to share: your own work, artwork under a license you
> hold, or freely licensed art.

## Everyday use

- **Tap the board's screen** to throw the orb.
- **Swipe left to right** to put the board to sleep (night mode): screen off, no encounters until you
  tap it again. A creature already on screen waits for you, with a fresh 5 minutes when you wake it.
- **Click** the orb in the menu bar to open your dex: progress, last catch, rarities.
- **Right-click** it for settings: which screen the animation plays on, which side of the Mac the
  board sits on, the delay between encounters, and a replay of the last catch.
- Full dex in your browser: http://127.0.0.1:8766/

### Commands

| Command | What it does |
|---|---|
| `node relay/relay.mjs force` | Trigger an encounter now |
| `node relay/relay.mjs status` | Show dex progress, board connection, weather, next encounter |
| `node relay/relay.mjs weather rain` | Force the weather (`sun` `clouds` `rain` `storm` `snow` `fog`, or `auto`) |
| `node relay/relay.mjs sleep` / `wake` | Night mode on or off, same as swiping and tapping |
| `node relay/relay.mjs throw` | Simulate a tap on the board |
| `sh dex-mac/replay.sh` | Replay the last catch animation |

### Real weather (optional)

By default the weather is simulated and nothing leaves your Mac. To use real weather, give the
relay a location: it then checks [Open-Meteo](https://open-meteo.com) every 20 minutes (free, no
account). The board itself stays offline.

```bash
HUNT_LAT=48.85 HUNT_LON=2.35 sh relay/install.sh
```

## Saves

- The board keeps the current encounter in its memory (NVS). Unplug it mid-encounter and it
  picks up where it left off.
- Your dex and one record per catch live in `relay/saves/` on your Mac. This folder is not tracked
  by git.

## Troubleshooting

| Problem | Fix |
|---|---|
| The board shows "WAITING FOR MAC..." | Check the relay is running: `node relay/relay.mjs status`. Logs: `~/Library/Logs/local.deskdex.relay.log` |
| `Arduino_GFX_Library.h` not found when compiling | Install the library (step 1), or pass `--libraries <folder>` to `arduino-cli compile` |
| No creature appears | Encounters come every 10 to 30 min. Run `node relay/relay.mjs force` to test right away |
| "Pillow is missing" | `pip3 install pillow`, then run `sh relay/install.sh` again |
| No encounter for hours | The board may be in night mode (status says `asleep`): tap the screen |
| The orb flies to the wrong side | Right-click the menu bar orb and set which side of the screen the board is on |
| A round placeholder blob instead of your creature, or catches reaching the Mac late | Another program has the board's port open (serial monitor, another relay) and steals messages. The relay log names it: close it |

## Project layout

```
firmware/DeskDex/        board program (Arduino, ESP32-C6)
relay/                   Mac relay (Node, no dependencies) + image conversion (Python/Pillow)
dex-mac/                 menu bar app (Swift, no Xcode project needed)
pack/                    starter pack + guide to make your own
proto/                   web prototype, playable in the browser (source of the world rules)
tools/                   starter pack generator, pack builder, naming tools
```

The world rules (`relay/world.mjs`) come from the prototype. To change them, edit
`proto/deskdex.html`, then run `python3 tools/extract-world.py`. The starter pack can be
rebuilt identically with `node tools/make-starter-pack.mjs`.

## License

MIT, see [`LICENSE`](LICENSE). The starter pack is generated by the code in this repository and
uses the same license. Creatures you add yourself stay under their own rights.

---

<div align="center">

Designed and built by **[Cusmar.dev](https://github.com/cusmardev)**

</div>
