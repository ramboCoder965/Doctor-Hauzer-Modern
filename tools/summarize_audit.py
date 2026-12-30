"""Summarize Opera execution and room-file sector coverage from local reports."""
import argparse
import csv
from importlib import import_module
from pathlib import Path
import sys
from audit_artifacts import AUDIT_ROOT, CHECKOUT, TAG_PATTERN, write_output


LAUNCHME_SEEDS = (0x310D0, 0x311F0, 0x31310, 0x31438, 0x31558, 0x31680, 0x2CED4)
INDIRECT_COLUMNS = ("source", "kind", "target_scope", "target")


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


def indirect_sites(program):
    return {address: kind for fn in program.funcs.values() for address, kind in fn.indirect
            if address < program.aif.stub and not kind.startswith("folio vector")}


def read_indirect_trace(path, sites, image_span):
    edges = set()
    with path.open(encoding="utf-8", newline="") as stream:
        reader = csv.reader(stream, delimiter="\t")
        if tuple(next(reader, ())) != INDIRECT_COLUMNS:
            raise ValueError(f"{path}: invalid indirect trace header")
        for line, row in enumerate(reader, 2):
            try:
                source, kind, scope, target = row
                source, target = int(source, 16), int(target, 16)
            except ValueError as error:
                raise ValueError(f"{path}:{line}: invalid indirect trace row") from error
            if (sites.get(source) != kind or scope not in ("module", "absolute")
                    or not 0 <= target <= 0xFFFFFFFF or target % 4
                    or (scope == "module" and target >= image_span)):
                raise ValueError(f"{path}:{line}: invalid indirect transfer")
            edges.add((source, scope, target))
    return edges


def summarize_indirect(edges, sites, program):
    reached = {source for source, _, _ in edges}
    print(f"Indirect transfers: {len(edges)} unique edges across {len(reached)} / {len(sites)} watched sites")
    for source, scope, target in sorted(edges):
        if scope == "absolute":
            label = "external address"
        elif target in program.funcs:
            label = "known function entry"
        elif target in program.code:
            label = "known code"
        elif target < 0x14:
            label = "AIF header"
        else:
            label = "outside the code map"
        print(f"  {source:#x} ({sites[source]}) -> {target:#x} ({label})")
    if sites.keys() - reached:
        print("  Sites without recorded transfers: " + ", ".join(hex(a) for a in sorted(sites.keys() - reached)))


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
    parser.add_argument("--indirect", action="store_true", help="summarize watched transfers from the selected runs")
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
        sites = indirect_sites(program) if args.indirect else {}
        edges = set()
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
            if args.indirect:
                run_edges = read_indirect_trace(reports / f"opera-{tag}-{args.module}-indirect.tsv",
                                                sites, program.aif.stub)
                if {source for source, _, _ in run_edges} - addresses:
                    raise ValueError(f"{tag}: indirect trace contains a site absent from its address set")
                edges.update(run_edges)
            combined.update(addresses)
            summarize(tag, addresses, program)
            if entries:
                sectors = read_trace(reports / f"opera-{tag}-sectors.tsv", 10)
                file_reads(tag, sectors, entries)
        summarize("combined", combined, program)
        if args.indirect:
            summarize_indirect(edges, sites, program)
        if args.write_offsets:
            write_output(args.write_offsets, "".join(f"{offset:08x}\n" for offset in sorted(combined)).encode(),
                         replace=False)
    except (ImportError, OSError, ValueError) as error:
        parser.exit(2, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
