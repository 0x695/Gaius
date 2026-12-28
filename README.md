<p align="center">
  <img src="docs/images/banner.svg" alt="Gaius: an open-source reimplementation of Caesar (1992)" width="820">
</p>

<p align="center">
  <b>The 1992 city-builder <i>Caesar</i>, rebuilt from its executable up.</b>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/status-playable-d4a537?style=flat-square" alt="status: playable">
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
- In your browser, on Windows, on Linux or on an Android phone; mouse, keyboard, gamepad or touch

## Status

✅ done · 🟡 partly · ⬜ not yet · ⏸️ paused

| | Feature | Notes |
|:---:|---|---|
| ✅ | Whole game | city, province, Forum, battles, promotion to Caesar |
| ✅ | Rules | checked against real saves |
| ✅ | Look and sound | the original's screens, music and effects |
| ✅ | Saving | reads and writes the original's `.SAV` files |
| 🟡 | Screen accuracy | province view and message box still to compare |
| 🟡 | Android | an APK (arm64 and x86_64), tested on the emulator, not yet on many phones |
| 🟡 | Linux, Steam Deck | a tarball that needs SDL 2 (Steam Deck notes inside); built and tested in CI, little played by hand |
| ⬜ | Tower command | |
| ⬜ | Original start screen | |

## Controls

**Scroll** arrows · **Build** left click · **Toolbar / cancel** right click · **Zoom** wheel · **Settings** Esc

A gamepad and, on Android, touch work too: see [all controls](docs/GUIDE.md#controls).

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
