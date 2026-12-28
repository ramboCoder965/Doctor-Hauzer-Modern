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

Local paths are relative to the checkout. They should remain available when chat context is cleared.

| Path under `build/coverage-audit/` | Purpose |
| --- | --- |
| `opera-run/room002.state` | Tested continuation checkpoint after entering room 002. |
| `opera-run/first-room.state` and `opera-run/room002-input.json` | Starting checkpoint and recorded controller sequence into room 002. |
| `opera-run/audit-opera.py` | Headless driver for the locally instrumented Opera build at `ad9d717`. Supports button schedules, snapshots, and saving or restoring a checkpoint. |
| `opera-run/compare-execution.py` | Compares runtime instruction addresses with `3dokit` and Ghidra metadata. |
| `reports/opera-room002-coverage.txt` and `reports/opera-room002-sectors.tsv` | Last coverage summary and disc sector evidence. |
| `reports/opera-through-room002-launchme-offsets.tsv` | Combined address set to extend with later runs. |
| `reports/function-comparison.txt` and `reports/ghidra-candidate-triage.txt` | Static comparison and reference evidence for unresolved candidates. |

Replay the verified second-room transition from the checkout:

```sh
audit="$PWD/build/coverage-audit"
PYTHONPATH="$PWD" python3 "$audit/opera-run/audit-opera.py" \
  --frames 3020 --tag handoff-room002 \
  --load-state "$audit/opera-run/first-room.state" \
  --pad "$audit/opera-run/room002-input.json" --snapshots 3000
```

Use the verified stock Japanese FZ-1 BIOS pair `panafz1j.bin` and `panafz1j-kanji.bin` from `Original Media/BIOS` for Opera. MAME verified the Japanese FZ-10 pair, but its smoke test did not establish game execution.

Continue from `room002.state`. Record controller intervals and new checkpoints as later rooms are reached, then merge the address sets and compare to the `3dokit` inventory. Verify a complete path to the ending and branch coverage separately. The actual `sramtools` launch remains open. Operation, empty Continue, and inventory save did not observe that module loading. Native desktop reproducibility and headset bring-up remain in the [porting plan](docs/porting-plan.md).
