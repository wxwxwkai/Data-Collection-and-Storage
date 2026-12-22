"""Smoke tests for the skeleton's origin and worker-thread boundaries."""

from __future__ import annotations

import os
import threading
import unittest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtCore import QEventLoop, QTimer  # noqa: E402

from pulse_monitor.app import create_application  # noqa: E402
from pulse_monitor.datasource import DataSource, SourceKind  # noqa: E402
from pulse_monitor.processing import WorkerThread  # noqa: E402


class BoundaryTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.app = create_application(["pulse-monitor-boundary-tests"])

    def _run_worker(self, task) -> tuple[WorkerThread, dict, bool]:
        outcomes = {"succeeded": [], "failed": [], "finished": 0}
        loop = QEventLoop()
        worker = WorkerThread(task)
        worker.succeeded.connect(lambda value: outcomes["succeeded"].append(value))
        worker.failed.connect(lambda message: outcomes["failed"].append(message))

        def on_finished() -> None:
            outcomes["finished"] += 1
            loop.quit()

        worker.finished.connect(on_finished)
        timer = QTimer()
        timer.setSingleShot(True)
        timer.timeout.connect(loop.quit)
        timer.start(5000)
        worker.start()
        loop.exec()
        timer.stop()
        self.app.processEvents()
        return worker, outcomes, outcomes["finished"] == 0

    def test_source_kind_keeps_simulated_marker_explicit(self) -> None:
        self.assertEqual(SourceKind.SIMULATED.value, "SIMULATED")
        self.assertEqual(SourceKind.SERIAL_DEVICE.value, "SERIAL_DEVICE")

    def test_base_data_source_cannot_pretend_to_be_connected(self) -> None:
        source = DataSource()
        with self.assertRaises(NotImplementedError):
            _ = source.kind
        with self.assertRaises(NotImplementedError):
            _ = source.origin_label
        with self.assertRaises(NotImplementedError):
            _ = source.is_connected
        with self.assertRaises(NotImplementedError):
            source.start()
        with self.assertRaises(NotImplementedError):
            source.stop()

    def test_worker_runs_off_gui_thread_and_delivers_result(self) -> None:
        main_thread_id = threading.get_ident()
        worker, outcomes, timed_out = self._run_worker(
            lambda: {"thread_id": threading.get_ident(), "value": 42}
        )
        self.assertFalse(timed_out, "worker did not finish within 5 seconds")
        self.assertEqual(outcomes["finished"], 1)
        self.assertEqual(outcomes["failed"], [])
        self.assertEqual(len(outcomes["succeeded"]), 1)
        result = outcomes["succeeded"][0]
        self.assertEqual(result["value"], 42)
        self.assertNotEqual(result["thread_id"], main_thread_id)
        self.assertFalse(worker.is_running())
        with self.assertRaisesRegex(RuntimeError, "one-shot"):
            worker.start()

    def test_worker_reports_failure_and_still_finishes(self) -> None:
        def failing_task() -> None:
            raise RuntimeError("synthetic task failure")

        worker, outcomes, timed_out = self._run_worker(failing_task)
        self.assertFalse(timed_out, "worker did not finish within 5 seconds")
        self.assertEqual(outcomes["finished"], 1)
        self.assertEqual(outcomes["succeeded"], [])
        self.assertEqual(outcomes["failed"], ["RuntimeError: synthetic task failure"])
        self.assertFalse(worker.is_running())


if __name__ == "__main__":
    unittest.main()
