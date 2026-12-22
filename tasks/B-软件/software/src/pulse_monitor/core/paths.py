"""Local-only data locations, reserved for the later SQLite and export steps.

Step 2 only computes paths. It does not create the data directory or a database.
Set ``PULSE_MONITOR_DATA_DIR`` to redirect all runtime data to another folder.
"""

from __future__ import annotations

import os
import sys
from pathlib import Path

DATA_DIR_ENV = "PULSE_MONITOR_DATA_DIR"
APP_DATA_FOLDER = "PulseMonitor"
DATABASE_FILENAME = "pulse_monitor.sqlite3"


def data_dir() -> Path:
    """Return the planned per-user runtime data directory (without creating it)."""
    override = os.environ.get(DATA_DIR_ENV, "").strip()
    if override:
        return Path(override).expanduser().resolve()

    if sys.platform == "win32":
        base = Path(os.environ.get("LOCALAPPDATA") or Path.home() / "AppData" / "Local")
    elif sys.platform == "darwin":
        base = Path.home() / "Library" / "Application Support"
    else:
        base = Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share")
    return base / APP_DATA_FOLDER


def ensure_data_dir() -> Path:
    """Create the planned data directory when a later persistence step needs it."""
    directory = data_dir()
    directory.mkdir(parents=True, exist_ok=True)
    return directory


def database_path() -> Path:
    return data_dir() / DATABASE_FILENAME


def exports_dir() -> Path:
    return data_dir() / "exports"


def backups_dir() -> Path:
    return data_dir() / "backups"

