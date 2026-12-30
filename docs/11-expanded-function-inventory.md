# Expanded ARM function inventory

The static audit adds 261 entries and 2,580 ARM instruction words across
the four local AIF images, bringing the total to 1,672 functions and
66,090 recompiled ARM instructions across all four executables. It retains
every entry and instruction word in the baseline from 3dokit revision
`d04785d`. Every added word agrees with Capstone 5.0.6 on instruction
class and, where applicable, branch target or software interrupt number.

| AIF image | Baseline entries | Expanded entries | Added ARM words | Recompiled instructions | Entries observed in saved Opera traces |
| --- | ---: | ---: | ---: | ---: | ---: |
| `launchme` | 1,112 | 1,247 | 1,904 | 47,440 | 777 |
| `sramtools` | 199 | 296 | 487 | 14,534 | 121 |
| `LMADM` | 65 | 80 | 95 | 2,996 | No instruction traces |
| `FORMAT` | 35 | 49 | 94 | 1,120 | No instruction traces |

## Evidence for the added entries

- Of the 75 Ghidra-only entries in the original comparison, 27 fall in the
  AIF headers and two are internal branch destinations already covered by
  3dokit. The other 46 are separate routines. Thirty-seven are six-word
  Portfolio wrappers that save the return address and call a folio vector.
  The remaining nine have distinct bodies in `launchme`.
- Another 123 folio wrappers use three loads to fetch a folio pointer and
  dispatch directly through one of its vector slots (two in `sramtools`,
  at `0xd2b0` and `0xd414`, include a preceding `and rN, rN, #0xff`
  argument-narrowing instruction). The audit matches the instruction
  sequence and requires an AIF relocation on its literal.
- Eighteen APCS entries save the four argument registers before saving
  the frame. The original prologue scan expected the frame save immediately
  after copying the stack pointer. The audit also records 73 reviewed leaf
  and tail-call routines with explicit return or tail-transfer boundaries
  (including the true Shift-JIS entry at `launchme+0x1b6bc` and the
  shared-tail routine at `launchme+0x48e4`).
- Exhaustive scanning of every remaining non-code gap across all four
  images confirmed zero remaining undiscovered executable routines: the
  only remaining ARM-like words outside discovered code are literal pools,
  relocated data tables, strings, padding, and unreachable compiler-emitted
  dead epilogues or single dead branches strictly inside existing function
  spans.
- `sramtools+0x400` is a folio wrapper. The reported references from
  `0xe644` and `0xe65c` come from loading and storing the numeric constant
  `0x400`, so they provide no evidence of a call to the wrapper.
  The separate two-instruction stub at `0xec04` returns zero. Its address
  is held in relocated literals at `0xe200` and `0xe45c`, loaded at
  `0xe1e4` and `0xe428`.
- The indexed jumps at `launchme+0x31084` and `+0x310a0` share a table
  at `+0x310a4`. The index mask `0x1c` restricts both jumps to eight
  words. Those words name six distinct destinations, all already in the
  original seed list.

## Reproduce locally

Use the local AIF inputs under `build/coverage-audit/inputs/` and Python
with Capstone 5.0.6. The tool checks the identity of each binary before applying the reviewed
entry offsets. It checks that every new routine has a body, that its
discovery produced no warnings, that its entry falls outside the baseline
code map, and that it contributes new instructions.

```sh
python3 tools/audit_function_inventory.py \
  --output-dir build/coverage-audit/reports
```

To generate the complete static recompilation of all four modules (plus
`OPTEST`) from an extracted disc in `build/disc`:

```sh
mapfile -t specs < <(python3 tools/audit_function_inventory.py --print-specs build/disc)
python3 -m 3dokit.recomp --out build/recomp --optest "${specs[@]}"
for spec in "${specs[@]}"; do
  name="${spec%%=*}"
  python3 -m 3dokit.recomp.selftest --image "$spec" --auto --out "build/recomp/selftest/${name}.txt"
done
cmake -S build/recomp -B build/recomp-build -G Ninja -DCMAKE_CXX_COMPILER=clang++
ninja -C build/recomp-build
build/recomp-build/selftest build/recomp/selftest/*.txt
```

The four `*-expanded-functions.tsv` files list the evidence for each
entry, the size of its discovered body in instruction words, and its
trace coverage. The script unions the matching address-set files, including
saved exploratory runs and aggregate reports. The union has 27,170
`launchme` addresses and 5,175 `sramtools` addresses. The offsets
`0x0`, `0x4`, `0x8`, and `0xc` in each image belong to the AIF header.
All other observed addresses fall within the original map. The earlier
ending route used a smaller subset of the trace files and hit 763 entries.

The complete static recompilation builds cleanly with Clang 21 and passes
all 1,263 self-test functions (16,304 vectors, 0 failures) across
`launchme` (291 functions, 4,460 vectors), `sramtools` (52 functions,
810 vectors), `LMADM` (19 functions, 304 vectors), `FORMAT` (10 functions,
150 vectors), and `OPTEST` (891 functions, 10,580 vectors), with zero
unresolved static branch/call targets. Native `pfboot` verified fresh
NVRAM formatting (`FORMAT`/`LMADM`), persisted NVRAM reload (`LMADM`
clean check), `launchme` through the opening, menu, prologue, and first
room (`room001.bin`, 5,000,000 calls with no stop), and low-space launch
of `sramtools` (which reached a runtime cel-engine check on a preamble's
reserved depth, independent of static recompilation). The
[indirect transfer audit](12-indirect-transfers.md) records the branch
destinations captured in follow-up replays. Strict native replay through
the ending and remaining Portfolio runtime gaps remain open.
