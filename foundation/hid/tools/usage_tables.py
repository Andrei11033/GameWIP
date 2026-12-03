#!/usr/bin/env python3
"""Verify or regenerate the pinned HID Usage Tables source data."""

from __future__ import annotations

import argparse
import hashlib
import importlib.metadata
import json
import os
import shutil
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[3]
TOOLS = Path(__file__).resolve().parent
CONFIG_PATH = TOOLS / "usage_tables.json"


def read_config() -> dict[str, Any]:
    config = json.loads(CONFIG_PATH.read_text(encoding="utf-8"))
    version = config.get("version")
    if not isinstance(version, str) or version.count(".") != 1:
        raise ValueError("The pinned HID Usage Tables version is invalid.")
    for key in ("pdfSha256", "attachmentSha256"):
        value = config.get(key)
        if not isinstance(value, str) or len(value) != 64 or any(character not in "0123456789abcdef" for character in value):
            raise ValueError(f"The pinned {key} value is invalid.")
    return config


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def cache_paths(config: dict[str, Any]) -> dict[str, Path]:
    version_root = ROOT / "build" / "gamewip" / "cache" / "hid" / config["version"]
    return {
        "root": version_root,
        "pdf": version_root / f"hut{config['version'].replace('.', '_')}.pdf",
        "json": version_root / config["attachment"],
        "candidate": version_root / "generated" / "usage_data.cpp",
        "generated": ROOT / config["generatedSource"],
    }


def print_file_state(label: str, path: Path, expected_hash: str | None = None) -> None:
    if not path.is_file():
        print(f"{label}: missing ({path})")
        return
    if expected_hash is None:
        print(f"{label}: present ({path})")
        return
    actual_hash = sha256(path)
    state = "verified" if actual_hash == expected_hash else "checksum mismatch"
    print(f"{label}: {state} ({path})")


def check_pypdf(config: dict[str, Any]) -> None:
    try:
        installed = importlib.metadata.version("pypdf")
    except importlib.metadata.PackageNotFoundError as error:
        raise RuntimeError("pypdf is missing; install the declared GameWIP pypdf tool.") from error
    if installed != config["pypdfVersion"]:
        raise RuntimeError(f"Expected pypdf {config['pypdfVersion']}; found {installed}.")


def download_pdf(config: dict[str, Any], path: Path, offline: bool) -> None:
    if path.is_file() and sha256(path) == config["pdfSha256"]:
        return
    if offline:
        raise RuntimeError(f"The pinned HID Usage Tables PDF is not verified in the cache: {path}")

    path.parent.mkdir(parents=True, exist_ok=True)
    temporary_path: Path | None = None
    try:
        request = urllib.request.Request(config["pdfUrl"], headers={"User-Agent": "GameWIP-HID-Usage-Tables/1.0"})
        with (
            urllib.request.urlopen(request, timeout=60) as response,
            tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as temporary,
        ):
            temporary_path = Path(temporary.name)
            digest = hashlib.sha256()
            while chunk := response.read(1024 * 1024):
                temporary.write(chunk)
                digest.update(chunk)
        if digest.hexdigest() != config["pdfSha256"]:
            raise RuntimeError("The downloaded HID Usage Tables PDF does not match its pinned SHA-256.")
        os.replace(temporary_path, path)
        temporary_path = None
    finally:
        if temporary_path is not None:
            temporary_path.unlink(missing_ok=True)


def prepare_json(config: dict[str, Any], paths: dict[str, Path], offline: bool) -> None:
    if paths["json"].is_file() and sha256(paths["json"]) == config["attachmentSha256"]:
        return
    if offline:
        raise RuntimeError(f"The pinned HID Usage Tables JSON is not verified in the cache: {paths['json']}")

    check_pypdf(config)
    paths["json"].parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        [
            sys.executable,
            str(TOOLS / "extract_usage_tables.py"),
            "--input",
            str(paths["pdf"]),
            "--output",
            str(paths["json"]),
        ],
        check=True,
    )
    if sha256(paths["json"]) != config["attachmentSha256"]:
        paths["json"].unlink(missing_ok=True)
        raise RuntimeError("The extracted HID Usage Tables JSON does not match its pinned SHA-256.")


def generate_source(config: dict[str, Any], paths: dict[str, Path]) -> None:
    paths["candidate"].parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        [
            sys.executable,
            str(TOOLS / "generate_usage_data.py"),
            "--input",
            str(paths["json"]),
            "--output",
            str(paths["candidate"]),
            "--version",
            config["version"],
        ],
        check=True,
    )


def show_status(config: dict[str, Any], paths: dict[str, Path]) -> None:
    print(f"HID Usage Tables: {config['version']}")
    print_file_state("PDF", paths["pdf"], config["pdfSha256"])
    print_file_state("JSON attachment", paths["json"], config["attachmentSha256"])
    print_file_state("Generated source", paths["generated"])
    try:
        check_pypdf(config)
        print(f"pypdf: {config['pypdfVersion']}")
    except RuntimeError as error:
        print(f"pypdf: unavailable ({error})")


def replace_generated_source(source: Path, destination: Path) -> None:
    temporary_path: Path | None = None
    try:
        with tempfile.NamedTemporaryFile(dir=destination.parent, delete=False) as temporary:
            temporary_path = Path(temporary.name)
            with source.open("rb") as candidate:
                shutil.copyfileobj(candidate, temporary)
        os.replace(temporary_path, destination)
        temporary_path = None
    finally:
        if temporary_path is not None:
            temporary_path.unlink(missing_ok=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("status", "verify", "regenerate"))
    parser.add_argument(
        "--offline",
        action="store_true",
        help="Use only verified files already in the build cache.",
    )
    arguments = parser.parse_args()

    try:
        config = read_config()
        paths = cache_paths(config)
        if arguments.command == "status":
            show_status(config, paths)
            return 0

        download_pdf(config, paths["pdf"], arguments.offline)
        prepare_json(config, paths, arguments.offline)
        generate_source(config, paths)

        if arguments.command == "verify":
            if paths["candidate"].read_bytes() != paths["generated"].read_bytes():
                print(
                    "The generated HID Usage Tables source differs from the checked-in source.",
                    file=sys.stderr,
                )
                return 1
            print(f"HID Usage Tables {config['version']} source is reproducible.")
            return 0

        replace_generated_source(paths["candidate"], paths["generated"])
        print(f"Regenerated {config['generatedSource']} from HID Usage Tables {config['version']}.")
        return 0
    except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f"HID Usage Tables workflow failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
