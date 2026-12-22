"""Application entry point and Qt application configuration."""

from __future__ import annotations

import argparse
import sys
from collections.abc import Sequence

from PySide6.QtCore import QCoreApplication, QTimer
from PySide6.QtGui import QFont
from PySide6.QtWidgets import QApplication

from . import __version__
from .ui.main_window import MainWindow
from .ui.theme import APP_STYLESHEET

APP_ID = "PulseMonitor"
APP_DISPLAY_NAME = "脉搏数据采集与监测系统"


def _build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="pulse-monitor",
        description="PulseMonitor Qt 桌面端（当前为程序骨架）",
    )
    parser.add_argument(
        "--smoke-test",
        action="store_true",
        help="显示主窗口一小段时间后自动退出，仅用于启动验证",
    )
    return parser


def configure_application(app: QApplication) -> None:
    """Apply identity, style and font. Widgets are deliberately not created here."""
    QCoreApplication.setApplicationName(APP_ID)
    QCoreApplication.setOrganizationName("PulseMonitor")
    QCoreApplication.setApplicationVersion(__version__)
    app.setApplicationDisplayName(APP_DISPLAY_NAME)

    # Fusion keeps the look consistent across Windows Qt platform themes.
    app.setStyle("Fusion")
    font = QFont()
    font.setFamilies(
        [
            "Microsoft YaHei UI",
            "Microsoft YaHei",
            "Noto Sans CJK SC",
            "Segoe UI",
        ]
    )
    font.setPointSize(10)
    app.setFont(font)
    app.setStyleSheet(APP_STYLESHEET)


def create_application(argv: Sequence[str] | None = None) -> QApplication:
    """Create (or reuse) the one QApplication and apply the baseline theme."""
    existing = QApplication.instance()
    if existing is None:
        app = QApplication(list(argv) if argv is not None else sys.argv)
    elif isinstance(existing, QApplication):
        app = existing
    else:
        raise RuntimeError("A non-GUI QCoreApplication already exists.")
    configure_application(app)
    return app


def main(argv: Sequence[str] | None = None) -> int:
    """Launch the Qt desktop shell.

    At this step the application opens one main window only. It does not open
    serial ports, touch a database, start a server, or load a web view.
    """
    raw_args = list(sys.argv if argv is None else argv)
    program = raw_args[0] if raw_args else "pulse-monitor"
    args, qt_args = _build_parser().parse_known_args(raw_args[1:])

    app = create_application([program, *qt_args])
    window = MainWindow()
    window.show()

    if args.smoke_test:
        QTimer.singleShot(800, app.quit)

    exit_code = app.exec()
    if args.smoke_test and exit_code == 0:
        print("SMOKE_OK: PulseMonitor Qt window opened and closed cleanly.")
    return exit_code


if __name__ == "__main__":
    raise SystemExit(main())

