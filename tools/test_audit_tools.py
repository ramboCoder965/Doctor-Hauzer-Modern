import json
from pathlib import Path
from struct import unpack_from
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

from audit_artifacts import write_output
from make_low_space_nvram import low_space_volume
from summarize_audit import read_indirect_trace, read_trace


class AuditToolsTest(unittest.TestCase):
    def test_synthetic_low_space_volume_has_consistent_links(self):
        data = low_space_volume()
        self.assertEqual(len(data), 32768)
        anchor, = unpack_from(">I", data, 0x64)
        _, file_start, free_start, header, _ = unpack_from(">5I", data, anchor)
        self.assertEqual(anchor + header, file_start)
        _, following, preceding, file_blocks, file_header, length = unpack_from(">6I", data, file_start)
        self.assertEqual((following, preceding), (free_start, anchor))
        self.assertEqual(file_start + file_blocks, free_start)
        self.assertEqual(file_header + length, file_blocks)
        _, following, preceding, free_blocks, _ = unpack_from(">5I", data, free_start)
        self.assertEqual((following, preceding, free_blocks), (anchor, file_start, 128))
        self.assertEqual(free_start + free_blocks, len(data))

    def test_checkpoint_cannot_overwrite_an_existing_file(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / "test.state"
            write_output(path, b"first", replace=False)
            with self.assertRaises(FileExistsError):
                write_output(path, b"second", replace=False)
            self.assertEqual(path.read_bytes(), b"first")
            self.assertEqual(list(path.parent.iterdir()), [path])

    def test_trace_rejects_invalid_offsets(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / "offsets.tsv"
            path.write_text("00000000\n00000004\n00000004\n", encoding="utf-8")
            self.assertEqual(read_trace(path, 16), {0, 4})
            path.write_text("00000003\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "invalid trace offset"):
                read_trace(path, 16)

    def test_indirect_trace_checks_site_and_target_scope(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / "indirect.tsv"
            header = "source\tkind\ttarget_scope\ttarget\n"
            local = "00000100\tregister\tmodule\t00000200\n"
            external = "00000100\tregister\tabsolute\t00004000\n"
            sites = {0x100: "register"}
            path.write_text(header + local + external + local, encoding="utf-8")
            self.assertEqual(read_indirect_trace(path, sites, 0x300),
                             {(0x100, "module", 0x200), (0x100, "absolute", 0x4000)})
            for invalid in (local.replace("00000100", "00000104"),
                            local.replace("00000200", "00000300"),
                            external.replace("00004000", "00004002")):
                with self.subTest(invalid=invalid):
                    path.write_text(header + invalid, encoding="utf-8")
                    with self.assertRaisesRegex(ValueError, "invalid indirect transfer"):
                        read_indirect_trace(path, sites, 0x300)

    def test_invalid_replay_never_creates_save_data(self):
        runner = Path(__file__).with_name("audit_opera.py")
        with TemporaryDirectory() as directory:
            root = Path(directory)
            pad = root / "pad.json"
            for presses, message in (
                ([[0, 10, "unknown"]], "unknown button"),
                ([[2, 2, "up"]], "outside the run or empty"),
                ([[0, 11, "up"]], "outside the run or empty"),
                ([[True, 5, "up"]], "outside the run or empty"),
            ):
                with self.subTest(presses=presses):
                    pad.write_text(json.dumps(presses), encoding="utf-8")
                    result = subprocess.run(
                        [sys.executable, str(runner), "--tag", "bad", "--frames", "10",
                         "--audit-root", str(root), "--pad", str(pad)],
                        capture_output=True, text=True, timeout=5,
                    )
                    self.assertEqual(result.returncode, 2)
                    self.assertIn(message, result.stderr)
                    self.assertFalse((root / "opera-run").exists())

    def test_verify_disc_tree_rejects_incomplete_directory(self):
        from build_project import verify_disc_tree

        with TemporaryDirectory() as directory:
            with self.assertRaisesRegex(ValueError, "Expected 366 disc files"):
                verify_disc_tree(Path(directory), write_manifest=False)


if __name__ == "__main__":
    unittest.main()
