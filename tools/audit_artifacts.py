"""Shared paths and output handling for the local audit tools."""
import os
from pathlib import Path
import re
from tempfile import NamedTemporaryFile

CHECKOUT = Path(__file__).resolve().parents[1]
AUDIT_ROOT = CHECKOUT / "build/coverage-audit"
TAG_PATTERN = re.compile(r"[A-Za-z0-9][A-Za-z0-9_-]*")


def write_output(path, data, *, replace=True):
    output = NamedTemporaryFile(dir=path.parent, prefix=f".{path.name}.", delete=False)
    temporary_path = Path(output.name)
    try:
        with output:
            output.write(data)
        if replace:
            temporary_path.replace(path)
        else:
            os.link(temporary_path, path)
    finally:
        temporary_path.unlink(missing_ok=True)
