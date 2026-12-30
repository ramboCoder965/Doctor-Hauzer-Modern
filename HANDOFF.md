# Doctor Hauzer VR handoff

Run commands from the checkout root. The upstream base is `vs-sr-dev/pc-doctorhauzer` at `567649b`, with the `3dokit` submodule pinned at `d04785d`. The work is on `main`. The publishing destination is the `modern` remote, `ramboCoder965/Doctor-Hauzer-Modern`. See the [porting plan](docs/porting-plan.md) for decisions and validation details.

## Project decisions

- Target native Windows and Linux desktop builds, a standalone Quest 3 Android ARM64 build, and a standalone Steam Frame Linux ARM64 build. The first headset milestone uses a seated virtual screen.
- On first launch, show **English** first and highlight it by default, with **日本語** second. An immediate confirm selects English. Consume that input and wait for release before forwarding controls to the game. Save the choice in host preferences, allow changes in settings, and keep it independent of game saves. Implemented in [hauzer_prefs.h](src/core/hauzer_prefs.h) and [hauzer_prefs.cpp](src/core/hauzer_prefs.cpp), shared by the desktop and XR frontends, with starter English resource pack in [en.tsv](assets/localization/en.tsv) and text surface inventory in [docs/13-text-surfaces-and-localization.md](docs/13-text-surfaces-and-localization.md).
- Keep the supplied archive, BIOS files, extracted programs, generated game artifacts, emulator saves and checkpoints, and audit output local. The checkout ignores `build/`. The original archive and BIOS are in the sibling `Original Media` directory.

## Build and test entry points

- **Project build wrapper**: [tools/build_project.py](tools/build_project.py) wraps disc extraction (`extract`), disc validation & Shift-JIS manifest generation (`verify-disc`), host-side expanded module generation (`generate`), and CMake/Ninja compilation (`build`).
- **Shared host core**: `hauzer_core` ([src/core/hauzer_session.h](src/core/hauzer_session.h), [src/core/hauzer_prefs.h](src/core/hauzer_prefs.h)) provides cooperative pause/resume/stop (no `std::_Exit`), per-user save and preference paths, the first-launch language picker, and synthetic test pattern mode.
- **Desktop SDL3 frontend**: `hauzer_desktop` ([src/desktop/hauzer_desktop.cpp](src/desktop/hauzer_desktop.cpp)) uses `hauzer_core`, supports `F2` host settings language switching without touching `nvram.bin`, and passed both synthetic and disc-backed cooperative boot/shutdown smoke tests.
- **Shared OpenXR/Vulkan presenter**: `hauzer_xr_presenter` ([src/xr/xr_presenter.h](src/xr/xr_presenter.h), [src/xr/xr_screen_math.h](src/xr/xr_screen_math.h)) implements a 4:3 seated recenterable virtual screen with quad-layer preference, projection fallback, lazy texture upload on new guest fields, and dual-controller Quest 3 / Steam Frame bindings.
- **Quest 3 Android ARM64 project**: Gradle/NDK `arm64-v8a` project under [android/](android/app/build.gradle) packaging `hauzer_core`, `hauzer_xr_presenter`, OpenXR Android loader 1.1.43, Vulkan quad swapchain, AAudio 44.1 kHz stereo output, NativeActivity lifecycle glue, and separated disc/saves/prefs storage. Built and verified on physical Quest 3 (`app-debug.apk` installed and launched cleanly with Meta's OpenXR runtime and 3 SRGB Vulkan swapchain images).
- **Steam Frame Linux ARM64 target**: `steam-frame-arm64` and `xr-linux` presets in [CMakePresets.json](CMakePresets.json) with standalone launcher [tools/steam_frame_launch.sh](tools/steam_frame_launch.sh) and tester instructions in [docs/14-tester-guide.md](docs/14-tester-guide.md).
- **Disc-free CI**: [.github/workflows/ci.yml](.github/workflows/ci.yml) runs Linux x86-64 and Windows x86-64 MSYS2/Clang synthetic builds and tests.

## How 3dokit is used

`3dokit` is the core analysis toolkit. Its disc reader verifies and reads the original CUE/BIN, its AIF parser identifies executable images, and its ARM60 decoder and `recomp.discover` generate the function inventories. Capstone 5.0.6 cross-checks ARMv3 decoding. Ghidra 12.2 adds a separate static inventory, and the instrumented Opera emulator records reached addresses and CD sectors from the original game. The static recompiler's native synthetic self-test passed all 10,580 vectors.

| Image | 3dokit entries |
| --- | ---: |
| `launchme` | 1,112 |
| `sramtools` | 199 |
| `LMADM` | 65 |
| `FORMAT` | 35 |

The Opera traces verified boot, the title and opening, the first room, save to slot 1, Continue from the saved NVRAM in a fresh process, and a repeatable route into the second room. The second-room run read all 145 sectors of one copy of `OrgData/room/room002.bin`. Combined, the traces cover 22,834 unique `launchme` instruction addresses, including 656 of the 1,112 discovered entry addresses. The only executed addresses outside the static code map are the four known AIF header instructions.

## Resume the runtime audit

Run `python3 tools/audit_function_inventory.py --output-dir build/coverage-audit/reports`
to verify the complete expanded static map and regenerate the four function
tables, or `--print-specs build/disc` to feed all 1,672 discovered entries
into `3dokit.recomp`. The [expanded inventory](docs/11-expanded-function-inventory.md)
records 1,247 `launchme`, 296 `sramtools`, 80 `LMADM`, and 49 `FORMAT`
entries (66,090 recompiled ARM instructions, 0 unresolved static targets),
passing all 1,263 self-test functions (16,304 vectors, 0 failures) in
`build/recomp-build/selftest`. The totals below describe the earlier
route-specific audits against the original map.

Use `--trace-indirect` with a rebuilt Opera core to collect branch
destinations. The [indirect transfer audit](docs/12-indirect-transfers.md)
lists observed targets and the remaining sites.

The original-disc route reached `END` in Opera. The continued route from the room 004 hallway uses the checkpoint chains below. The cumulative report covers 26,474 unique `launchme` instruction addresses and 763 of 1,112 discovered entries, with only the four AIF header instructions outside the static code map.

The Opera route uses the clock key in room 002, crosses room 003, and opens the passage through the painting in room 005. From room 006 it collects the red key, map, and diary. A switch provides a return route through room 003 into room 002, where the red key opens room 007. Moving the furniture reveals the exit into room 004. The route reaches the bathroom in room 009 before the boulder arrives, unlocks the bathroom door, and continues to the kitchen in room 010. It then crosses the bridge in room 011, collects the axe, and returns to room 004. Up to that checkpoint, the route and its pit, boulder, and flood branches cover 25,813 unique `launchme` instruction addresses and 737 discovered entries.

Local paths are relative to the checkout. They should remain available when chat context is cleared.

| Path under `build/coverage-audit/` | Purpose |
| --- | --- |
| `opera-run/ending-end.state` and `opera-run/ending-end-1800.ppm` | Terminal original-disc checkpoint and snapshot showing `END`. |
| `reports/opera-through-ending-coverage.txt` and `reports/opera-through-ending-launchme-offsets.tsv` | Cumulative coverage through the original-disc ending. |
| `reports/opera-through-underground-white-coverage.txt` and `reports/opera-through-underground-white-launchme-offsets.tsv` | Coverage through descent behind the fireplace and pickup of the bone key. |
| `reports/opera-through-dart-coverage.txt` and `reports/opera-through-dart-launchme-offsets.tsv` | Coverage through the dart switch and return to room 201. Includes a separate dart Game Over branch. |
| `reports/opera-through-blades-entry-coverage.txt` and `reports/opera-through-blades-entry-launchme-offsets.tsv` | Coverage through the bedroom barrier, red key, and room 205 entry. |
| `reports/opera-through-dark-passage-coverage.txt` and `reports/opera-through-dark-passage-launchme-offsets.tsv` | Coverage through the candlestick and lighter sequence in room 212. |
| `opera-run/dark-lit.state` | Checkpoint in the illuminated passage after removing the boards and lighting the candlestick. |
| `opera-run/archive-entry.state` | Checkpoint in room 012 after descending the library ladder with the candlestick, shotgun, crowbar, and lighter. |
| `reports/opera-through-archive-entry-coverage.txt` and `reports/opera-through-archive-entry-launchme-offsets.tsv` | Combined address set through the room 012 entrance, including branches to room 207 and the upstairs spikes. |
| `opera-run/oil-path-hall.state` | Latest continuation checkpoint in the main room 004 hallway, with the oil can, axe, and brass key. |
| `opera-run/oil-path-exit.state` | Checkpoint in the room 004 alcove immediately after crossing back with all three items. |
| `reports/opera-through-room011-oil-return-coverage.txt` and `reports/opera-through-room011-oil-return-launchme-offsets.tsv` | Combined coverage including the replay with the oil can and axe on the same route. |
| `opera-run/verify-r11-exit-door300.state` | Continuation checkpoint in the room 004 alcove after returning across the bridge with the axe. |
| `opera-run/room004-axe-inventory-items-input.json` | From `verify-r11-exit-door300.state`, open the inventory and highlight the axe at frame 795. Replay for 2,220 frames. |
| `opera-run/room011-axe-acquired.state` | Checkpoint on the far side of the room 011 pit, after taking the axe. |
| `opera-run/room011-axe-acquired-input.json` | 360-frame replay from `r11-axe104.state` that confirms the axe pickup. |
| `opera-run/room010-oil-and-exit.state` and `opera-run/room010-oil-and-exit-input.json` | 10,920-frame replay from `room010-brass-key.state` into room 011 with the oil can. |
| `opera-run/room011-bridge-input.json` | Separate 11,650-frame failure branch from `room010-oil-and-exit.state`. The player falls, returns to the title, and reloads an earlier save in room 004. |
| `reports/opera-through-room011-return-coverage.txt` and `reports/opera-through-room011-return-launchme-offsets.tsv` | Combined coverage through the room 011 return to the hallway, including the pit failure. |
| `opera-run/room010-brass-key.state` | Checkpoint after taking the brass key in room 010. |
| `opera-run/room010-brass-key-input.json` | Brass key replay. Run 2,380 frames from `room004-kitchen.state`. |
| `opera-run/room004-kitchen.state` | Checkpoint at entry to room 010. |
| `opera-run/room009-unlock-input.json` and `opera-run/room004-kitchen-input.json` | Replays from the bathroom to the hallway, then to the kitchen. |
| `opera-run/room009-water-input.json` | Flood branch. Replay for 6,740 frames from `room004-alcove.state`. |
| `opera-run/room004-alcove.state` | Checkpoint at entry to the bathroom in room 009. |
| `opera-run/room007-exit-input.json` and `opera-run/room004-alcove-input.json` | Replays into rooms 004 and 009. |
| `opera-run/room007-exit.state` | Checkpoint in room 004. Run 3,700 frames with no pad input to replay the boulder collision. |
| `opera-run/room002-red-door.state` | Checkpoint at entry to room 007. |
| `opera-run/room005-exit.state` | Checkpoint at entry to room 006. |
| `opera-run/room006-switch-loop-input.json` | 28,470-frame replay from `room005-exit.state` through the switch and back to room 002. Its checkpoint is `room006-switch-loop.state`. |
| `opera-run/room002-red-door-input.json` | 4,115-frame replay from `room006-switch-loop.state` through the locked door to room 007. |
| `opera-run/room002-exit-input.json`, `room003-exit-input.json`, and `room005-exit-input.json` in `opera-run/` | Replays for the route from room 002 to 006. |
| `opera-run/room003-pit-input.json` | Separate Game Over branch. Replay for 1,450 frames from `room002-exit.state`. |
| `reports/opera-through-room010-key-coverage.txt` and `reports/opera-through-room010-key-launchme-offsets.tsv` | Coverage summary and combined address set through the brass key in room 010. |
| `reports/opera-room006-coverage.txt` and `reports/opera-through-room006-room-reads.tsv` | Earlier coverage summary and room file reads. |
| `reports/opera-through-room006-launchme-offsets.tsv` | Earlier combined baseline, including the pit branch. |
| `opera-run/room002.state` | Tested continuation checkpoint after entering room 002. |
| `opera-run/first-room.state` and `opera-run/room002-input.json` | Starting checkpoint and recorded controller sequence into room 002. |
| `opera-run/log.so` | Logger loaded by the [tracked headless driver](tools/audit_opera.py). |
| `opera-run/compare-execution.py` | Compares runtime instruction addresses with `3dokit` and Ghidra metadata. Use the [tracked summary tool](tools/summarize_audit.py) to merge address sets and map disc reads to room files. |
| `reports/opera-room002-coverage.txt` and `reports/opera-room002-sectors.tsv` | Second-room coverage summary and disc sector evidence. |
| `reports/opera-through-room002-launchme-offsets.tsv` | Combined baseline before the later room replays. |
| `reports/function-comparison.txt` and `reports/ghidra-candidate-triage.txt` | Static comparison and reference evidence for unresolved candidates. |

These commands replay the route from the existing room 002 checkpoint.

```sh
run="$PWD/build/coverage-audit/opera-run"
tag="replay-$(date +%s)-$$"
export PYTHONIOENCODING=utf-8
python3 tools/audit_opera.py \
  --frames 9880 --tag "$tag-room002-exit" \
  --load-state "$run/room002.state" --save-state "$run/$tag-room002-exit.state" \
  --pad "$run/room002-exit-input.json" --snapshots 9879
python3 tools/audit_opera.py \
  --frames 1450 --tag "$tag-room003-exit" \
  --load-state "$run/$tag-room002-exit.state" --save-state "$run/$tag-room003-exit.state" \
  --pad "$run/room003-exit-input.json" --snapshots 1449
python3 tools/audit_opera.py \
  --frames 9650 --tag "$tag-room005-exit" \
  --load-state "$run/$tag-room003-exit.state" --save-state "$run/$tag-room005-exit.state" \
  --pad "$run/room005-exit-input.json" --snapshots 9649
python3 tools/audit_opera.py \
  --frames 28470 --tag "$tag-room006-switch-loop" \
  --load-state "$run/$tag-room005-exit.state" --save-state "$run/$tag-room006-switch-loop.state" \
  --pad "$run/room006-switch-loop-input.json" --snapshots 28469
python3 tools/audit_opera.py \
  --frames 4115 --tag "$tag-room002-red-door" \
  --load-state "$run/$tag-room006-switch-loop.state" --save-state "$run/$tag-room002-red-door.state" \
  --pad "$run/room002-red-door-input.json" --snapshots 4114
python3 tools/audit_opera.py \
  --frames 15780 --tag "$tag-room007-exit" \
  --load-state "$run/$tag-room002-red-door.state" --save-state "$run/$tag-room007-exit.state" \
  --pad "$run/room007-exit-input.json" --snapshots 15779
python3 tools/audit_opera.py \
  --frames 1650 --tag "$tag-room004-alcove" \
  --load-state "$run/$tag-room007-exit.state" --save-state "$run/$tag-room004-alcove.state" \
  --pad "$run/room004-alcove-input.json" --snapshots 1649
python3 tools/audit_opera.py \
  --frames 3820 --tag "$tag-room009-unlock" \
  --load-state "$run/$tag-room004-alcove.state" --save-state "$run/$tag-room009-unlock.state" \
  --pad "$run/room009-unlock-input.json" --snapshots 3819
python3 tools/audit_opera.py \
  --frames 4270 --tag "$tag-room004-kitchen" \
  --load-state "$run/$tag-room009-unlock.state" --save-state "$run/$tag-room004-kitchen.state" \
  --pad "$run/room004-kitchen-input.json" --snapshots 4269
```

Each test starts with fresh NVRAM unless it restores a checkpoint or you pass `--load-nvram` to seed the run from an existing Opera save. Tags are unique so a repeated command cannot overwrite the prior run. Input intervals use zero-based frame indices and exclude the end frame.

These commands build the Linux audit core in a fresh workspace.

```sh
audit="$PWD/build/coverage-audit"
core="$audit/tools/opera-libretro"
mkdir -p "$audit/tools" "$audit/opera-run"
git clone https://github.com/libretro/opera-libretro.git "$core"
git -C "$core" checkout --detach ad9d717a44076282f059830ddf52f716bbd844d2
git -C "$core" apply --unidiff-zero "$PWD/tools/opera-audit.patch"
make -C "$core"
cc -shared -fPIC tools/opera_audit_log.c -o "$audit/opera-run/log.so"
```

Put the local CUE/BIN in `build/coverage-audit/media/` and the extracted AIF files in `build/coverage-audit/inputs/` as `launchme` and `sramtools`. The instrumented core records addresses and sector numbers.

Use the verified stock Japanese FZ-1 BIOS pair `panafz1j.bin` and `panafz1j-kanji.bin` from `Original Media/BIOS` for Opera. MAME verified the Japanese FZ-10 pair, but its smoke test did not establish game execution.

Replay the successful room 011 sequence from `r11-trueeast118.state`. Run each row as a separate `audit_opera.py` invocation, saving its output checkpoint for the next row. Each schedule is under `opera-run/` with the suffix `-input.json`.

| Schedule | Frames | Result |
| --- | ---: | --- |
| `r11-north95` | 3,800 | Positions the table across the pit. |
| `r11-cross` | 3,150 | Crosses the bridge. |
| `r11-axe104` | 1,650 | Opens the axe pickup prompt. |
| `r11-back720` | 1,240 | Confirms the pickup and backs away from the cupboard. |
| `r11-return-strafe410` | 3,080 | Lines up with the table and crosses back. |
| `r11-exit-door300` | 1,750 | Returns to the room 004 alcove. |

To replay the route with the oil can, start from `room010-oil-and-exit.state`. Run each row with `tools/audit_opera.py`, passing the previous checkpoint to `--load-state` and saving the next checkpoint as the output tag plus `.state`. The schedules are under `opera-run/` with the suffix `-input.json`. Use a fresh prefix on the output tags when repeating the replay.

| Output tag | Schedule | Frames | Result |
| --- | --- | ---: | --- |
| `oil-align-103` | `oil-align-103` | 4,700 | Lines up beside the table after entering room 011 with the oil can. |
| `oil-r11-north95` | `r11-north95` | 3,800 | Rotates the table toward the pit. |
| `oil-cross-left29` | `oil-cross-left29` | 3,300 | Corrects the heading and pushes the table across the pit. |
| `oil-path-cross` | `r11-cross` | 3,150 | Crosses the bridge. |
| `oil-path-axe` | `r11-axe104` | 1,650 | Opens the axe pickup prompt. |
| `oil-path-back` | `r11-back720` | 1,240 | Takes the axe and backs away from the cupboard. |
| `oil-path-return` | `r11-return-strafe410` | 3,080 | Crosses back over the bridge. |
| `oil-path-exit` | `r11-exit-door300` | 1,750 | Returns to the room 004 alcove. |
| `oil-path-hall` | `r004-after-axe-hall` | 1,300 | Walks out of the alcove into the main hallway. |

The added movement schedules are `[[25,250,"up"],[290,393,"right"],[470,4610,"up"]]` for `oil-align-103`, `[[35,64,"left"],[110,3150,"up"]]` for `oil-cross-left29`, and `[[30,135,"right"],[210,1160,"up"]]` for `r004-after-axe-hall`.

From `oil-path-exit.state`, replay `oil-path-inventory-pulse10-input.json` for 2,100 frames. Its inventory snapshots show the brass key at frame 990, the oil can at 1,160, and the axe at 1,330. The schedule holds Start on frames `[30,65)` and Right for ten frames at each of 560, 730, 900, 1070, 1240, 1410, 1580, 1750, and 1920.

From `oil-path-hall.state`, the following replays reach room 012. Each uses the matching `-input.json` schedule under `opera-run/` and the previous row's checkpoint.

| Tag | Frames | Result |
| --- | ---: | --- |
| `dining-door` | 1,900 | Reaches the locked dining room door. |
| `dining-enter` | 2,500 | Uses the brass key and enters room 008. |
| `dining-candle` | 1,700 | Collects the candlestick. |
| `dining-leave` | 2,100 | Returns to room 004. |
| `stairs-approach` | 1,450 | Walks past the painting to the staircase door. |
| `stairs-enter` | 1,700 | Opens the door and starts climbing the stairs in room 213. |
| `upstairs-entry` | 1,400 | Finishes the staircase transition into room 210. |
| `upstairs-rear-door` | 2,800 | Enters the room 209 library. |
| `library-aisle-line` | 1,060 | Walks along the first aisle. |
| `library-far-right` | 1,600 | Collects the shotgun. |
| `library-other-aisle` | 2,300 | Walks around the bookcases into the other aisle. |
| `library-other-left` | 1,530 | Collects the crowbar. |
| `library-search-far-opp` | 1,930 | Collects the lighter. |
| `library-return-edge` | 2,100 | Returns around the near end of the bookcases. |
| `library-ladder-305` | 2,450 | Opens the hidden ladder passage and descends through room 216. |
| `archive-entry` | 1,650 | Finishes the ladder transition into room 012. |

The cumulative audit through the archive entry covers 25,862 unique `launchme` instruction addresses and 741 discovered entries. The route continues from `archive-entry.state` using the same replay procedure.

| Tag | Frames | Result |
| --- | ---: | --- |
| `archive-desk` | 1,650 | Approaches the table on the way to the vent. |
| `archive-vent` | 1,900 | Moves into the vent alcove. |
| `archive-vent-use` | 1,950 | Removes the vent grille. |
| `archive-table-paper` | 2,010 | Moves from the vent toward the first bookshelf. |
| `archive-left-case` | 2,280 | Opens the bookshelf and begins climbing the ladder. |
| `archive-return` | 1,600 | Reaches room 208 and starts its cutscene. |
| `boarded-room-entry` | 1,800 | Finishes the room 208 cutscene. |
| `boarded-survey` | 1,900 | Walks to the north wall. |
| `boarded-west` | 1,850 | Crosses to the far side of the gallery. |
| `boards-search` | 1,800 | Walks along the wall to the boarded passage. |
| `boards-corner-south` | 950 | Faces and inspects the boards. |
| `boards-open` | 2,850 | Uses the crowbar on the boards. |
| `dark-entry` | 1,500 | Finishes the transition into room 212. |
| `dark-lit` | 3,340 | Uses the candlestick and lighter to illuminate the passage. |

Through `dark-lit.state`, the cumulative audit covers 26,070 unique `launchme` instruction addresses and 748 discovered entries. The four AIF header instructions remain the only addresses outside the static code map. See the [porting plan](docs/porting-plan.md) for the platform checks.

Continue from `dark-lit.state` with the following schedules.

| Tag | Frames | Result |
| --- | ---: | --- |
| `dark-exit` | 2,600 | Switches to overhead view and moves off the passage threshold. |
| `dark-walk-0` | 2,250 | Walks to the end of room 212 and switches to first-person view. |
| `dark-door-angle35` | 1,800 | Opens the door to the room 206 bedroom. |
| `bedroom-map` | 1,160 | Switches to overhead view. |
| `bedroom-fire-400` | 2,680 | Breaks the green barrier from beside the bed. |
| `bedroom-hall` | 2,230 | Exits behind the spikes in room 210. |
| `corpse-red` | 1,750 | Opens the red-key pickup prompt. |
| `blades-approach` | 2,300 | Takes the red key and approaches the next door. |
| `blades-enter` | 3,260 | Uses the red key at the door to room 205. |
| `blades-walk` | 2,390 | Walks to the side wall of the blade room. |
| `blades-cross-0` | 3,000 | Follows the wall to the chest. |
| `blades-wood` | 1,740 | Takes the wooden key from the chest. |
| `blades-return-10` | 2,250 | Returns along the side wall. |
| `blades-exit` | 2,040 | Crosses to the exit side of the room. |
| `blades-out` | 1,700 | Returns to the upstairs hallway. |
| `wood-corner` | 1,660 | Reaches the corner of the upstairs hallway. |
| `wood-enter` | 3,560 | Uses the wooden key on the door beyond the corner. |
| `painting-switch` | 1,910 | Inspects the painting beside the gap. |

The `pit-cross-99` replay from `painting-switch.state` walks along the painting-side ledge and reaches the far end of the hallway in 3,600 frames. For the main route, use `painting-switch.state` with the following schedules.

| Tag | Frames | Result |
| --- | ---: | --- |
| `pit-library` | 4,800 | Crosses the ledge and enters the room 203 library. |
| `brass-room-scout` | 1,580 | Approaches the bookshelf. |
| `brass-case-first` | 1,850 | Collects the gold key. |
| `brass-room-exit` | 2,960 | Returns to the room 211 hallway. |
| `gold-ledge` | 3,750 | Walks the opposite ledge and uses the gold key at the door to room 202. |
| `dart-switch-map` | 1,800 | Walks to the cupboards. |
| `dart-center-west` | 3,200 | Finds the switch in the cupboard beside the painting. |
| `dart-trigger` | 2,280 | Activates the switch and discharges the dart trap. |
| `dart-room-exit` | 2,500 | Returns to the ledge. |
| `clock-reentry` | 2,280 | Enters the room 201 bedroom. |
| `clock-through` | 1,920 | Passes the fired dart and reaches the orange hook. |
| `hook-axe` | 3,420 | Places the axe on the hook. |
| `hook-return` | 2,080 | Returns to the bedroom carpet. |
| `secret-paint-door` | 2,100 | Approaches the painting. |
| `secret-entrance` | 2,400 | Opens the passage behind the painting. |
| `secret-room-map` | 1,500 | Walks into the room with the fireplace. |
| `secret-north` | 2,460 | Walks around the center bench toward the fireplace. |
| `final-painting` | 2,300 | Takes the framed portrait from the cupboard. |
| `dynamite-entry` | 3,050 | Walks to the corner beside the storage-room door. |
| `dynamite-side-164` | 1,840 | Opens the storage-room door. |
| `dynamite-pickup` | 1,680 | Collects the dynamite. |
| `dynamite-out` | 1,740 | Moves back toward the door. |
| `dynamite-door-return-65` | 1,550 | Returns to the fireplace room. |
| `fireplace-approach` | 2,460 | Reaches the wall beside the fireplace. |
| `fireplace-side` | 2,850 | Moves the fireplace and starts climbing down. |
| `underground-entry` | 2,600 | Descends through room 216 and falls into room 301. |
| `underground-hall` | 1,700 | Finishes the arrival cutscene. |
| `underground-double` | 1,720 | Enters the double doors to room 302. |
| `underground-corpse-map` | 1,670 | Approaches the body. |
| `underground-white` | 1,900 | Takes the bone key. |
| `underground-white-out` | 2,930 | Returns through the double doors. |
| `mine-entry-57` | 2,140 | Enters the mine through the other door in room 301. |
| `mine-wall` | 2,400 | Walks to the wall at the end of the tracks. |
| `mine-place` | 2,550 | Places the dynamite and reopens the inventory. |
| `fuse-escape-144-0` | 2,750 | Lights the fuse and exits the mine before the explosion. |
| `mine-cleared` | 1,400 | Waits out the explosion cutscene in room 301. |
| `mine-reenter-152` | 1,450 | Reenters the mine after the blast. |
| `cart-launch` | 4,000 | Boards the cart and rides to the final door. |
| `final-door` | 4,200 | Opens the final door with the bone key and starts the chamber cutscene. |
| `final-active` | 5,020 | Waits until the final encounter becomes playable. |
| `final-push-walk` | 3,820 | Selects the portrait and walks toward the face to trigger the ending. |
| `ending-play` | 16,000 | Plays the escape and epilogue. |
| `ending-end` | 1,801 | Captures the terminal `END` screen at frame 1,800. |

The `mine-fuse` branch from `mine-place.state` runs for 2,470 frames and reproduces the explosion Game Over. The `final-intro` branch from `final-door.state` idles for 8,200 frames and reproduces the final chamber Game Over. A fresh replay of `final-push-walk` matched its instruction and sector traces and all five checked snapshots byte for byte.

## Run the Quest 3 synthetic smoke tests

From the checkout, use the host Python dependencies in `requirements-desktop.txt` and set `ANDROID_NDK_HOME` to the installed NDK directory. With an authorized headset visible in `adb devices -l`, build and run the disc-free tests.

```sh
cmake -S . -B build/android-arm64-headless -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DBUILD_TESTING=OFF
cmake --build build/android-arm64-headless
bash tools/quest_smoke.sh build/android-arm64-headless
```

Set `ANDROID_SERIAL` to the intended device serial when multiple devices are connected. The script runs from a temporary device directory and removes it after the tests. The Quest 3 passed all 10,580 recompiler vectors, synthetic boot, and the 1,000-operation allocator test using Android NDK r29. The APK and OpenXR presenter are separate milestones.

## Replay backup-memory recovery

The low-space warning on boot offers the backup-memory manager on X. The synthetic NVRAM recipe leaves 128 bytes free and contains one disposable file. The input schedule opens the manager, selects the file, confirms deletion with C, and confirms exit back to the title. Run from the checkout with the updated audit core.

```bash
run="$PWD/build/coverage-audit/opera-run"
tag="nvram-$(date +%s)-$$"
python3 tools/make_low_space_nvram.py "$run/$tag.srm"
printf '%s\n' '[[4900,4940,"x"],[6800,6835,"a"],[7625,7655,"c"],[8150,8190,"x"],[10500,10535,"c"]]' > "$run/$tag-input.json"
python3 tools/audit_opera.py \
  --frames 16900 --tag "$tag" --module sramtools --allow-remap \
  --load-nvram "$run/$tag.srm" --pad "$run/$tag-input.json" \
  --snapshots 1320 5020 6900 8000 16899
python3 tools/summarize_audit.py --module sramtools \
  --file OrgData/program/sramtools "$tag"
```

Use `--allow-remap` when the target can unload and return during a run. It keeps the last validated instruction bitmap and discards the frame that invalidates the mapping. Capstone is required for the summary. A separate B-press cancellation at the deletion prompt preserved the synthetic file. The report `build/coverage-audit/reports/opera-sramtools-coverage.txt` includes results for both paths.
