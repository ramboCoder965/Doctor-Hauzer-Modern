# Doctor Hauzer VR handoff

Work from `/mnt/guru/Modern/DoctorHauzerVR/pc-doctorhauzer`. The upstream checkout is `vs-sr-dev/pc-doctorhauzer` at `567649b`, with the `3dokit` submodule pinned at `d04785d`. The work is local on `main`. The user will create the private GitHub repository later. See the [porting plan](docs/porting-plan.md) for decisions and validation details.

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

The latest Opera route uses the clock key in room 002, crosses room 003, and opens the passage through the painting in room 005. Sector reads confirm entry into rooms 003, 005, and 006. A separate replay from the room 003 checkpoint reached Game Over at the pit. The combined inventory now covers 24,636 unique `launchme` instruction addresses and 712 of 1,112 discovered entries. The same four AIF header instructions are the only addresses outside the static code map.

Local paths are relative to the checkout. They should remain available when chat context is cleared.

| Path under `build/coverage-audit/` | Purpose |
| --- | --- |
| `opera-run/room005-exit.state` | Latest continuation checkpoint after entering room 006. |
| `opera-run/room002-exit-input.json`, `room003-exit-input.json`, and `room005-exit-input.json` in `opera-run/` | Replays for the route from room 002 to 006. |
| `opera-run/room003-pit-input.json` | Separate Game Over branch. Replay for 1,450 frames from `room002-exit.state`. |
| `reports/opera-room006-coverage.txt` and `reports/opera-through-room006-room-reads.tsv` | Latest coverage summary and verified room file reads. |
| `reports/opera-through-room006-launchme-offsets.tsv` | Combined address set, including the pit branch, to extend with later runs. |
| `opera-run/room002.state` | Tested continuation checkpoint after entering room 002. |
| `opera-run/first-room.state` and `opera-run/room002-input.json` | Starting checkpoint and recorded controller sequence into room 002. |
| `opera-run/log.so` | Logger loaded by the [tracked headless driver](tools/audit_opera.py). |
| `opera-run/compare-execution.py` | Compares runtime instruction addresses with `3dokit` and Ghidra metadata. |
| `reports/opera-room002-coverage.txt` and `reports/opera-room002-sectors.tsv` | Last coverage summary and disc sector evidence. |
| `reports/opera-through-room002-launchme-offsets.tsv` | Combined baseline before the later room replays. |
| `reports/function-comparison.txt` and `reports/ghidra-candidate-triage.txt` | Static comparison and reference evidence for unresolved candidates. |

Replay the route from the existing room 002 checkpoint:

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
```

Each test starts with fresh NVRAM unless it restores a checkpoint or you pass `--load-nvram` to seed the run from an existing Opera save. Tags are unique so a repeated command cannot overwrite the prior run. Input intervals use zero-based frame indices and exclude the end frame.

To recreate the Linux audit core in a fresh workspace:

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

Continue from `room005-exit.state`. Record controller intervals and new checkpoints as later rooms are reached, then merge the address sets and compare to the `3dokit` inventory. Verify a complete path to the ending and branch coverage separately. The actual `sramtools` launch remains open. Operation, empty Continue, and inventory save did not observe that module loading. Native desktop reproducibility and headset bring-up remain in the [porting plan](docs/porting-plan.md).
