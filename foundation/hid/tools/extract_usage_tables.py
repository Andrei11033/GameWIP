#!/usr/bin/env python3
"""Extract the official HID Usage Tables JSON attachment from the pinned PDF."""

from __future__ import annotations

import argparse
import sys
from pathlib import Path


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, type=Path, help="Official USB-IF HID Usage Tables PDF")
    parser.add_argument("--output", required=True, type=Path, help="Extracted JSON output path")
    arguments = parser.parse_args()

    try:
        from pypdf import PdfReader
    except ImportError:
        print("pypdf is unavailable; run the GameWIP tool setup first.", file=sys.stderr)
        return 2

    try:
        attachments = PdfReader(arguments.input).attachments
        data = attachments.get("HidUsageTables.json")
        if data is None or len(data) != 1:
            print("The PDF does not contain exactly one HidUsageTables.json attachment.", file=sys.stderr)
            return 1

        arguments.output.parent.mkdir(parents=True, exist_ok=True)
        arguments.output.write_bytes(data[0])
    except (OSError, ValueError) as error:
        print(f"Could not extract the HID Usage Tables attachment: {error}", file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
