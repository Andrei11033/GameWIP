#!/usr/bin/env python3
"""Validate every GameWIP-owned JSON registry with a conforming Draft 2020-12 implementation."""

from __future__ import annotations

import json
from pathlib import Path

from jsonschema import Draft202012Validator
from referencing import Registry, Resource

ROOT = Path(__file__).resolve().parents[2]
REGISTRIES = {
    ROOT / "scripts/config/project.json": ROOT / "scripts/schemas/project.schema.json",
    ROOT / "scripts/config/commands.json": ROOT / "scripts/schemas/commands.schema.json",
    ROOT / "scripts/config/project-tools.json": ROOT / "scripts/schemas/project-tools.schema.json",
    ROOT / "scripts/config/build-targets.json": ROOT / "scripts/schemas/build-targets.schema.json",
    ROOT / "scripts/config/dependencies.json": ROOT / "scripts/schemas/dependencies.schema.json",
    ROOT / "scripts/setup/config/setup.json": ROOT / "scripts/schemas/setup.schema.json",
    ROOT / "scripts/setup/config/editors.json": ROOT / "scripts/schemas/editors.schema.json",
    ROOT / "scripts/setup/platform/linux/host.json": ROOT / "scripts/schemas/linux-host.schema.json",
    ROOT / "config/quality/file-ownership.json": ROOT / "scripts/schemas/quality-file-ownership.schema.json",
    ROOT / "config/quality/hygiene.json": ROOT / "scripts/schemas/hygiene.schema.json",
}
SHARED_SCHEMAS = {
    ROOT / "scripts/schemas/option.schema.json",
}


def read_json(path: Path) -> object:
    return json.loads(path.read_text(encoding="utf-8-sig"))


def main() -> int:
    failures: list[str] = []
    schemas: dict[Path, dict] = {}
    schema_registry = Registry()

    # Load shared schemas before validating any configuration registry.
    for schema_path in sorted(set(REGISTRIES.values()) | SHARED_SCHEMAS):
        schema = read_json(schema_path)

        if schema.get("$schema") != "https://json-schema.org/draft/2020-12/schema":
            failures.append(f"{schema_path.relative_to(ROOT)}: schema must declare Draft 2020-12")
            continue
        Draft202012Validator.check_schema(schema)
        schemas[schema_path] = schema
        schema_id = schema.get("$id")

        if schema_id is not None:
            schema_registry = schema_registry.with_resource(schema_id, Resource.from_contents(schema))

    # Validate each authoritative registry against its declared schema.
    for registry_path, schema_path in REGISTRIES.items():
        schema = schemas.get(schema_path)

        if schema is None:
            continue
        validator = Draft202012Validator(schema, registry=schema_registry)
        errors = sorted(validator.iter_errors(read_json(registry_path)), key=lambda error: list(error.absolute_path))

        if errors:
            for error in errors:
                location = ".".join(str(part) for part in error.absolute_path) or "$"
                failures.append(f"{registry_path.relative_to(ROOT)}:{location}: {error.message}")
        else:
            print(f"Validated {registry_path.relative_to(ROOT)}")

    if failures:
        print("Configuration schema validation failed:")

        for failure in failures:
            print(f"  - {failure}")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
