"""Verify the dependency lock schema's Git and archive contracts."""

import copy
import json
import unittest
from pathlib import Path

from jsonschema import Draft202012Validator

ROOT = Path(__file__).resolve().parents[2]


class DependencySchemaTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        schema = json.loads((ROOT / "scripts/schemas/dependencies.schema.json").read_text(encoding="utf-8"))
        cls.validator = Draft202012Validator(schema)
        cls.lock = json.loads((ROOT / "scripts/config/dependencies.json").read_text(encoding="utf-8"))

    def test_existing_git_and_archive_entries_are_valid(self):
        self.assertTrue(self.validator.is_valid(self.lock))

    def test_invalid_git_metadata_is_rejected(self):
        for field, value in (("commit", "invalid"), ("cacheDirectory", ".."), ("repository", " ")):
            with self.subTest(field=field):
                lock = copy.deepcopy(self.lock)
                lock["dependencies"]["tracy"][field] = value
                self.assertFalse(self.validator.is_valid(lock))

    def test_invalid_archive_metadata_is_rejected(self):
        for field, value in (
            ("sha512", "invalid"),
            ("archiveFile", "../archive"),
            ("validationFile", "native/../outside"),
            ("validationFile", "/absolute"),
        ):
            with self.subTest(field=field, value=value):
                lock = copy.deepcopy(self.lock)
                lock["dependencies"]["gameinput"][field] = value
                self.assertFalse(self.validator.is_valid(lock))

        lock = copy.deepcopy(self.lock)
        del lock["dependencies"]["gameinput"]["validationFile"]
        self.assertFalse(self.validator.is_valid(lock))

        lock = copy.deepcopy(self.lock)
        lock["dependencies"]["gameinput"]["repository"] = "repo"
        self.assertFalse(self.validator.is_valid(lock))


if __name__ == "__main__":
    unittest.main()
