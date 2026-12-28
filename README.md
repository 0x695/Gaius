<p align="center">
  <img src="docs/images/banner.svg" alt="Gaius: an open-source reimplementation of Caesar (1992)" width="820">
</p>

<p align="center">
  <b>The 1992 city-builder <i>Caesar</i>, rebuilt from its executable up.</b>
</p>

<p align="center">
  <a href="https://github.com/0x695/Gaius/releases/tag/v1.0.0"><img src="https://img.shields.io/badge/release-1.0.0-d4a537?style=flat-square" alt="release 1.0.0"></a>
  <img src="https://img.shields.io/badge/platforms-Browser%20%C2%B7%20Windows%20%C2%B7%20Linux%20%C2%B7%20Android-8b1a1a?style=flat-square" alt="platforms: browser, Windows, Linux, Android">
  <img src="https://img.shields.io/badge/code-GPL--3.0--or--later-d4a537?style=flat-square" alt="code: GPL-3.0-or-later">
</p>

<h3 align="center"><a href="https://0x695.github.io/Gaius/">▶ Play it in your browser</a> · <a href="https://github.com/0x695/Gaius/releases">Download</a></h3>

<p align="center">
  <img src="docs/images/city.png" alt="Gaius running a city from a real save" width="800">
</p>

Gaius is an open-source reimplementation of **Caesar** (Impressions Games, 1992, DOS). It is not an emulator: the rules were transcribed from the original's executable and rebuilt in C++. **You need your own copy of the game.**

## Features

- A whole career: build cities, fight off barbarians, get promoted to Caesar
- The original's look and sound, with saves it can still read
- A tutorial through the first rank, and messages that say why something was refused or lost
- In your browser, on Windows, on Linux (and the Steam Deck) or on an Android phone; mouse, keyboard, gamepad or touch

## Download

Version **1.0.0** ([release notes](https://github.com/0x695/Gaius/releases/tag/v1.0.0)):

| Platform | File | Notes |
|---|---|---|
| Browser | [Play now](https://0x695.github.io/Gaius/) | nothing to install; your saves stay in the browser |
| Windows | [gaius-1.0.0-windows-x64.exe](https://github.com/0x695/Gaius/releases/download/v1.0.0/gaius-1.0.0-windows-x64.exe) | one file; also [in a zip](https://github.com/0x695/Gaius/releases/download/v1.0.0/gaius-1.0.0-windows-x64.zip) with the readme |
| Linux | [gaius-1.0.0-linux-x86_64.tar.gz](https://github.com/0x695/Gaius/releases/download/v1.0.0/gaius-1.0.0-linux-x86_64.tar.gz) | needs SDL 2; Steam Deck notes inside |
| Android | [gaius-1.0.0-android-debug.apk](https://github.com/0x695/Gaius/releases/download/v1.0.0/gaius-1.0.0-android-debug.apk) | phones and tablets, arm64 and x86_64 |

**The game's files:** Gaius plays the **US** release of Caesar. In the GOG edition that is the `US` folder inside the game's folder; Gaius finds it on its own on Windows, and asks for it (a folder or a zip) in the browser and on Android.

**First start:** the Windows exe is not signed, so SmartScreen may ask you to confirm (*More info* > *Run anyway*). The Android APK is installed by hand and Play Protect may warn; before installing a newer APK, export your saves (Settings > Files > *Export saves*), since it may have to replace the old one.

## Status

✅ done · 🟡 partly

| | Feature | Notes |
|:---:|---|---|
| ✅ | Whole game | city, province, Forum, battles, promotion to Caesar |
| ✅ | Rules | checked against real saves |
| ✅ | Look and sound | the original's screens, start screen, opening, music and effects, compared with captures of the original |
| ✅ | Saving | reads and writes the original's `.SAV` files; autosaves, quicksave, named slots |
| ✅ | Browser, Windows | played by people and by scripted players |
| 🟡 | Android | touch controls with on-screen buttons; tested on the emulator, not yet on many phones |
| 🟡 | Linux, Steam Deck | built and tested in CI, little played by hand |

## Controls

**Scroll** arrows · **Build** left click · **Toolbar / cancel** right click · **Zoom** wheel · **Help** H · **Pause** Space · **Settings** Esc

The original's keys work too (F1 the Empire, F2 province, F3 city, F Forum, R ratings, S Tribune). On a touch screen, tap to preview and tap again to build, hold a finger for help, and use the buttons beside the picture for back, pause, speed and settings. A gamepad works too: see [all controls](docs/GUIDE.md#controls).

## Run it yourself

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo && cmake --build build -j
./build/gaius_viewer   # finds your Caesar folder, or asks where it is
```

Needs CMake, a C++17 compiler and SDL2.

## More

[Full guide and FAQ](docs/GUIDE.md) · [How it was built](docs/CAESAR_CONSTRUCTION_DISPATCH_FINDINGS.md) · [File formats](docs/FORMATS.md) · [Changelog](CHANGELOG.md)

Inspired by [Julius](https://github.com/bvschaik/julius) and [Augustus](https://github.com/Keriew/augustus), which do the same for Caesar III.

---

<sub>Code: <a href="LICENSE">GPL-3.0-or-later</a>; docs: <a href="docs/LICENSE">CC BY-SA 4.0</a>. No game files are included. <i>Caesar</i> belongs to its rights holders. Unofficial fan project, not affiliated with them.</sub>
