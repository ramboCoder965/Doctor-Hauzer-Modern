"""Create a synthetic Opera NVRAM volume with 128 bytes of free space."""
import argparse
from pathlib import Path
from struct import pack_into

from audit_artifacts import write_output


def low_space_volume():
    size = 32 * 1024
    anchor = 132
    first_file = anchor + 20
    free = size - 128
    file_header = 64
    volume = bytearray(size)
    volume[:8] = b"\x01ZZZZZ\x02\x00"
    volume[40:45] = b"nvram"
    # Volume ID, block size and count, root ID, root geometry, and its one avatar.
    pack_into(">8I", volume, 0x48, 0xFFFFFFFF, 1, size, 0xFFFFFFFE, 0, 1, 0, anchor)
    pack_into(">5I", volume, anchor, 0x855A02B6, first_file, free, 20, 20)
    pack_into(">8I", volume, first_file, 0xBE4F32A6, free, anchor, free - first_file,
              file_header, free - first_file - file_header, 0, 0x20202020)
    name = b"Audit filler"
    volume[first_file + 32:first_file + 32 + len(name)] = name
    pack_into(">5I", volume, free, 0x7AA565BD, anchor, first_file, size - free, 20)
    return volume


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    try:
        write_output(args.output, low_space_volume(), replace=False)
    except OSError as error:
        parser.exit(2, f"{parser.prog}: {error}\n")


if __name__ == "__main__":
    main()
