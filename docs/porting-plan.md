# Doctor Hauzer porting plan

## Scope and starting point

Deliver native Windows and Linux desktop builds with the existing SDL3 window, a standalone Quest 3 APK, and a standalone Steam Frame build. The first headset milestone is a seated, recenterable virtual screen showing the existing game output at its original aspect ratio. Tracked head movement changes the view of the screen. The in-game camera remains on the original controls. Room-scale play and stereoscopic game geometry would be separate design work.

The checkout is [`567649b`](https://github.com/vs-sr-dev/pc-doctorhauzer/commit/567649bf71b864356ac05e6e369a7ceff0283d1d) with `3dokit` at `d04785d`. The [README](../README.md) documents an MSYS2/Clang/SDL3 Windows workflow and a playable title, opening, menu, and first room, including audio and save creation. [The upstream backlog](../TODO.md) records gaps past that milestone, including Continue, the save manager, later rooms and streams, and timing and presentation differences. First-room parity is a porting milestone. Full-game release requires a complete playthrough.

The input is a locally supplied Japanese 3DO CUE/BIN matching the [documented disc layout](01-the-disc-on-the-kit.md). The checkout contains MIT-licensed tooling. Local builds need the disc filesystem at runtime and locally generated game modules linked into the executable or shared library. Keep the disc, extracted files, generated game code, save files, and binaries or APKs containing those modules out of Git and public CI artifacts. Public packages containing original material require the appropriate distribution rights. Use synthetic fixtures for shareable build and smoke-test artifacts.

## 0. Audit executable coverage before committing to a full decompilation

Upstream reports 1,109 recompiled functions in `launchme` and 199 in `sramtools`, the two game AIFs identified by its disc scan. The build also generates the OS utilities `LMADM` and `FORMAT`. Those counts describe what the recompiler discovered. The documented game-function self-test exercised 247 functions in `launchme` and 49 in `sramtools`. The [historical disc report](01-the-disc-on-the-kit.md) records six `launchme` seeds, while the [current build recipe](../README.md) supplies seven. Use all seven from the current recipe for the audit and record the results at the pinned submodule revision.

1. **Establish the executable inventory.** With the supplied disc, rescan AIFs, regenerate the four documented modules, save `report.txt` and per-module `recomp.discover --report --out` inventories, and rerun the interpreter-backed self-tests. Inspect additional program or overlay loads observed during boot and play. Cross-check unresolved or ambiguous entries against an independent disassembly for the supplied image. Prioritize indirect calls, relocation targets, jump tables, and executable code in read-write sections. Record a disposition for each unresolved target.
2. **Measure strict runtime coverage.** Replay a complete run through the ending, then cover alternate paths, each camera and menu operation, Continue and the save manager, and reachable rooms and streams. Record module loads, executed function entries, indirect transfers, and missing Portfolio calls. Preserve short input replays for failures. Run with strict handling enabled. The [runtime dispatch](../3dokit/runtime/pf_os.cpp) handles known OS traps and AIF entry cases and faults on a missing guest entry, so a passing first-room replay leaves later code paths unverified.
3. **Use the evidence to choose scope.** Complete static recompilation for any supported route that reaches untranslated code. Fix missing Portfolio calls in the runtime and host-only differences in the frontend. If new playable routes repeatedly uncover undiscovered code, or whole modules cannot be reliably translated, make a full disc-wide code and call-graph audit a prerequisite for the port. Keep the inventory and coverage gaps explicit, including unvisited paths. If the requirement is maintainable source for broad changes to gameplay, game cameras, or stereo rendering, estimate a full source-level decompilation separately. Generated function counts and successful replays serve different goals from readable, verified source.

Close this gate with a pinned coverage report, a strict replay through the ending, dispositions for unresolved reachable targets, and regression traces for failures found along the way. Desktop tooling and synthetic headset bring-up can proceed while the disc-backed audit is in progress.

## 1. Make the desktop build reproducible

- Add a project-level entry point that wraps the current Python extraction and generation steps and CMake/Ninja build. Pin the tested toolchain and Capstone dependency. Store the expected disc metadata and generation inputs in one place, including the documented `launchme` seeds and the `sramtools`, `LMADM`, and `FORMAT` modules. Separate generation on the build host from compilation for each target. Use the generated build's `TDK_EXTRA` hook for project-owned targets where it fits.
- **Windows x86-64.** Start with the documented MSYS2 MinGW64 Clang toolchain. Keep the existing keyboard and gamepad controls. Test on a clean Windows machine, including SDL3/runtime dependency packaging and UTF-8 paths with spaces. Use a per-user save path with an explicit override for existing NVRAM.
- **Linux x86-64.** Use Clang, CMake, Ninja, and SDL3, with separate headless and windowed presets. Require SDL3 when selecting the windowed preset so missing dependencies fail at configure time. Validate on a named Linux baseline and check Wayland and X11 windowing, audio, and gamepad hotplug. Keep saves in the user's application data directory.
- Exercise the three Shift-JIS disc filenames and case-insensitive guest lookups consistently across host filesystems. Decide whether to preserve a raw guest-name-to-host-path manifest after the Windows/Linux replay and import tests expose any mismatches.
- Add disc-free CI for the ARM60 interpreter, synthetic `--optest` module and native self-test, and the headless and desktop builds. Run the disc-backed suite locally or on a private runner. Use the documented `--pad` replay through the first room and compare selected guest frame hashes, guest-clock audio, and save/reload behavior. Investigate differences before updating baselines.

## 2. Extract the host interface and prove ARM64

- Use the existing [runtime targets](../3dokit/runtime/runtime.cmake) as the starting point. Move boot configuration and execution out of the `pf_main.cpp` CLI into a reusable callable target. Keep `pfboot` as the diagnostic frontend. Reuse the existing video, PCM audio, and pad boundaries in [`pf.h`](../3dokit/runtime/pf.h) and [`pf_window.cpp`](../3dokit/runtime/pf_window.cpp) for the SDL and XR frontends.
- Add cooperative pause, resume, and shutdown before embedding the core in Android. The desktop window currently uses process exit on early close. Give the session a way to stop and join the guest worker, release controller state, and flush NVRAM. Retain the existing `nvram.bin` format and test blank creation, save/reload, and interruption during a save.
- Validate Android and Linux ARM64 builds separately with the NDK Clang and a SteamOS-compatible ARM64 toolchain. Run the synthetic vectors on ARM64 before disc-backed parity. Check guest big-endian loads, fixed-width arithmetic and shifts, pointer widths, guest timers, and the host-thread scheduler. Keep the guest clock independent of headset refresh.
- Implement a shared OpenXR/Vulkan presenter using a synthetic moving test pattern before connecting the guest. Use a compositor quad where supported by the tested runtime and a projection-layer fallback if needed. Upload only new guest fields and reuse the last texture across headset frames. Use OpenXR action bindings for both controllers, with an accessible mapping for all guest buttons and recenter available from the headset.

## 3. Ship a native Quest 3 development build

- Package the Android `arm64-v8a` shared library in a Gradle/NDK APK with the OpenXR loader and activity lifecycle glue. Use Meta's native OpenXR sample as a platform reference. Stabilize loader initialization, Vulkan session creation, controller actions, and pause/resume on a physical Quest 3 before attaching the guest output. [Meta OpenXR support](https://developers.meta.com/vr/documentation/native/android/mobile-openxr/) · [Khronos Android loader guidance](https://registry.khronos.org/OpenXR/specs/1.1/loader.html)
- Start with a PC-side preparation step and a documented developer sideload/import flow. Keep the recompiled modules in the privately built APK and import the extracted disc tree separately. Stage imported files into app-specific storage, validate the expected layout, and store saves separately from imported content. Prototype an on-device picker for a later user-facing workflow and verify it on Quest. [Android Storage Access Framework](https://developer.android.com/training/data-storage/shared/documents-files)
- Validate offline cold launch, all controller actions, Japanese text, aspect ratio, sound, save persistence, recentering, and recovery after dashboard or sleep. Start profiling at 72 Hz if the runtime exposes it, which gives about 13.9 ms per display frame. Run at least 30 minutes through gameplay and FMV and record CPU/GPU frame timing, missed frames, audio underruns, and thermal trends. Tune the host presentation and audio buffers before touching guest pacing. [Meta refresh-rate guidance](https://developers.meta.com/vr/documentation/native/android/mobile-display-refresh-rate/)

## 4. Bring up Steam Frame standalone

- **Primary target.** Build a Linux ARM64 executable for SteamOS using the Linux headless and desktop work, with the shared OpenXR/Vulkan presenter and Steam Frame controller bindings. Bring up the synthetic test pattern on hardware early to verify the runtime, Vulkan device and swapchain, controller profile, and packaged library resolution.
- **Fallback if native integration stalls.** Try the shared Android ARM64 build under Lepton with Frame-specific bindings and storage paths. Verify launch, import, audio, and lifecycle in that container before adopting it. Valve also supports Windows x86 through Proton and FEX, which can serve as a diagnostic comparison. PC streaming is an additional path and has its own smoke test. [Steam Frame developer overview](https://partner.steamgames.com/doc/steamhardware/steamframe) · [Valve's standalone execution options](https://partner.steamgames.com/doc/steamhardware/steamframe/compatibility)
- Test launch from the Steam interface with the PC disconnected, then confirm the seated display, controller-only operation, suspend/resume, local saves, and sustained frame pacing on device. Use Valve's deployment and review guidance if a Steam release is in scope. [Loading games on Steam Frame](https://partner.steamgames.com/doc/steamhardware/steamframe/loadgames) · [Standalone compatibility review](https://partner.steamgames.com/doc/steamhardware/steamframe/compat)

## Optional English localization

- On first launch, show a language picker before starting the game. List **English** first and highlight it by default, with **日本語** as the second option. An immediate confirm selects English. Consume the confirm in the picker and wait for its release before forwarding input to the game. Use the same flow on all four targets, with keyboard and gamepad support on desktop and tracked-controller support on headsets.
- Save the confirmed choice in host preferences independently of the original save. On subsequent launches, start in the saved language. Let players change it under **Language** in host settings. Keep the Japanese disc-backed path as the gameplay and visual parity reference.
- Start by inventorying text surfaces and their rendering paths. Track guest-drawn menus, interaction messages, and subtitles separately from text baked into graphics or movies. The [upstream notes](../TODO.md) identify the guest subtitle font as distinct from the Portfolio font. Verify each surface on-device before deciding where to apply translations.
- Store reviewed English strings in an optional resource pack keyed by stable message or scene identifiers. Use a separate host font for English and test wrapping against the original display size. For pre-rendered video, prototype timed English subtitle overlays against the playback clock. Validate fallback to Japanese for missing entries and make an English coverage checklist before labeling the option complete.
- Check both languages on the desktop and headset frontends, including menu navigation, subtitle timing, save and Continue, and text legibility on the virtual screen. Test immediate confirmation of English with a fresh profile, relaunch with each choice saved, and verify that switching languages in settings preserves game progress.

## Acceptance and order of work

| Milestone | Evidence required |
| --- | --- |
| Executable coverage | Per-module inventory and strict disc-backed replay through the ending. Every missing target reached by a supported route is resolved and retested. Remaining unvisited paths and the decision on full decompilation are recorded. |
| Desktop baseline | Clean Windows and Linux builds, synthetic tests pass, and matching disc-backed replay through title, opening, menu, first room, and save/reload. |
| Shared core | Original CLI replay still passes, ARM64 synthetic vectors match, and the host can pause, resume, and stop without dropping input or corrupting saves. |
| Quest 3 | Locally built APK runs offline on-device and meets the first-room, lifecycle, input, audio, save, and frame-pacing checks. |
| Steam Frame | On-device standalone build passes the same checks and launches with no PC connection. Record the execution path and runtime versions in the test report. |
| Full playthrough | Complete the game and verify all reachable rooms and streams, Continue and save management, and representative camera, audio, and timing behavior on all targets. Track any missing guest OS behavior with reproducible input traces. |

Start with the desktop build entry point and the executable coverage audit. Extract the host interface and run ARM64 vectors once the desktop replay is reproducible. Begin the Steam Frame synthetic runtime check as soon as hardware is available. Bring up Quest 3 and Frame against the same interface. The supplied disc and both physical headsets are needed for the corresponding acceptance checks.

## Checks performed for this plan

The Linux x86-64 checkout passed all eight ARM60 interpreter known-answer tests. The ARM and Portfolio runtime, CLI, and SDL window compiled with Clang 21 and SDL 3.2.28. After building Capstone 5.0.6 from its upstream source, the native synthetic C++ self-test also passed all 10,580 vectors.

The project-level `desktop-headless` and `desktop-sdl` presets pass the synthetic tests on Linux x86-64, including Portfolio boot and a 1,000-operation allocator run. The SDL preset also passed startup and shutdown with dummy video and audio. The headless tests passed AddressSanitizer and UndefinedBehaviorSanitizer with leak detection disabled because LeakSanitizer cannot run under this sandbox. The existing generated-source option was checked with an independently generated synthetic project. Windows and real desktop display testing are pending.

The repeat check passed all five headless tests, all six SDL tests with dummy drivers, and all five sanitized headless tests with leak detection disabled. The available native binaries contain only the synthetic test module. The gameplay checks below run in headless Opera, which discards audio samples.

The synthetic headless runtime cross-compiled with Android NDK r29 for `arm64-v8a` at API level 29. A physical Quest 3 reporting Android API level 34 passed all 10,580 native recompiler vectors, synthetic boot, and a 1,000-operation allocator run. [Quest smoke test instructions](../HANDOFF.md#run-the-quest-3-synthetic-smoke-tests)

The shared host core (`hauzer_core`), desktop SDL3 frontend (`hauzer_desktop`), and OpenXR/Vulkan virtual screen presenter (`hauzer_xr_presenter` / `hauzer_xr`) are implemented and verified:
- `tools/build_project.py verify-disc --disc build/disc` verified all 366 disc files, all 4 AIF SHA-256 digests, and all 3 Shift-JIS filenames (`追加MES4..6`), generating `disc-manifest.json`.
- `desktop-sdl` preset passed 9/9 tests (`hauzer_core_unit_tests`, `xr_presenter_unit_tests`, `arm60_known_answers`, `arm60_native_vectors`, `audit_tools_checks`, `desktop_boot_smoke`, `desktop_allocator_smoke`, `desktop_window_smoke`, `hauzer_desktop_synthetic_smoke`).
- `xr-linux` preset passed 7/7 tests (`hauzer_core_unit_tests`, `xr_presenter_unit_tests`, and all 5 toolkit/audit tests).
- Disc-backed `hauzer_desktop` built with all 4 expanded game modules passed all 1,263 self-test functions (16,304 vectors, 0 failures), booted `FORMAT` -> `LMADM` -> `launchme`, formatted `nvram.bin`, rendered 20 frames, and shut down cooperatively (`exit(0)`) without `std::_Exit`.
- Android `arm64-v8a` cross-compilation with NDK r29 built `libhauzer_core.a` and `libhauzer_xr_presenter.a`, and the Quest 3 Gradle/NDK APK project is scaffolded under `android/`.
- On physical Quest 3 (`eureka`, Android API 34, `arm64-v8a`):
  - `tools/quest_smoke.sh` passed all 10,580 synthetic vectors, synthetic boot, and the 1,000-operation allocator run.
  - `test_hauzer_core` and `test_xr_presenter` passed natively on Quest 3 ARM64 (cooperative pause/resume/stop, first-launch English-default language picker, localization pack, 4:3 seated recentering, texture upload deduplication, dual-controller mapping).
  - Expanded disc-backed `selftest` passed all **1,263 functions / 16,304 vectors (0 failures)** across `format` (150), `launchme` (4,460), `lmadm` (304), `optest` (10,580), and `sramtools` (810) natively on Quest 3 ARM64.
  - Disc-backed `pfboot --boot` through `FORMAT` → `LMADM` → `launchme` → title → opening → menu → prologue → first room (`room001.bin`, 1,200,000 OS calls) matched Linux x86-64 **byte-for-byte** on `nvram.bin`, full 44.1 kHz stereo `audio.wav`, and every sampled video frame (`vbl000400`, `vbl002400`, `vbl004400`, `vbl006400`, `vbl008400`, `vbl011500`, `vbl014500`, `vbl017500`).
  - Built and installed `android/app/build/outputs/apk/debug/app-debug.apk` (9.5 MB, `arm64-v8a`, Gradle 8.11.1, Android NDK r29, `org.khronos.openxr:openxr_loader_for_android:1.1.43`, AAudio 44.1 kHz stereo) onto the physical Quest 3. Verified both synthetic fallback launch and disc-backed launch (`/sdcard/Android/data/com.doctorhauzer.vr/files/disc`): `xrInitializeLoaderKHR`, `xrCreateInstance` (Meta `/odm/etc/openxr/1/active_runtime.aarch64.json`), Vulkan + OpenXR session creation (3 `VK_FORMAT_R8G8B8A8_SRGB` swapchain images), and `XR_SESSION_STATE_IDLE` transition succeeded with zero crashes.
- See [docs/14-tester-guide.md](14-tester-guide.md) for desktop, Quest 3, and Steam Frame tester instructions. Physical Windows x86-64 display run, physical Steam Frame hardware run, and 30-minute in-headset Quest 3 comfort/thermal soak remain for testers.

The CUE/BIN in `Original Media/Doctor Hauzer (Japan).zip` passed the archive and disc-copy checks. The disc has 366 files, including 36 with AIF headers. The two game AIFs produced 1,112 `launchme` and 199 `sramtools` function entries, with zero discovery problems. Using six or seven seeds produced the same set of `launchme` entry addresses on the pinned toolkit. An instruction cross-check over every unique word marked as code by discovery found agreement with Capstone on all 44,951 words in `launchme` and all 14,037 in `sramtools`, with zero ARMv3 refusals. This measures decoding agreement over the discovered code. The function inventories and tool output are in the ignored `build/coverage-audit/reports/` directory. Strict gameplay coverage and headset acceptance are pending.

## Independent function-entry comparison

Ran Ghidra 12.2 Headless on the two game AIFs and the two boot utilities. The raw imports used the linked base of zero, bytes through the AIF relocation stub, and only the boot entry targets read from each AIF header. Ghidra's closest big-endian ARM mode is ARMv4. The guest is ARMv3, so use the ARM60 decoder to check candidate instructions. The local scripts export function addresses and reference metadata. [Ghidra Headless Analyzer](https://github.com/NationalSecurityAgency/ghidra/blob/master/Ghidra/RuntimeScripts/support/analyzeHeadlessREADME.md) · [3DO AIF format](https://3dodev.com/documentation/file_formats/sdk/3do_aif_header)

| AIF image | 3dokit entries | Ghidra entries | Shared entries | 3dokit only | Ghidra only |
| --- | ---: | ---: | ---: | ---: | ---: |
| `launchme` | 1,112 | 1,002 | 980 | 132 | 22 |
| `sramtools` | 199 | 178 | 161 | 38 | 17 |
| `LMADM` | 65 | 75 | 57 | 8 | 18 |
| `FORMAT` | 35 | 48 | 30 | 5 | 18 |

Of the 75 Ghidra-only entries, 27 occur in the AIF header, two are unconditional branch targets within existing 3dokit function bodies, and 45 had no incoming Ghidra reference. The remaining entry, `sramtools+0x400`, has data and parameter references. No Ghidra-only entry had a direct call from discovered 3dokit code or matched a relocation value. The static evidence does not establish whether the unreferenced candidates or the `sramtools` pointer are reached by indirect execution. Keep them open for the runtime audit.

The historical 3dokit revision `5d23270` reproduced 1,109 `launchme` entries with the historical six seeds and found 1,110 with seven. The pinned revision `d04785d` found 1,112 with either seed set. It preserved all entries found by the historical seven-seed run and added two. The pinned revision also added one entry each in `LMADM` and `FORMAT`; the `sramtools` entry set was identical.

The detailed comparisons, incoming-reference tables, and headless logs are under the ignored `build/coverage-audit/reports/` directory. The Ghidra import and export scripts are under `build/coverage-audit/ghidra-scripts/`. The original-disc ending and save-manager paths now have Opera reference traces. The unresolved candidates still need to be assessed against strict native runtime replays.

The [expanded function inventory](11-expanded-function-inventory.md) records the later static review of the Ghidra candidates, the additional ARM routines it found, and coverage across all saved Opera address sets.

## Original-disc runtime trace

The replacement BIOS files passed MAME's Japanese FZ-10 ROM verification. MAME's program-counter samples were identical with and without the disc mounted in a 15-second smoke run. [MAME Lua scripting](https://docs.mamedev.org/luascript/index.html) provided the samples, which did not establish that MAME had entered the game.

The [Opera emulator core](https://github.com/libretro/opera-libretro) at `ad9d717`, using the supplied stock Japanese FZ-1 BIOS and Kanji ROM, entered the game. A local, headless harness located the loaded `launchme` image using three matching code windows and recorded guest instruction addresses within that image. The scripted run reached the title, opening, menu, prologue, and first room. It recorded 21,366 unique addresses and hit 618 of 1,112 3dokit entry addresses. Four executed addresses outside the 3dokit code map belong to the AIF header. All other observed addresses in the image fell within the known static code map.

Separate input schedules opened Operation, opened Continue with five empty slots, and saved the first-room state into slot 1 through the inventory. A fresh Opera process loaded a copy of that NVRAM and used Continue to restore the first room from slot 1. The first-room and reload traces together recorded 22,251 distinct instruction addresses and hit 637 of 1,112 3dokit entry addresses. The same four AIF header instructions were the only observed addresses outside the static code map. The three runs targeting `sramtools` (Operation, empty Continue, and inventory save) did not observe a loaded image for that utility.

A repeatable input schedule restored the first-room emulator checkpoint and entered the second room. The CD read trace covered all 145 sectors of one disc copy of `room002.bin`, and the rendered frame showed the new room. The combined runtime inventory now contains 22,834 distinct instruction addresses and hits 656 of 1,112 3dokit entry addresses. Only the four known AIF header instructions fell outside the static code map. [Doctor Hauzer walkthrough](https://gamefaqs.gamespot.com/3do/584340-doctor-hauzer/faqs/2610)

Three more replays collected and used the clock key, crossed the pit room by its side door, and moved the flower to open the passage through the painting. The CD trace read all sectors of one copy of each destination room file.

| Destination file | Disc copy start sector | Sectors read |
| --- | ---: | ---: |
| `room003.bin` | 111,272 | 119 of 119 |
| `room005.bin` | 111,578 | 129 of 129 |
| `room006.bin` | 111,433 | 102 of 102 |

The combined traces through the room 006 checkpoint cover 24,417 unique `launchme` instruction addresses and 696 of 1,112 discovered entries. A separate room 003 pit replay reached Game Over and increased the combined totals to 24,636 addresses and 712 entries.

The next replay collected the red key, map, and diary in room 006, then used the corridor switch in room 003 to return to room 002. A separate replay used the red key and read all 154 sectors of `room007.bin` starting at sector 109,587. The cumulative inventory contains 25,171 instruction addresses and 719 entries. The four known AIF header instructions remain the only observed addresses outside the 3dokit code map.

The furniture and hallway replays read all 135 sectors of `room004.bin` starting at sector 109,419 and all 95 sectors of `room009.bin` starting at sector 119,405. An idle trace from the room 004 checkpoint reproduced the boulder collision. The combined route and alternate branches cover 25,349 `launchme` instruction addresses and 723 discovered entries. The four AIF header instructions remain the only exceptions to the static code map.

A muted headless rerun matched all seven recorded room-transition instruction and sector traces through room 009 and matched its final frame byte for byte. Fresh boot, saving to slot 1, Continue in a new process, and low-storage recovery matched their recorded outputs. From room 009, one replay opened the locked door and reached the kitchen in room 010. Its trace read all 115 sectors of `room010.bin` starting at sector 119,117. A subsequent replay collected the brass key from the cupboard. A separate replay flooded the bathroom and returned to the menu. The combined inventory now covers 25,750 instruction addresses and 736 discovered entries, with the same four AIF header instructions outside the map.

The oil-can replay read all 156 sectors of `room011.bin` starting at sector 118,788. A separate replay fell into the pit and reloaded an earlier room 004 save. A successful route crossed the table bridge, collected the axe, crossed back, and returned to the room 004 alcove. Its final transition read all 135 sectors of `room004.bin` starting at sector 109,419. The repeated runs matched their recorded instruction and sector traces and final frames byte for byte. The combined traces cover 25,813 instruction addresses and 737 discovered entries. The four AIF header instructions remain the only addresses outside the map.

An adjusted bridge replay started from the oil-can checkpoint, collected the axe, and returned to the room 004 alcove. Inventory snapshots from that checkpoint verified the brass key, oil can, and axe together. A final replay advanced from the alcove into the main hallway and saved `oil-path-hall.state`. The new traces preserved the combined coverage totals of 25,813 instruction addresses and 737 discovered entries.

The segmented original-disc replay continued from that hallway through the upstairs rooms and archive, then took the tunnel cart to room 303. It used the framed portrait in the final encounter and played the escape and epilogue through the terminal `END` screen. A fresh run of the final encounter matched its instruction and sector traces and all five checked snapshots byte for byte. A second capture of `END` also matched byte for byte. The cumulative report covers 26,474 `launchme` instruction addresses and 763 of 1,112 discovered entries. The four AIF header instructions are the only addresses outside the code map. The coverage report, address set, and checkpoints are listed in the [handoff](../HANDOFF.md#resume-the-runtime-audit).

The repeated Continue trace restored the first room and read none of the 34 sectors of `sramtools`. The static reference to its pathname at `launchme+0x1368` marks the upper boundary of the preceding NVRAM pathname. The backward loads copy that preceding pathname.

A synthetic NVRAM volume with 128 bytes free triggered the boot warning. Pressing X launched `sramtools` and read all 34 sectors at sector 125,718. The replays verified cancel, deletion of the synthetic filler, recovery of approximately 31 KiB of free space, exit to the title, and creation of a new game save file. Their combined trace covers 5,175 addresses and 121 of 199 discovered utility entries. Only the four AIF header instructions fell outside its static code map. The updated audit runner recorded `launchme` unloading and remapping on the transition.

The address sets and run logs are in `build/coverage-audit/reports/`. The controller schedules and local emulator checkpoints are in `build/coverage-audit/opera-run/`. See the [handoff](../HANDOFF.md#resume-the-runtime-audit) for the replay commands and latest checkpoint.
