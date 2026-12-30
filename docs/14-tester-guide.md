# Tester Guide (Desktop, Quest 3, and Steam Frame)

This guide covers building, running, and testing **Doctor Hauzer Modern/VR**
across all four target platforms. Bring your own Japanese 3DO CUE/BIN disc
image for disc-backed play, or use `--synthetic` mode for disc-free bring-up.

## 1. Prepare your disc (once on a desktop host)

```sh
python3 tools/build_project.py extract "/path/to/Doctor Hauzer (Japan).cue" --out build/disc
python3 tools/build_project.py generate --disc build/disc --out build/recomp
```

`verify-disc` checks all 366 files, the 4 AIF SHA-256 digests (`launchme`,
`sramtools`, `LMADM`, `FORMAT`), and the 3 Shift-JIS filenames (`追加MES4..6`),
and writes `build/disc/disc-manifest.json`.

## 2. Desktop (Linux x86-64 and Windows x86-64)

### Disc-free verification
```sh
cmake --preset desktop-sdl
cmake --build --preset desktop-sdl
ctest --preset desktop-sdl
```

### Disc-backed build and play
```sh
python3 tools/build_project.py build --generated build/recomp --sdl --compiler clang++ --build-dir build/desktop-disc
build/desktop-disc/hauzer_desktop --disc build/disc
```

- **First launch**: the language picker opens with **English** highlighted by
  default and **Japanese (Nihongo)** second. Pressing Enter / A selects English
  and waits for button release before forwarding input to the game.
- **Host settings**: press **L3 + R3** (both thumbsticks clicked together on VR controllers or desktop gamepad, or **F2** on keyboard) at any time to change:
  - **Language**: `ENGLISH` / `JAPANESE` (saved independently of `nvram.bin`)
  - **Upscaling**: `OFF (SHARP 1X)`, `BILINEAR 2X`, `SCALE2X (PIXEL)`, `CAS SHARPEN 2X` (default), or `CRT SCANLINE 2X`
  - **VR Mode**: `STEREO 3D VR` (1440×1440 per eye live 3D room polygons + gothic sanctuary), `CURVED CYLINDER`, or `CINEMA QUAD`
  - **Head Look**: `ON` / `OFF` (6DoF headset yaw steers in-game turning in VR)
  - **Moody Light**: `ON` / `OFF` (warm flickering 6DoF lantern light, cool moonlight shadow fill, soft highlight bloom, subtle drifting dust motes, depth fog, and horror vignette)
- **Controls**: Arrow keys / D-pad / Left Stick (Move), `Z`/`X`/`C` or South/East/West
  (3DO A/B/C), `Enter`/Start (P), `Backspace`/Back (X), `Q`/`W` or L1/R1 (L/R).
- **Saves & preferences**: stored in per-user XDG / `%APPDATA%` directories
  (`--nvram DIR` and `--prefs DIR` override them).

## 3. Meta Quest 3 (Android ARM64 OpenXR/Vulkan)

### Build and install the APK
```sh
cd android
gradle :app:assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

### Sideload your extracted disc (optional for synthetic bring-up)
Without an imported disc, the APK launches the moving 4:3 synthetic virtual
screen test pattern so you can verify OpenXR, Vulkan, recentering, and
controller actions first. To play the game:

```sh
adb shell mkdir -p /sdcard/Android/data/com.doctorhauzer.vr/files/disc
adb push build/disc/. /sdcard/Android/data/com.doctorhauzer.vr/files/disc/
```

Saves (`saves/nvram.bin`) and host preferences (`prefs/prefs.ini`) are stored
separately in app-internal storage.

### Quest 3 Controls (Touch Plus)
| Control | Action |
| --- | --- |
| Left Thumbstick | D-Pad (Up / Down / Left / Right) |
| Right A / B | 3DO A / B |
| Left X / Y | 3DO C / X (Stop/Select) |
| Left Menu | 3DO P (Start / Pause) |
| Left / Right Trigger | 3DO L / R |
| Hold Left + Right Grip | Recenter seated 4:3 virtual screen |
| Click L3 + R3 (both thumbsticks) | Open Host Settings (Language, Upscale, VR Mode, Head Look, Moody Light) |

### Diagnostics
```sh
adb logcat -s DoctorHauzerVR DoctorHauzerXR
```

## 4. Steam Frame Standalone (Linux ARM64 / SteamOS)

### Build for Linux OpenXR (`xr-linux` or `steam-frame-arm64`)
```sh
cmake --preset steam-frame-arm64 -DHAUZER_GENERATED_SOURCE="$PWD/build/recomp"
cmake --build --preset steam-frame-arm64
```

### Offline standalone launch on Steam Frame
Copy `build/steam-frame-arm64/hauzer_xr` and `tools/steam_frame_launch.sh` to the
device. Place your extracted disc in `~/.local/share/DoctorHauzer/disc` (or omit
it to run the synthetic 4:3 test pattern first), then run:

```sh
bash tools/steam_frame_launch.sh
```

- Uses the same seated 4:3 OpenXR/Vulkan virtual screen presenter, recenter
  (both grips), host settings (right thumbstick click), and Valve Index /
  Steam Frame controller bindings.
- Pass `--force-projection` if testing the projection-layer fallback path.
- If native OpenXR integration needs comparison, the Android `arm64-v8a` APK
  can also be tested under Valve's Lepton container.

## What testers should report

1. Platform, OS/runtime version, and whether running synthetic or disc-backed.
2. First-launch language picker behavior (default highlight, release-gating, persistence).
3. Seated 4:3 virtual screen clarity, recentering, and quad vs projection behavior.
4. Controller responsiveness, audio continuity, and pause/resume on dashboard or sleep.
5. Any `adb logcat` or stderr output if a stop or visual/audio glitch occurs.
