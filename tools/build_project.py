#!/usr/bin/env python3
"""Project-level build and disc-preparation entry point for Doctor Hauzer Modern/VR.

Wraps:
  - Disc extraction from a local 3DO CUE/BIN and disc-tree validation
    (file count, AIF SHA-256 verification, Shift-JIS filename manifest).
  - Host-side static recompilation of the expanded module set
    (launchme, sramtools, LMADM, FORMAT + synthetic OPTEST) or synthetic-only mode.
  - CMake/Ninja configure, build, and test for desktop, Android ARM64, and Linux ARM64 targets.
"""
from __future__ import annotations

import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import subprocess
import sys

CHECKOUT = Path(__file__).resolve().parent.parent
TOOLS_DIR = CHECKOUT / "tools"
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from audit_function_inventory import DISC_PATHS, IMAGES  # noqa: E402

EXPECTED_FILE_COUNT = 366
EXPECTED_SHIFT_JIS_FILES = (
    "OrgData/mes/MES by HAYASHI/\x92\xc7\x89\xc1MES4",
    "OrgData/mes/MES by HAYASHI/\x92\xc7\x89\xc1MES5",
    "OrgData/mes/MES by HAYASHI/\x92\xc7\x89\xc1MES6",
)


def run_cmd(cmd: list[str], cwd: Path = CHECKOUT, extra_env: dict[str, str] | None = None) -> None:
    env = os.environ.copy()
    env.setdefault("PYTHONIOENCODING", "utf-8")
    if extra_env:
        env.update(extra_env)
    print(f"+ {' '.join(cmd)}", flush=True)
    subprocess.run(cmd, cwd=str(cwd), env=env, check=True)


def verify_disc_tree(disc_dir: Path, write_manifest: bool = True) -> dict:
    """Validate an extracted Doctor Hauzer disc tree and optionally write a path manifest."""
    if not disc_dir.is_dir():
        raise FileNotFoundError(f"Disc directory does not exist: {disc_dir}")

    files = sorted(p.relative_to(disc_dir) for p in disc_dir.rglob("*") if p.is_file() and p.name != "disc-manifest.json")
    if len(files) != EXPECTED_FILE_COUNT:
        raise ValueError(f"Expected {EXPECTED_FILE_COUNT} disc files in {disc_dir}, found {len(files)}")

    # Verify the four AIF executables against the pinned expanded-inventory SHA-256 digests.
    aif_digests: dict[str, str] = {}
    for module, rel in DISC_PATHS.items():
        expected_digest = IMAGES[module][0]
        target = disc_dir / rel
        if not target.is_file():
            raise FileNotFoundError(f"Missing required AIF {module} at {target}")
        actual = sha256(target.read_bytes()).hexdigest()
        if actual != expected_digest:
            raise ValueError(f"{module} SHA-256 mismatch: expected {expected_digest}, got {actual}")
        aif_digests[module] = actual

    # Verify case-insensitive lookup and the three Shift-JIS filenames.
    lower_map: dict[str, str] = {}
    for rel in files:
        posix_rel = rel.as_posix()
        key = posix_rel.lower()
        if key in lower_map:
            raise ValueError(f"Case-insensitive collision in disc tree: {lower_map[key]!r} vs {posix_rel!r}")
        lower_map[key] = posix_rel

    shift_jis_found = []
    for sjis_name in EXPECTED_SHIFT_JIS_FILES:
        if sjis_name.lower() not in lower_map:
            raise FileNotFoundError(f"Expected Shift-JIS disc file missing: {sjis_name!r}")
        shift_jis_found.append(lower_map[sjis_name.lower()])

    manifest = {
        "file_count": len(files),
        "aif_sha256": aif_digests,
        "shift_jis_files": shift_jis_found,
        "entries": [
            {"guest": rel.as_posix(), "lower": rel.as_posix().lower(), "size": (disc_dir / rel).stat().st_size}
            for rel in files
        ],
    }
    if write_manifest:
        manifest_path = disc_dir / "disc-manifest.json"
        manifest_path.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        print(f"Verified {len(files)} files, 4 AIFs, 3 Shift-JIS entries -> {manifest_path}")
    else:
        print(f"Verified {len(files)} files, 4 AIFs, 3 Shift-JIS entries in {disc_dir}")
    return manifest


def cmd_extract(args: argparse.Namespace) -> None:
    cue = Path(args.cue).resolve()
    out_dir = Path(args.out).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    run_cmd([sys.executable, "-m", "3dokit.disc", str(cue), "--extract", str(out_dir)])
    verify_disc_tree(out_dir, write_manifest=True)


def cmd_generate(args: argparse.Namespace) -> None:
    out_dir = Path(args.out).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    if args.synthetic:
        run_cmd([sys.executable, "-m", "3dokit.recomp", "--optest", "--out", str(out_dir)])
        return

    disc_dir = Path(args.disc).resolve()
    verify_disc_tree(disc_dir, write_manifest=True)

    spec_proc = subprocess.run(
        [sys.executable, str(TOOLS_DIR / "audit_function_inventory.py"), "--print-specs", str(disc_dir)],
        cwd=str(CHECKOUT),
        capture_output=True,
        text=True,
        check=True,
        env={**os.environ, "PYTHONIOENCODING": "utf-8"},
    )
    specs = [line.strip() for line in spec_proc.stdout.splitlines() if line.strip()]
    run_cmd([sys.executable, "-m", "3dokit.recomp", "--out", str(out_dir), "--optest", *specs])

    if not args.skip_selftest_vectors:
        selftest_dir = out_dir / "selftest"
        selftest_dir.mkdir(parents=True, exist_ok=True)
        for spec in specs:
            name = spec.split("=", 1)[0]
            run_cmd([
                sys.executable, "-m", "3dokit.recomp.selftest",
                "--image", spec, "--auto", "--out", str(selftest_dir / f"{name}.txt"),
            ])


def cmd_build(args: argparse.Namespace) -> None:
    build_dir = Path(args.build_dir).resolve()
    cmake_args = [
        "cmake", "-S", str(CHECKOUT), "-B", str(build_dir), "-G", "Ninja",
        f"-DCMAKE_BUILD_TYPE={args.build_type}",
    ]
    if args.generated:
        cmake_args.append(f"-DHAUZER_GENERATED_SOURCE={Path(args.generated).resolve()}")
    if args.sdl:
        cmake_args.append("-DHAUZER_WITH_SDL=ON")
    else:
        cmake_args.append("-DHAUZER_WITH_SDL=OFF")
    if args.xr:
        cmake_args.append("-DHAUZER_WITH_XR=ON")
    if args.compiler:
        cmake_args.append(f"-DCMAKE_CXX_COMPILER={args.compiler}")
    if args.toolchain:
        cmake_args.append(f"-DCMAKE_TOOLCHAIN_FILE={args.toolchain}")
    if args.android_abi:
        cmake_args.extend([
            f"-DANDROID_ABI={args.android_abi}",
            f"-DANDROID_PLATFORM={args.android_platform}",
            "-DBUILD_TESTING=OFF",
        ])
    for extra in args.cmake_arg:
        cmake_args.append(extra)

    run_cmd(cmake_args)
    run_cmd(["cmake", "--build", str(build_dir)])

    if args.test and not args.android_abi:
        run_cmd(["ctest", "--test-dir", str(build_dir), "--output-on-failure"])


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build and prepare Doctor Hauzer Modern/VR.")
    sub = parser.add_subparsers(dest="command", required=True)

    p_ext = sub.add_parser("extract", help="Extract a 3DO CUE/BIN and verify its filesystem.")
    p_ext.add_argument("cue", help="Path to the .cue or .bin disc image.")
    p_ext.add_argument("--out", default=str(CHECKOUT / "build/disc"), help="Output disc directory.")
    p_ext.set_defaults(func=cmd_extract)

    p_ver = sub.add_parser("verify-disc", help="Validate an extracted disc directory.")
    p_ver.add_argument("--disc", default=str(CHECKOUT / "build/disc"), help="Extracted disc directory.")
    p_ver.add_argument("--no-manifest", action="store_true", help="Do not write disc-manifest.json.")
    p_ver.set_defaults(func=lambda a: verify_disc_tree(Path(a.disc).resolve(), write_manifest=not a.no_manifest))

    p_gen = sub.add_parser("generate", help="Run static recompilation on the build host.")
    p_gen.add_argument("--disc", default=str(CHECKOUT / "build/disc"), help="Extracted disc directory.")
    p_gen.add_argument("--out", default=str(CHECKOUT / "build/recomp"), help="Generated C++ output directory.")
    p_gen.add_argument("--synthetic", action="store_true", help="Generate only the synthetic OPTEST module.")
    p_gen.add_argument("--skip-selftest-vectors", action="store_true", help="Skip generating game selftest vector files.")
    p_gen.set_defaults(func=cmd_generate)

    p_bld = sub.add_parser("build", help="Configure and compile a target build with CMake/Ninja.")
    p_bld.add_argument("--build-dir", default=str(CHECKOUT / "build/desktop-sdl"), help="CMake build directory.")
    p_bld.add_argument("--generated", default="", help="Existing generated source directory (empty for synthetic).")
    p_bld.add_argument("--build-type", default="Release", help="CMake build type.")
    p_bld.add_argument("--compiler", default="", help="C++ compiler (e.g. clang++).")
    p_bld.add_argument("--toolchain", default="", help="CMake toolchain file.")
    p_bld.add_argument("--android-abi", default="", help="Android ABI (e.g. arm64-v8a).")
    p_bld.add_argument("--android-platform", default="android-29", help="Android platform level.")
    p_bld.add_argument("--sdl", action="store_true", help="Enable SDL3 desktop frontend.")
    p_bld.add_argument("--xr", action="store_true", help="Enable OpenXR/Vulkan virtual screen frontend.")
    p_bld.add_argument("--test", action="store_true", help="Run ctest after building.")
    p_bld.add_argument("--cmake-arg", action="append", default=[], help="Additional -D... arguments for CMake.")
    p_bld.set_defaults(func=cmd_build)

    args = parser.parse_args(argv)
    args.func(args)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
