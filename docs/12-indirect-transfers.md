# Indirect transfers in the original-disc replays

Opera can record the destination of an indirect ARM transfer as it
executes. The audit watches sites identified by the pinned 3dokit
inventory after filtering its folio-vector category. The core takes the
destination after evaluating the instruction's condition and before
handling a pending fast interrupt. Each report stores a module-relative
source and distinguishes module-relative destinations from absolute
guest addresses outside the mapped image.

## Observed edges

Boot through the first room, the bridge failure, the final encounter,
and the ending exercised six of nine watched sites in `launchme`. They
produced 10 distinct source and destination pairs. The backup-memory
recovery replay exercised the one watched site in `sramtools`.
With the new replays included, the saved Opera address sets cover 777
of the 1,247 cataloged `launchme` entries, up from 773 at the end
of the earlier static inventory pass.

| Image and source | Destinations |
| --- | --- |
| `launchme+0x16790` | `+0x162ec`, `+0x16328` |
| `launchme+0x16ea4` | `+0x2cdc` |
| `launchme+0x2bf44` | Absolute guest address `0x1968c` |
| `launchme+0x2d544` | `+0x2ced4` |
| `launchme+0x2fb04` | `+0x22db4`, `+0x22fac`, `+0x2d9ec` |
| `launchme+0x31084` | `+0x31310`, `+0x31558` |
| `sramtools+0xec40` | Absolute guest address `0x1968c` |

Every observed destination inside an image was already a known function
entry. Both transfers to absolute address `0x1968c` load the destination
from offset `-0x54` of a folio base and call it through a register. The
absolute address describes this Opera run.

## Sites without a recorded transfer

- `launchme+0x29918` and `+0x29934` dispatch through two initially zero
  callback slots at `+0x373f8` and `+0x373fc`. The null paths branch to
  `+0x170` and `+0x188`. The code at `+0x2976c` can install the
  callbacks. No direct branch or relocation names that setter in the
  current static map, and its entry was absent from the collected instruction
  traces. The potential callback destinations remain unverified.
- `launchme+0x310a0` uses the same eight-slot table as `+0x31084`.
  No direct branch or relocation names its enclosing entry at
  `+0x31088` in the current map. All seven discovered direct branches
  into the first entry at `+0x31064` pass mode 2 or 4, which select the
  two targets recorded in the replays.
- The AIF relocation stubs are beyond the mapped range of these Opera
  traces. Dispatch through those stubs requires separate evidence.

## Reproduce

Rebuild Opera with the current [audit patch](../tools/opera-audit.patch)
using the instructions in the [handoff](../HANDOFF.md#resume-the-runtime-audit).
Install Capstone for static discovery and add `--trace-indirect` to a replay.

```sh
run="$PWD/build/coverage-audit/opera-run"
tag="indirect-final-$(date +%s)-$$"
python3 tools/audit_opera.py --frames 3820 --tag "$tag" --trace-indirect \
  --load-state "$run/final-active.state" --pad "$run/final-push-walk-input.json" \
  --snapshots 1910 2270 2600 3040 3819
python3 tools/summarize_audit.py --indirect "$tag"
```

Pass multiple tags to the summary command to merge edges. For
`sramtools`, add `--module sramtools` to both commands and use the
backup-memory recovery schedule in the handoff. The edge reports are
saved as `opera-<tag>-<module>-indirect.tsv` in the local reports
directory. With remapping enabled, the runner preserves the last validated
edges before an image moves or unloads and discards records from the
invalidating frame.

The instrumented final encounter and ending matched their prior
instruction and sector traces byte for byte. All five checked final
encounter snapshots also matched. A separate `launchme` trace during
backup-memory recovery detected the mapping change and retained the
observed call to `0x1968c` across it.
