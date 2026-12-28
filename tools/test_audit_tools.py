import json
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest

from audit_artifacts import write_output
from summarize_audit import read_trace


class AuditToolsTest(unittest.TestCase):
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


if __name__ == "__main__":
    unittest.main()
