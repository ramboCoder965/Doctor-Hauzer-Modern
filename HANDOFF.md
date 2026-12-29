# Doctor Hauzer VR handoff

Run commands from the checkout root. The upstream base is `vs-sr-dev/pc-doctorhauzer` at `567649b`, with the `3dokit` submodule pinned at `d04785d`. The work is on `main`. The publishing destination is the `modern` remote, `ramboCoder965/Doctor-Hauzer-Modern`. See the [porting plan](docs/porting-plan.md) for decisions and validation details.

## Project decisions

- Target native Windows and Linux desktop builds, a standalone Quest 3 Android ARM64 build, and a standalone Steam Frame Linux ARM64 build. The first headset milestone uses a seated virtual screen.
- On first launch, show **English** first and highlight it by default, with **日本語** second. An immediate confirm selects English. Consume that input and wait for release before forwarding controls to the game. Save the choice in host preferences, allow changes in settings, and keep it independent of game saves. The picker and English localization are planned frontend work.
- Keep the supplied archive, BIOS files, extracted programs, generated game artifacts, emulator saves and checkpoints, and audit output local. The checkout ignores `build/`. The original archive and BIOS are in the sibling `Original Media` directory.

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

The Opera route uses the clock key in room 002, crosses room 003, and opens the passage through the painting in room 005. From room 006 it collects the red key, map, and diary. A switch provides a return route through room 003 into room 002, where the red key opens room 007. Moving the furniture reveals the exit into room 004. The route reaches the bathroom in room 009 before the boulder arrives, unlocks the bathroom door, and continues to the kitchen in room 010. Including the pit, boulder, and bathroom flood branches, the combined inventory covers 25,750 unique `launchme` instruction addresses and 736 of 1,112 discovered entries. The four AIF header instructions are the only addresses outside the static code map.

Local paths are relative to the checkout. They should remain available when chat context is cleared.

| Path under `build/coverage-audit/` | Purpose |
| --- | --- |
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
| `reports/opera-through-room010-key-coverage.txt` and `reports/opera-through-room010-key-launchme-offsets.tsv` | Latest coverage summary and combined address set. |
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

Continue from `verify-r11-exit-door300.state` toward the dining room. The inventory check confirmed the axe and brass key in this checkpoint. The oil-can pickup is from a separate route and must be carried forward for the complete playthrough. Record controller intervals and new checkpoints as later rooms are reached, then merge the address sets and compare to the `3dokit` inventory. Verify a complete path to the ending and branch coverage. See the [porting plan](docs/porting-plan.md) for the remaining platform checks.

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
