"""Verify the expanded function inventory against local 3DO binaries and traces."""
import argparse
import csv
from hashlib import sha256
from importlib import import_module
from io import StringIO
from itertools import groupby
from pathlib import Path
import sys

from audit_artifacts import AUDIT_ROOT, CHECKOUT, write_output
from summarize_audit import LAUNCHME_SEEDS, read_trace


# Compare against the pinned toolkit's original map before adding these entries.
# The hashes identify the linked images to which the reviewed offsets apply.
IMAGES = {
    "launchme": (
        "3ee194d52385bf0f797794b4ce439363a9f3dcd3fbc0474239f556d43f9179b5",
        LAUNCHME_SEEDS,
        {
            "folio wrapper": (0x200, 0x218, 0x260, 0x278, 0x290, 0x2A8),
            "Ghidra entry": (0xAD94, 0xB5E0, 0xB614, 0xE3C4, 0x15C58, 0x15D54,
                             0x17420, 0x18BAC, 0x25134),
            "APCS argument spill": (0xC718, 0xC7A8, 0x10CAC, 0x11F40, 0x1236C, 0x145E4,
                                    0x14D90, 0x14DA4, 0x14DB8, 0x14DCC, 0x1594C,
                                    0x186BC, 0x1E874, 0x1EECC, 0x24AB0, 0x24F90),
            "leaf routine": (0x678, 0x21B4, 0x21C8, 0x43D0, 0x48E4, 0x4A88, 0x4F94,
                             0x6408, 0x6874, 0x6E78, 0x79EC, 0x7A00, 0xB640, 0xB65C,
                             0xCDBC, 0xD13C, 0x103B0, 0x107CC, 0x107D8, 0x10E98, 0x11258,
                             0x14540, 0x152E8, 0x154C4, 0x154E4, 0x15734, 0x15748,
                             0x1575C, 0x15770, 0x15904, 0x15E5C, 0x196F8, 0x1A134,
                             0x1B6BC, 0x1F544, 0x200F0, 0x24F6C, 0x25388, 0x25F5C,
                             0x2609C, 0x26934, 0x28728, 0x28740, 0x28748, 0x28750,
                             0x28954, 0x29C1C, 0x29C5C, 0x29CD4, 0x29E64, 0x2B09C,
                             0x2BA54, 0x2BAA8, 0x2BAD8, 0x2C250, 0x2C268),
        },
    ),
    "sramtools": (
        "1af70639af6f08a5d225ae397e6833a14f27b7a227868ce7d104d680fc716855",
        (),
        {
            "folio wrapper": (0x340, 0x370, 0x388, 0x3A0, 0x3B8, 0x400, 0x418, 0x430, 0x448),
            "APCS argument spill": (0xA360, 0xAB80),
            "relocated function pointer": (0xEC04,),
            "leaf routine": (0xD4E4, 0xD4FC, 0xD504, 0xD50C, 0xD548, 0xD550,
                             0xD768, 0xE29C, 0xE2B4, 0xEA90),
        },
    ),
    "LMADM": (
        "9b0eecaa205d82ff1f6c10917218ebfc482cf1f08c9602e28016192c589e574f",
        (),
        {
            "folio wrapper": (0x1A0, 0x1D0, 0x1E8, 0x200, 0x218, 0x248,
                              0x260, 0x278, 0x290, 0x2A8, 0x2C0),
            "leaf routine": (0x2FB0, 0x314C, 0x37F4, 0x380C),
        },
    ),
    "FORMAT": (
        "4f7f6d2b03e0a55f90e7516faf6b2a0eddf23d4a5457c4c48c7bafdd6acfaa9b",
        (),
        {
            "folio wrapper": (0x1A0, 0x1D0, 0x1E8, 0x200, 0x218, 0x248,
                              0x260, 0x278, 0x290, 0x2A8, 0x2C0),
            "leaf routine": (0xA38, 0x11AC, 0x11C4),
        },
    ),
}


def folio_tail_entries(program):
    """Find three-load folio wrappers anchored by a relocated literal."""
    for entry in range(program.start, program.end - 8, 4):
        if entry in program.code:
            continue
        first = program.at(entry)
        if not (first.kind == "sdt" and not first.conditional and first.l and first.p
                and not first.b and not first.w and first.rn == 15 and first.rd != 15
                and first.offset[0] == "imm"):
            continue
        displacement = first.offset[1] if first.u else -first.offset[1]
        if entry + 8 + displacement not in program.relocs:
            continue
        register = first.rd
        second = program.at(entry + 4).word
        third = program.at(entry + 8).word
        dereference = 0xE5900000 | (register << 16) | (register << 12)
        tail_jump = 0xE510F000 | (register << 16)
        if second in (dereference, dereference + 4) and third & 0xFFFFF000 == tail_jump:
            prev = entry - 4
            if prev >= program.start and prev not in program.code:
                prev_word = program.at(prev).word
                # Catch uint8 argument narrowing (and rN, rN, #0xff) immediately before the tail jump.
                if prev_word in (0xE20000FF, 0xE20110FF, 0xE20220FF, 0xE20330FF):
                    yield prev
                    continue
            yield entry


DISC_PATHS = {
    "launchme": "launchme",
    "sramtools": "OrgData/program/sramtools",
    "LMADM": "System/Programs/LMADM",
    "FORMAT": "System/Programs/FORMAT",
}


def expanded_seeds(path, module, program_class):
    """Verify binary identity and return (baseline, expanded, evidence, seeds)."""
    digest, original_seeds, groups = IMAGES[module]
    if sha256(path.read_bytes()).hexdigest() != digest:
        raise ValueError(f"{path}: different binary from the reviewed image")

    evidence = {entry: reason for reason, entries in groups.items() for entry in entries}
    baseline = program_class(str(path), original_seeds)
    evidence.update(dict.fromkeys(folio_tail_entries(baseline), "folio tail wrapper"))
    all_seeds = original_seeds + tuple(sorted(evidence))
    expanded = program_class(str(path), all_seeds)
    return baseline, expanded, evidence, all_seeds


def audit_image(root, module, output_dir, program_class, check_decode):
    path = root / "inputs" / module
    baseline, expanded, evidence, _ = expanded_seeds(path, module, program_class)
    if baseline.funcs.keys() - expanded.funcs.keys() or baseline.code - expanded.code:
        raise ValueError(f"{module}: expanded discovery lost original entries or code")
    if evidence.keys() != expanded.funcs.keys() - baseline.funcs.keys():
        raise ValueError(f"{module}: discovered additions differ from the reviewed entries")
    for entry in evidence:
        function = expanded.funcs[entry]
        if (not function.code or function.problems or entry in baseline.code
                or not (function.code - baseline.code)):
            raise ValueError(f"{module}+{entry:#x}: invalid or non-new body")

    added_code = expanded.code - baseline.code
    for _, group in groupby(enumerate(sorted(added_code)), key=lambda item: item[1] - 4 * item[0]):
        addresses = [address for _, address in group]
        agree, refused, differences = check_decode(expanded.d, addresses[0], addresses[-1] + 4)
        if agree != len(addresses):
            raise ValueError(f"{module}+{addresses[0]:#x}: decoder disagreements {refused} {differences}")

    reports = root / "reports"
    traces = sorted(reports.glob(f"opera-*-{module}-offsets.tsv"))
    observed = set()
    for trace in traces:
        observed.update(read_trace(trace, 16))
    header = {0, 4, 8, 12, 16}
    outside = observed - expanded.code - header
    if outside:
        raise ValueError(f"{module}: uncovered trace offsets {', '.join(hex(a) for a in sorted(outside))}")

    print(f"{module}: {len(baseline.funcs)} to {len(expanded.funcs)} entries, "
          f"{len(added_code)} added words checked against Capstone")
    if traces:
        header_hits = ", ".join(hex(a) for a in sorted(observed & header))
        print(f"  {len(traces)} trace files, {len(observed):,} unique addresses, "
              f"{len(observed & expanded.funcs.keys())} observed entries, "
              f"AIF header addresses {header_hits or 'none'}")
    else:
        print("  No matching Opera instruction trace files")

    if output_dir is not None:
        table = StringIO()
        writer = csv.writer(table, delimiter="\t", lineterminator="\n")
        writer.writerow(("entry", "name", "evidence", "words", "observed_words", "entry_observed"))
        for entry, function in sorted(expanded.funcs.items()):
            writer.writerow((f"0x{entry:08x}", function.name or "", evidence.get(entry, function.origin),
                             len(function.code), len(function.code & observed) if traces else "",
                             int(entry in observed) if traces else ""))
        write_output(output_dir / f"{module}-expanded-functions.tsv", table.getvalue().encode())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--audit-root", type=Path, default=AUDIT_ROOT)
    parser.add_argument("--output-dir", type=Path, help="write one function inventory TSV per image")
    parser.add_argument("--print-specs", type=Path, metavar="DISC_DIR",
                        help="print 3dokit.recomp NAME=PATH+SEEDS specs for an extracted disc")
    args = parser.parse_args()
    sys.path.insert(0, str(CHECKOUT))
    try:
        program_class = import_module("3dokit.recomp.discover").Program
        if args.print_specs is not None:
            for module in IMAGES:
                path = args.print_specs / DISC_PATHS[module]
                _, _, _, seeds = expanded_seeds(path, module, program_class)
                seed_list = ",".join(f"{s:x}" for s in seeds)
                print(f"{module.lower()}={path}+{seed_list}" if seed_list else f"{module.lower()}={path}")
            return
        if args.output_dir is not None:
            args.output_dir.mkdir(parents=True, exist_ok=True)
        check_decode = import_module("3dokit.arm60").check
        for module in IMAGES:
            audit_image(args.audit_root, module, args.output_dir, program_class, check_decode)
    except (ImportError, OSError, ValueError) as error:
        parser.exit(2, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
