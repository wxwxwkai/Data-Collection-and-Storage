"""Allow ``python -m pulse_monitor`` to launch the desktop application."""

from .app import main

if __name__ == "__main__":
    raise SystemExit(main())

