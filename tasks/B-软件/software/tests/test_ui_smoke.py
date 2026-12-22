"""Headless smoke tests for the native Qt Widgets shell."""

from __future__ import annotations

import ast
import os
import sys
import unittest
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtWidgets import QLabel, QMainWindow, QStackedWidget  # noqa: E402

from pulse_monitor.app import create_application  # noqa: E402
from pulse_monitor.ui.main_window import MainWindow  # noqa: E402
from pulse_monitor.ui.pages import PAGE_SPECS  # noqa: E402

PROJECT_ROOT = Path(__file__).resolve().parents[1]
SOURCE_ROOT = PROJECT_ROOT / "src"
BANNED_IMPORTS = (
    "PySide6.QtWebEngine",
    "PySide6.QtWebEngineCore",
    "PySide6.QtWebEngineWidgets",
    "PySide6.QtWebChannel",
    "PySide6.QtWebView",
    "PySide6.QtWebSockets",
    "flask",
    "fastapi",
    "django",
    "starlette",
    "uvicorn",
    "aiohttp",
    "selenium",
    "playwright",
    "webview",
)


class MainWindowSmokeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.app = create_application(["pulse-monitor-tests"])

    def setUp(self) -> None:
        self.window = MainWindow()
        self.window.show()
        self.app.processEvents()

    def tearDown(self) -> None:
        self.window.close()
        self.app.processEvents()

    def test_native_window_starts_with_six_placeholder_pages(self) -> None:
        self.assertIsInstance(self.window, QMainWindow)
        self.assertIn("Qt 软件骨架", self.window.windowTitle())
        self.assertTrue(self.window.isVisible())
        self.assertEqual(len(PAGE_SPECS), 6)
        self.assertEqual(len({spec.key for spec in PAGE_SPECS}), 6)

        stack = self.window.page_stack()
        self.assertIsInstance(stack, QStackedWidget)
        self.assertEqual(stack.count(), 6)
        self.assertEqual(len(self.window.navigation_buttons()), 6)
        self.assertEqual(stack.currentIndex(), 0)
        self.assertEqual(self.window.current_page_key, "subject_device")
        self.assertEqual(self.window.heading_text, PAGE_SPECS[0].title)

    def test_sidebar_buttons_switch_all_pages_and_show_boundary(self) -> None:
        buttons = self.window.navigation_buttons()
        stack = self.window.page_stack()
        for index, (button, spec) in enumerate(zip(buttons, PAGE_SPECS, strict=True)):
            self.assertEqual(button.accessibleName(), spec.nav_title)
            self.assertEqual(button.property("page_key"), spec.key)
            button.click()
            self.app.processEvents()
            self.assertTrue(button.isChecked())
            self.assertEqual(stack.currentIndex(), index)
            self.assertEqual(self.window.current_page_key, spec.key)
            self.assertEqual(self.window.heading_text, spec.title)
            self.assertEqual(stack.currentWidget().objectName(), f"page_{spec.key}")
            self.assertEqual(sum(b.isChecked() for b in buttons), 1)
            labels = stack.currentWidget().findChildren(QLabel)
            combined = "\n".join(label.text() for label in labels)
            self.assertIn("当前边界", combined)
            self.assertIn(spec.boundary, combined)

    def test_no_web_runtime_module_or_forbidden_import_is_used(self) -> None:
        loaded = [name.lower() for name in sys.modules]
        for marker in (
            "webengine",
            "qwebengine",
            "qtwebview",
            "flask",
            "fastapi",
            "django",
            "starlette",
            "uvicorn",
            "selenium",
            "playwright",
        ):
            self.assertFalse(
                any(marker in name for name in loaded),
                f"forbidden runtime module loaded: {marker}",
            )

        for path in SOURCE_ROOT.rglob("*.py"):
            tree = ast.parse(path.read_text(encoding="utf-8"), filename=str(path))
            for node in ast.walk(tree):
                if isinstance(node, ast.Import):
                    names = [alias.name for alias in node.names]
                elif isinstance(node, ast.ImportFrom) and node.module:
                    names = [node.module]
                else:
                    continue
                for imported in names:
                    for banned in BANNED_IMPORTS:
                        self.assertFalse(
                            imported == banned or imported.startswith(banned + "."),
                            f"{path.name} imports forbidden dependency {imported}",
                        )

        requirements = [
            line.strip()
            for line in (PROJECT_ROOT / "requirements.txt").read_text(
                encoding="utf-8"
            ).splitlines()
            if line.strip() and not line.lstrip().startswith("#")
        ]
        self.assertEqual(requirements, ["PySide6-Essentials==6.12.1"])

    def test_stage_badge_keeps_placeholder_status_visible(self) -> None:
        badge = self.window.findChild(QLabel, "stageBadge")
        self.assertIsNotNone(badge)
        self.assertIn("占位界面", badge.text())
        self.window.navigation_buttons()[1].click()
        self.app.processEvents()
        chip = self.window.page_stack().currentWidget().findChild(QLabel, "statusChip")
        self.assertIsNotNone(chip)
        self.assertIn("等待协议与校准文档冻结", chip.text())


if __name__ == "__main__":
    unittest.main()

