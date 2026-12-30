"""Run original media in Opera and record addresses reached in the mapped game image."""
import argparse
import ctypes as ct
import hashlib
from importlib import import_module
import json
from pathlib import Path
import shutil
import sys
from audit_artifacts import AUDIT_ROOT, CHECKOUT, TAG_PATTERN, write_output
from summarize_audit import INDIRECT_COLUMNS, LAUNCHME_SEEDS, indirect_sites

BUTTONS = {"b": 0, "x": 2, "start": 3, "up": 4, "down": 5, "left": 6, "right": 7, "a": 1, "c": 8, "l": 10, "r": 11}
MAX_CODE_BYTES = 0x40000
BITMAP_BYTES = MAX_CODE_BYTES // 4
MAX_SECTORS = 131072
MAX_EDGES = 256
NVRAM_PATH = Path("opera/shared/nvram.0.srm")
NVRAM_BYTES = 32768


def read_presses(path, frames):
    if path is None:
        return []
    intervals = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(intervals, list):
        raise ValueError("controller schedule must be a list of [first, last, button] intervals")
    presses = []
    for index, interval in enumerate(intervals, 1):
        if not isinstance(interval, list) or len(interval) != 3:
            raise ValueError(f"controller interval {index} must contain [first, last, button]")
        first, last, button = interval
        if type(first) is not int or type(last) is not int or not 0 <= first < last <= frames:
            raise ValueError(f"controller interval {index} is outside the run or empty")
        if not isinstance(button, str) or button not in BUTTONS:
            raise ValueError(f"controller interval {index} has unknown button {button!r}")
        presses.append((first, last, BUTTONS[button]))
    return presses


parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--frames", type=int, required=True)
parser.add_argument("--tag", required=True)
parser.add_argument("--audit-root", type=Path, default=AUDIT_ROOT)
parser.add_argument("--bios-dir", type=Path, default=CHECKOUT.parent / "Original Media/BIOS")
parser.add_argument("--pad", type=Path)
parser.add_argument("--module", choices=("launchme", "sramtools"), default="launchme")
parser.add_argument("--load-state", type=Path)
parser.add_argument("--save-state", type=Path)
parser.add_argument("--load-nvram", type=Path, help="copy an existing Opera NVRAM into the run")
parser.add_argument("--allow-remap", action="store_true", help="continue coverage after a guest image unloads")
parser.add_argument("--trace-indirect", action="store_true",
                    help="record destinations of discovered non-folio indirect transfers")
parser.add_argument("--snapshots", type=int, nargs="*")
args = parser.parse_args()
if args.frames <= 0:
    parser.error("--frames must be positive")
if not TAG_PATTERN.fullmatch(args.tag):
    parser.error("--tag must contain only letters, digits, underscores and hyphens")
if args.snapshots is not None and any(not 0 <= frame < args.frames for frame in args.snapshots):
    parser.error("--snapshots must refer to frames within the run")
if args.load_state and args.load_nvram:
    parser.error("choose --load-state or --load-nvram")
if args.save_state:
    if args.save_state.exists():
        parser.error(f"checkpoint already exists: {args.save_state}")
    if not args.save_state.parent.is_dir():
        parser.error(f"checkpoint directory does not exist: {args.save_state.parent}")
try:
    presses = read_presses(args.pad, args.frames)
except (OSError, ValueError) as error:
    parser.error(str(error))

ROOT = args.audit_root.resolve()
BIOS = args.bios_dir.resolve()
cue = ROOT / "media/Doctor Hauzer (Japan).cue"
core_path = ROOT / "tools/opera-libretro/opera_libretro.so"
logger_path = ROOT / "opera-run/log.so"
image_path = ROOT / "inputs" / args.module
for path in (cue, core_path, logger_path, image_path, BIOS / "panafz1j.bin", BIOS / "panafz1j-kanji.bin",
             args.load_state, args.load_nvram):
    if path is not None and not path.is_file():
        parser.error(f"required file is missing: {path}")
if args.load_nvram and args.load_nvram.stat().st_size != NVRAM_BYTES:
    parser.error(f"expected a {NVRAM_BYTES}-byte Opera NVRAM file: {args.load_nvram}")

sys.path.insert(0, str(CHECKOUT))
AIF = import_module("3dokit.aif").AIF
image = AIF(str(image_path))
if not 0 < image.stub <= MAX_CODE_BYTES:
    parser.error(f"image span {image.stub:#x} exceeds the audit core's supported range")
watched = {}
if args.trace_indirect:
    try:
        program_class = import_module("3dokit.recomp.discover").Program
        seeds = LAUNCHME_SEEDS if args.module == "launchme" else ()
        program = program_class(str(image_path), seeds)
        watched = indirect_sites(program)
    except (ImportError, OSError, ValueError) as error:
        parser.error(f"could not discover indirect transfers: {error}")

save_dir = ROOT / "opera-run" / "saves" / args.tag
try:
    save_dir.mkdir(parents=True)
    (ROOT / "reports").mkdir(exist_ok=True)
    if args.load_nvram:
        nvram_destination = save_dir / NVRAM_PATH
        nvram_destination.parent.mkdir(parents=True)
        shutil.copyfile(args.load_nvram, nvram_destination)
except OSError as error:
    parser.error(f"could not prepare run {args.tag!r}: {error}")

class Variable(ct.Structure):
    _fields_ = [("key", ct.c_char_p), ("value", ct.c_char_p)]

class GameInfo(ct.Structure):
    _fields_ = [("path", ct.c_char_p), ("data", ct.c_void_p), ("size", ct.c_size_t), ("meta", ct.c_char_p)]

Environment = ct.CFUNCTYPE(ct.c_bool, ct.c_uint, ct.c_void_p)
Video = ct.CFUNCTYPE(None, ct.c_void_p, ct.c_uint, ct.c_uint, ct.c_size_t)
Audio = ct.CFUNCTYPE(None, ct.c_int16, ct.c_int16)
AudioBatch = ct.CFUNCTYPE(ct.c_size_t, ct.c_void_p, ct.c_size_t)
InputPoll = ct.CFUNCTYPE(None)
InputState = ct.CFUNCTYPE(ct.c_int16, ct.c_uint, ct.c_uint, ct.c_uint, ct.c_uint)

values = {
    b"opera_bios": b"panafz1j.bin",
    b"opera_font": b"panafz1j-kanji.bin",
    b"opera_random_seed": b"1",
}
directories = {9: str(BIOS).encode(), 31: str(save_dir).encode()}
logger = ct.CDLL(str(logger_path))
frame = 0
active = set()
video_digest = None
pixel_format = 0
video_error = None
snapshot_frames = set(args.snapshots if args.snapshots is not None else (1320, 14400, 15600, 20400, 21600))

@Environment
def environment(cmd, data):
    global pixel_format
    if cmd in directories:
        ct.cast(data, ct.POINTER(ct.c_char_p))[0] = directories[cmd]
        return True
    if cmd == 15:
        variable = ct.cast(data, ct.POINTER(Variable)).contents
        value = values.get(variable.key)
        if value is not None:
            variable.value = value
            return True
    if cmd == 17:
        ct.cast(data, ct.POINTER(ct.c_bool))[0] = False
        return True
    if cmd == 27:
        ct.cast(data, ct.POINTER(ct.c_void_p))[0] = ct.cast(logger.audit_log, ct.c_void_p).value
        return True
    if cmd == 10:
        pixel_format = ct.cast(data, ct.POINTER(ct.c_int))[0]
        return True
    return False

@Video
def video(data, width, height, pitch):
    global video_error
    try:
        capture_video(data, width, height, pitch)
    except (OSError, ValueError) as error:
        # Exceptions raised directly in a ctypes callback are discarded.
        video_error = error


def capture_video(data, width, height, pitch):
    global video_digest
    if data and (frame % 120 == 0 or frame in snapshot_frames):
        if pixel_format not in (0, 1, 2):
            raise ValueError(f"unsupported libretro pixel format: {pixel_format}")
        pixel_bytes = 4 if pixel_format == 1 else 2
        if not width or not height or pitch < width * pixel_bytes:
            raise ValueError(f"invalid libretro frame geometry: {width}x{height}, pitch {pitch}")
        pixels = ct.string_at(data, pitch * height)
        video_digest = hashlib.sha256(pixels).hexdigest()[:16]
        if frame in snapshot_frames:
            destination = ROOT / "opera-run" / f"{args.tag}-{frame}.ppm"
            rgb = bytearray()
            for y in range(height):
                row = pixels[y * pitch:(y + 1) * pitch]
                for x in range(width):
                    if pixel_format == 1:
                        b, g, r, _ = row[x * 4:x * 4 + 4]
                    else:
                        word = int.from_bytes(row[x * 2:x * 2 + 2], "little")
                        if pixel_format == 2:
                            r, g, b = ((word >> 11) & 31) * 255 // 31, ((word >> 5) & 63) * 255 // 63, (word & 31) * 255 // 31
                        else:
                            r, g, b = ((word >> 10) & 31) * 255 // 31, ((word >> 5) & 31) * 255 // 31, (word & 31) * 255 // 31
                    rgb.extend((r, g, b))
            write_output(destination, f"P6\n{width} {height}\n255\n".encode() + rgb)

@Audio
def audio(left, right):
    pass

@AudioBatch
def audio_batch(data, frames):
    return frames

@InputPoll
def input_poll():
    pass

@InputState
def input_state(port, device, idx, button):
    return int(port == 0 and device == 1 and button in active)

def set_callback(name, callback_type, callback):
    function = getattr(core, name)
    function.argtypes = [callback_type]
    function.restype = None
    function(callback)

def word_swapped(data):
    return b"".join(data[i:i + 4][::-1] for i in range(0, len(data), 4))

core = ct.CDLL(str(core_path))
if any(not hasattr(core, name) for name in ("retro_audit_region", "retro_audit_hits", "retro_audit_sectors")):
    parser.error(f"Opera core lacks the audit hooks: {core_path}")
if args.allow_remap:
    if not hasattr(core, "retro_audit_reset_hits"):
        parser.error("--allow-remap requires the core rebuilt with the current audit patch")
    core.retro_audit_reset_hits.argtypes = []
    core.retro_audit_reset_hits.restype = None
if args.trace_indirect:
    if not all(hasattr(core, name) for name in ("retro_audit_watch", "retro_audit_edges")):
        parser.error("--trace-indirect requires the core rebuilt with the current audit patch")
    core.retro_audit_watch.argtypes = [ct.c_uint32]
    core.retro_audit_watch.restype = None
    core.retro_audit_edges.argtypes = [ct.POINTER(ct.c_uint32), ct.c_uint32]
    core.retro_audit_edges.restype = ct.c_uint32
    for address in watched:
        core.retro_audit_watch(address)
    edge_buffer = (ct.c_uint32 * (MAX_EDGES * 2))()
set_callback("retro_set_environment", Environment, environment)
set_callback("retro_set_video_refresh", Video, video)
set_callback("retro_set_audio_sample", Audio, audio)
set_callback("retro_set_audio_sample_batch", AudioBatch, audio_batch)
set_callback("retro_set_input_poll", InputPoll, input_poll)
set_callback("retro_set_input_state", InputState, input_state)
core.retro_load_game.argtypes = [ct.POINTER(GameInfo)]
core.retro_load_game.restype = ct.c_bool
core.retro_get_memory_data.argtypes = [ct.c_uint]
core.retro_get_memory_data.restype = ct.c_void_p
core.retro_get_memory_size.argtypes = [ct.c_uint]
core.retro_get_memory_size.restype = ct.c_size_t
core.retro_set_controller_port_device.argtypes = [ct.c_uint, ct.c_uint]
core.retro_audit_region.argtypes = [ct.c_uint32, ct.c_uint32]
core.retro_audit_region.restype = None
core.retro_audit_hits.restype = ct.c_void_p
core.retro_audit_sectors.restype = ct.c_void_p
core.retro_serialize_size.restype = ct.c_size_t
core.retro_serialize.argtypes = [ct.c_void_p, ct.c_size_t]
core.retro_unserialize.argtypes = [ct.c_void_p, ct.c_size_t]
core.retro_serialize.restype = core.retro_unserialize.restype = ct.c_bool

relocations = set(image.relocs)
offsets = []
for start in (0x1000, image.ro // 8 * 4, image.ro // 12 * 8):
    offset = next((offset for offset in range(start, min(start + 0x1000, image.stub - 63), 4)
                   if not relocations.intersection(range(offset, offset + 64, 4))), None)
    if offset is None:
        parser.error(f"could not locate a relocation-free anchor after {start:#x}")
    offsets.append(offset)
anchors = [image.d[offset:offset + 64] for offset in offsets]
layouts = [anchors, [word_swapped(anchor) for anchor in anchors]]

def locate(ram):
    for layout in layouts:
        start = 0
        while (found := ram.find(layout[0], start)) != -1:
            base = found - offsets[0]
            if 0 <= base <= len(ram) - image.stub and all(
                ram[base + offset:base + offset + len(anchor)] == anchor
                for offset, anchor in zip(offsets, layout)
            ):
                return base, layout
            start = found + 1
    return None, None


def collect_edges(mapping_base):
    count = core.retro_audit_edges(edge_buffer, MAX_EDGES)
    if count > MAX_EDGES:
        raise RuntimeError("indirect trace exceeded the core's unique edge capacity")
    edges = set()
    for index in range(count):
        source, target = edge_buffer[2 * index:2 * index + 2]
        if mapping_base <= target < mapping_base + image.stub:
            edges.add((source, "module", target - mapping_base))
        else:
            edges.add((source, "absolute", target))
    return edges

loaded = False
base = None
layout = None
checkpoint = None
previous_hits = b""
accepted_hits = 0
previous_edges = set()
accepted_edges = set()
core.retro_init()
try:
    loaded = core.retro_load_game(ct.byref(GameInfo(str(cue).encode(), None, 0, None)))
    if not loaded:
        raise RuntimeError("Opera could not load the disc")
    core.retro_set_controller_port_device(0, 1)
    memory = core.retro_get_memory_data(2)
    size = core.retro_get_memory_size(2)
    if not memory or not size:
        raise RuntimeError("Opera did not expose system RAM")
    if args.load_state:
        saved_bytes = args.load_state.read_bytes()
        if len(saved_bytes) != core.retro_serialize_size():
            raise RuntimeError(f"Checkpoint size is incompatible with this Opera core: {args.load_state}")
        state = ct.create_string_buffer(saved_bytes)
        if not core.retro_unserialize(state, len(saved_bytes)):
            raise RuntimeError(f"Could not restore {args.load_state}")
        base, layout = locate(ct.string_at(memory, size))
        if base is not None:
            core.retro_audit_region(base, image.stub)
            print(f"{args.module} mapped at {base:#x} in restored state", flush=True)
    for frame in range(args.frames):
        active = {button for first, last, button in presses if first <= frame < last}
        core.retro_run()
        if video_error is not None:
            raise RuntimeError("could not record the video snapshot") from video_error
        if args.allow_remap or args.trace_indirect or frame % 2 == 0:
            if base is not None and not all(
                ct.string_at(memory + base + offset, len(anchor)) == anchor
                for offset, anchor in zip(offsets, layout)
            ):
                core.retro_audit_region(0, 0)
                if not args.allow_remap:
                    raise RuntimeError(f"{args.module} mapping changed during collection")
                # The current frame may include addresses in reused RAM. Keep the
                # last validated bitmap and start a new one after locating the image.
                accepted_hits |= int.from_bytes(previous_hits, "little")
                core.retro_audit_reset_hits()
                accepted_edges.update(previous_edges)
                previous_edges.clear()
                print(f"{args.module} unmapped at {base:#x} on frame {frame}", flush=True)
                base, layout = None, None
            if base is None:
                base, layout = locate(ct.string_at(memory, size))
                if base is not None:
                    core.retro_audit_region(base, image.stub)
                    print(f"{args.module} mapped at {base:#x} on frame {frame}", flush=True)
            if args.allow_remap:
                previous_hits = ct.string_at(core.retro_audit_hits(), BITMAP_BYTES)
                if args.trace_indirect and base is not None:
                    previous_edges = collect_edges(base)
        if frame % 1200 == 0:
            hits = int.from_bytes(ct.string_at(core.retro_audit_hits(), BITMAP_BYTES), "little") | accepted_hits
            hit_count = hits.to_bytes(BITMAP_BYTES, "little").count(1)
            print(f"frame={frame} video_sha={video_digest} {args.module}_words={hit_count}", flush=True)
    if args.save_state:
        state_size = core.retro_serialize_size()
        state = ct.create_string_buffer(state_size)
        if not core.retro_serialize(state, state_size):
            raise RuntimeError(f"Could not save {args.save_state}")
        checkpoint = state.raw
    bitmap = ct.string_at(core.retro_audit_hits(), BITMAP_BYTES)
    if args.allow_remap:
        bitmap = (int.from_bytes(bitmap, "little") | accepted_hits).to_bytes(BITMAP_BYTES, "little")
    if args.trace_indirect and base is not None:
        accepted_edges.update(collect_edges(base))
    sectors = ct.string_at(core.retro_audit_sectors(), MAX_SECTORS)
finally:
    if loaded:
        core.retro_unload_game()
    core.retro_deinit()
if checkpoint is not None:
    write_output(args.save_state, checkpoint, replace=False)
destination = ROOT / "reports" / f"opera-{args.tag}-{args.module}-offsets.tsv"
write_output(destination, "".join(f"{index * 4:08x}\n" for index, hit in enumerate(bitmap) if hit).encode())
destination = ROOT / "reports" / f"opera-{args.tag}-sectors.tsv"
write_output(destination, "".join(f"{index}\n" for index, hit in enumerate(sectors) if hit).encode())
if args.trace_indirect:
    destination = ROOT / "reports" / f"opera-{args.tag}-{args.module}-indirect.tsv"
    rows = ["\t".join(INDIRECT_COLUMNS) + "\n"]
    rows.extend(f"{source:08x}\t{watched[source]}\t{scope}\t{target:08x}\n"
                for source, scope, target in sorted(accepted_edges))
    write_output(destination, "".join(rows).encode())
    print(f"{len(accepted_edges)} unique indirect edges across {len(watched)} watched sites")
print(f"{sum(bitmap)} unique {args.module} instruction addresses in {args.frames} frames")
