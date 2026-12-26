# Gaius — Android

The whole game for Android phones and tablets: the same `apps/viewer/main.cpp`
and libraries as the desktop build, compiled as SDL's `libmain.so` by the
repository's own CMake project (`GAIUS_GAME_LIBRARY`, see
`app/jni/src/CMakeLists.txt`). Package `org.gaius.game`, ABIs `arm64-v8a`
(devices) and `x86_64` (the emulator), landscape both ways, immersive fullscreen
kept clear of a display cutout. The screen stays on while time runs; when time is
stopped or a menu is open the phone may sleep. A home button or a call writes the
away save and pauses.

## Playing

Gaius ships no game files. On first start it asks for them, two ways:

- **Find on phone** looks through the phone's own storage and any SD card for a
  folder with Caesar's US files, or a zip with one in it, and copies it in. It needs
  the "All files access" permission: the first time, Android's page for it opens;
  switch Gaius on there and come back, and the search starts. (This permission is
  why a build for the Play Store would have to leave the button out; a downloaded
  APK may ask for it.)
- **Import** opens Android's folder picker (in the Download folder) and needs no
  permission: choose the Caesar folder, the GOG folder that holds it, or a folder
  with a zip of the game in it.

Either way Gaius takes the folder with Caesar's US files (GOG keeps them in a folder
called `US`, beside the international release, which Gaius cannot play) and copies it
into its own storage, `Android/data/org.gaius.game/files/game`; if it finds none it
says so. Files can also be copied there over USB. Settings > Files has both buttons
too, and **Export saves**, which zips Gaius's saves and lets you choose where to put
the zip (to send it on, or to keep a copy).

A touch screen gets a one-time page on the controls:

| Gesture | Does |
|---|---|
| Tap | Choose a building, press a button. On the map with a building chosen, the first tap shows it there with its cost (a finger cannot hover); a tap on it, or just beside it, builds it, a tap elsewhere moves the preview |
| One finger drag | Scroll the map; with Road, Wall, Plaza, Clear Area or Housing (or a province road, wall or highway), lay it along the drag, after which the tool puts itself away so the next drag scrolls |
| Hold (half a second) | On a button of the bar, that command's help; on the map, the name of what is under the finger |
| Two fingers drag / pinch | Scroll / zoom (a pinch ends on a whole zoom, so the pixels stay square) |
| Two finger tap | Back (the right mouse button) |
| Tap a message or a news line | Go to the place it speaks of |
| Back button | Leaves a page or puts the tool away, as a two-finger tap; with nothing to leave, Settings (and Back leaves them again) |

The buttons beside the picture (`ui/touch_hud.hpp`, about 9 mm each) do the
same without any gesture: **arrow** back, **cross** put the tool away,
**bars / triangle** pause and run, **two arrows** the game speed (10, 40, 70,
100), **lines** Settings, **question mark** the chosen command's help, and
**hooked arrow** undo the last built drag. On a wide screen they sit in the
black bars at the sides; where there is room on one side only the picture moves
over, and on a 16:10 screen they lie over the map's right edge.

Settings (speed, sound, load, save, language, controls) are the same screen as
on the desktop, with a Back button on every tab. The toolbar is the original's
one-row bar on any screen with 3 or more pixels to a pixel of the picture -- a 720p
phone, the Steam Deck (the 2x flat list is kept for smaller screens, and the
Settings screen's UI scale chooses any) -- and a finger may press anywhere in a
button's slot. The Forum's picture has a Back button in its bar. Gamepads work as on the Steam Deck
(`packaging/linux/STEAM_DECK.md`).

Verified on the `Medium_Phone` emulator (x86_64, 2400 x 1080), 2026-11-17: Find on
phone over the phone's storage and the emulated SD card, from a game folder and from
`Download/Caesar-US.zip` (174 files extracted, then the game started), and Export
saves through Android's "save as" page (the zip held the save). Earlier: the import
of a GOG top folder through the folder picker (the US folder inside it found and
copied alone), a new career, the one-row toolbar, a building previewed by one tap
and built by the second, a touch-laid road with its Undo and the tool put away
after it, and Settings opened and left from the start screen.
Not yet on a physical arm64 device.

## Prerequisites

- Android SDK with `cmdline-tools`, `platform-tools`, and an AVD or a device.
- NDK `29.0.14206865` (`sdkmanager --install "ndk;29.0.14206865"`), pinned in
  `app/build.gradle`.
- **JDK 17** on `JAVA_HOME` for Gradle 8.1.1 (a newer bundled JBR fails in
  ways that look like build configuration problems).
- `android/app/jni/SDL/` populated by `fetch_sdl2.ps1` (not committed).

## Build

```powershell
powershell -File android/fetch_sdl2.ps1   # one-time: SDL2 source into app/jni/SDL/

$env:JAVA_HOME = "<path to a JDK 17>"
$env:ANDROID_HOME = "$env:LOCALAPPDATA\Android\Sdk"
cd android
.\gradlew.bat assembleDebug               # app/build/outputs/apk/debug/app-debug.apk
.\gradlew.bat assembleRelease bundleRelease
```

A release is signed when `GAIUS_KEYSTORE` names a keystore, with
`GAIUS_KEYSTORE_PASSWORD`, `GAIUS_KEY_ALIAS` and `GAIUS_KEY_PASSWORD`; without
them `app-release-unsigned.apk` and the bundle `app-release.aab` are unsigned
(sign them with `apksigner` / `jarsigner` before installing or uploading).

## Installing, and Play Protect

An APK from outside the Play Store is "sideloaded", and Google Play Protect
checks it: it may ask to scan the app, or warn that the developer is unknown (tap
*More details*, then *Install anyway*). It does this hardest for an app signed
with a key it has never seen. The APK the release workflow builds without the
signing secrets is signed with a debug key that is new on every run, so each build
looks like a new, unknown developer (and cannot update the one before: uninstall
first, which also removes the imported game files). A release signed with one
stable key (docs/RELEASING.md, "Android signing") is recognised from the second
build on. Play Protect's verdict on a new key is not something a build can set; the
Play Store (or F-Droid) is the way to no warning at all.

## Run

```powershell
adb install -r app\build\outputs\apk\debug\app-debug.apk
adb shell am start -n org.gaius.game/org.gaius.game.GaiusActivity
adb exec-out screencap -p > screenshot.png
```

## Layout

```text
android/
  app/jni/SDL/          fetched by fetch_sdl2.ps1, gitignored -- SDL2 source, built from source
  app/jni/CMakeLists.txt        SDL's jni CMakeLists (from the SDL2 android-project template, unmodified)
  app/jni/src/CMakeLists.txt    Gaius: adds the repository's CMake project with GAIUS_GAME_LIBRARY
  app/src/main/java/org/libsdl/app/   SDL2's Java glue from the template (one marked change)
  app/src/main/java/org/gaius/game/GaiusActivity.java   the activity: libraries, the folder import
  app/src/main/AndroidManifest.xml    edited: GaiusActivity, landscape
```

The language files (`lang/`) are built into `libmain.so` (`ui/embedded_lang.hpp`),
not shipped as assets. The rest (`build.gradle`, `gradlew`, `gradle/`) is
the stock SDL2 `android-project` template, edited: namespace and application
id, `ndkVersion`, CMake instead of ndk-build, ABIs, signing.

The launcher icon is Gaius's own (`packaging/icon/make_icon.py` writes the five sizes under `app/src/main/res/mipmap-*`).

## Third-party licensing

Everything under `app/src/main/java/org/libsdl/app/` (one change, marked "Gaius"
in `SDLActivity.java`: the display cutout mode), `app/jni/CMakeLists.txt`,
`app/jni/Android.mk`, `app/jni/Application.mk`, `gradlew`, `gradlew.bat` and
`gradle/` originates from **SDL2**, distributed under the **zlib license** —
Copyright (C) 1997-2024 Sam Lantinga. That license permits redistribution in
modified form provided the origin is not misrepresented and altered versions
are marked as such; the "Layout" section above and this note serve that
purpose. SDL2's full license text ships in the source tree `fetch_sdl2.ps1`
downloads (`app/jni/SDL/LICENSE.txt`).

This is unrelated to the project's rule about original Caesar assets (see the
IP posture in the top-level `README.md`): SDL2 is freely redistributable; game assets are neither and are
never committed or bundled.
