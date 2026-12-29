"""Summarize Opera execution and room-file sector coverage from local reports."""
import argparse
from importlib import import_module
from pathlib import Path
import sys
from audit_artifacts import AUDIT_ROOT, CHECKOUT, TAG_PATTERN, write_output


LAUNCHME_SEEDS = (0x310D0, 0x311F0, 0x31310, 0x31438, 0x31558, 0x31680, 0x2CED4)


def read_trace(path, base):
    values = set()
    with path.open(encoding="utf-8") as stream:
        for number, line in enumerate(stream, 1):
            try:
                value = int(line.strip(), base)
            except ValueError as error:
                raise ValueError(f"{path}:{number}: invalid trace value") from error
            if value < 0 or (base == 16 and value % 4):
                raise ValueError(f"{path}:{number}: invalid trace offset or sector")
            values.add(value)
    return values


def summarize(tag, addresses, program):
    entries = addresses.intersection(program.funcs)
    outside = addresses.difference(program.code)
    print(f"{tag}: {len(addresses)} unique addresses, "
          f"{len(entries)} / {len(program.funcs)} discovered entries, "
          f"{len(outside)} outside the code map")
    if outside:
        print(f"  Outside the code map: {', '.join(f'{offset:#x}' for offset in sorted(outside))}")


def file_reads(tag, sectors, entries):
    for entry in entries:
        for start in entry.copies:
            count = sum(sector in sectors for sector in range(start, start + entry.blocks))
            if count:
                print(f"{tag}: {entry.path} copy at sector {start}, {count} / {entry.blocks} sectors read")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tags", nargs="+")
    parser.add_argument("--audit-root", type=Path, default=AUDIT_ROOT)
    parser.add_argument("--module", choices=("launchme", "sramtools"), default="launchme")
    parser.add_argument("--base-offsets", type=Path, action="append", default=[],
                        help="include an existing address set in the combined totals")
    parser.add_argument("--write-offsets", type=Path,
                        help="write the combined address set to a new file")
    parser.add_argument("--rooms", action="store_true", help="map disc reads to room file copies")
    parser.add_argument("--file", action="append", default=[], help="map disc reads to this exact path")
    args = parser.parse_args()
    if any(not TAG_PATTERN.fullmatch(tag) for tag in args.tags):
        parser.error("tags must contain only letters, digits, underscores and hyphens")

    sys.path.insert(0, str(CHECKOUT))
    program_class = import_module("3dokit.recomp.discover").Program
    root = args.audit_root
    reports = root / "reports"
    try:
        seeds = LAUNCHME_SEEDS if args.module == "launchme" else ()
        program = program_class(str(root / "inputs" / args.module), seeds)
        entries = []
        if args.rooms or args.file:
            volume_class = import_module("3dokit.disc").Volume
            volume = volume_class(str(root / "media/Doctor Hauzer (Japan).cue"))
            if args.rooms:
                entries = [entry for entry in volume.files() if entry.path.lower().startswith("orgdata/room/")]
            for path in args.file:
                entry = volume.find(path)
                if entry is None or entry.is_dir:
                    raise ValueError(f"file not found on disc: {path}")
                if entry not in entries:
                    entries.append(entry)
        combined = set()
        for path in args.base_offsets:
            combined.update(read_trace(path, 16))
        for tag in args.tags:
            addresses = read_trace(reports / f"opera-{tag}-{args.module}-offsets.tsv", 16)
            combined.update(addresses)
            summarize(tag, addresses, program)
            if entries:
                sectors = read_trace(reports / f"opera-{tag}-sectors.tsv", 10)
                file_reads(tag, sectors, entries)
        summarize("combined", combined, program)
        if args.write_offsets:
            write_output(args.write_offsets, "".join(f"{offset:08x}\n" for offset in sorted(combined)).encode(),
                         replace=False)
    except (ImportError, OSError, ValueError) as error:
        parser.exit(2, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
