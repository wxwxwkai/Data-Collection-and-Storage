"""The skeleton resolves local data paths without creating data by accident."""

from __future__ import annotations

import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from pulse_monitor.core import paths


class DataPathTests(unittest.TestCase):
    def test_override_is_resolved_but_not_created_until_requested(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            override = Path(temp_dir) / "nested" / "runtime-data"
            with patch.dict(os.environ, {paths.DATA_DIR_ENV: str(override)}):
                self.assertEqual(paths.data_dir(), override.resolve())
                self.assertFalse(override.exists())
                self.assertEqual(
                    paths.database_path(),
                    override.resolve() / paths.DATABASE_FILENAME,
                )
                self.assertEqual(paths.exports_dir().name, "exports")
                self.assertEqual(paths.backups_dir().name, "backups")
                self.assertEqual(paths.ensure_data_dir(), override.resolve())
                self.assertTrue(override.is_dir())

    def test_default_location_is_per_user_pulsemonitor_folder(self) -> None:
        with patch.dict(os.environ, {}, clear=False):
            os.environ.pop(paths.DATA_DIR_ENV, None)
            directory = paths.data_dir()
        self.assertEqual(directory.name, paths.APP_DATA_FOLDER)
        self.assertEqual(directory, directory.resolve())


if __name__ == "__main__":
    unittest.main()

