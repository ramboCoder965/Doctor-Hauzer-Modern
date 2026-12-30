# Text Surfaces and Optional English Localization

This document records the text surface inventory, first-launch language picker
contract, and localization coverage checklist for Doctor Hauzer Modern/VR.

## First-launch language picker contract

Implemented in [hauzer_prefs.h](../src/core/hauzer_prefs.h) and
[hauzer_prefs.cpp](../src/core/hauzer_prefs.cpp), shared across desktop (SDL3)
and VR (OpenXR/Vulkan):

1. On first launch (when `prefs.ini` has no saved `language`), the picker opens
   before forwarding input to the guest game.
2. **English** is listed first (index `0`) and highlighted by default;
   **Japanese (Nihongo)** is listed second (index `1`).
3. An immediate confirm selects **English**.
4. Confirming enters `WaitingForRelease`, consuming the confirm input and
   blocking all game input until every navigation/confirm button is released.
5. The choice is stored in `prefs.ini` independently of `nvram.bin`.
6. Players can reopen the picker from host settings (`F2` on desktop, right
   thumbstick click in XR) without altering game saves or progress.

## Text surface inventory

| Surface | Rendering path | Assets / code | English localization strategy |
| --- | --- | --- | --- |
| First-launch & host settings UI | Host RGB24 overlay (`draw_text_rgb24`) | `src/core/hauzer_prefs.cpp` | Native host ASCII 8x8 bitmap font; identical on desktop, Quest 3, and Steam Frame. |
| In-game subtitles & room messages | Guest custom font renderer | `OrgData/font/fontNew.bin`, `OrgData/mes/` (including the 3 Shift-JIS `追加MES4..6` files) | Resource pack (`assets/localization/en.tsv`) keyed by stable message/scene IDs with automatic fallback to Japanese. |
| Portfolio system dialogs / error boxes | GRAPHIX folio `DrawChar` / `DrawText8` | `3dokit/runtime/pf_font.cpp` | Keep original Japanese path as parity reference; host overlay or folio hook when reached. |
| Title screen, menu graphics & copyright | Baked 3DO cel / image assets | `CopyRight.img`, menu cels | Keep original graphics as visual parity reference; provide translated menu labels in `en.tsv`. |
| Pre-rendered FMV streams (`OrgData/stream/`) | Cinepak / stream playback clock | `SUB` entries in `assets/localization/en.tsv` | Timed English subtitle overlay queried via `LocalizationPack::subtitle_at(stream_id, elapsed_sec)`. |

## Verification checklist

- [x] Fresh profile highlights English by default (`hauzer_core_unit_tests`).
- [x] Immediate confirm selects English, persists `language=en`, and waits for release before forwarding input (`hauzer_core_unit_tests`).
- [x] Relaunch with saved preference skips the first-launch picker (`hauzer_core_unit_tests`).
- [x] Switching languages in host settings preserves `nvram.bin` byte-for-byte (`hauzer_core_unit_tests`).
- [x] Missing translation keys fall back to Japanese (`hauzer_core_unit_tests`).
- [x] Timed stream subtitles resolve against elapsed playback seconds (`hauzer_core_unit_tests`).
- [ ] Full review of all 33 rooms' `OrgData/mes/` strings and FMV subtitle timestamps.
- [ ] On-device legibility check on physical Quest 3 and Steam Frame virtual screens.
