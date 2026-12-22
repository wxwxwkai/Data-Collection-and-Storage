"""Small Qt worker boundary for future file/query/algorithm work.

Qt widgets must stay on the GUI thread. Heavy or potentially blocking work can
be handed to :class:`WorkerThread`, whose results are delivered back through Qt
signals. No signal-processing algorithm or database code is implemented here.
"""

from __future__ import annotations

from collections.abc import Callable
from typing import Any

from PySide6.QtCore import QObject, QThread, Signal, Slot


class FunctionWorker(QObject):
    """Runs one callable in the thread to which this object was moved."""

    started = Signal()
    succeeded = Signal(object)
    failed = Signal(str)
    finished = Signal()

    def __init__(self, task: Callable[[], Any]) -> None:
        super().__init__()
        if not callable(task):
            raise TypeError("task must be callable")
        self._task = task

    @Slot()
    def run(self) -> None:
        self.started.emit()
        try:
            result = self._task()
        except Exception as exc:  # report an ordinary task failure, do not crash Qt
            self.failed.emit(f"{type(exc).__name__}: {exc}")
        else:
            self.succeeded.emit(result)
        finally:
            self.finished.emit()


class WorkerThread(QObject):
    """One-shot QThread owner. Keep it alive until ``finished`` is emitted.

    The wrapper owns the QThread until the wrapper is destroyed, so
    :meth:`is_running` remains safe to call after ``finished``. A used wrapper
    cannot be started again; create a new instance for another job.
    """

    succeeded = Signal(object)
    failed = Signal(str)
    finished = Signal()

    def __init__(
        self,
        task: Callable[[], Any],
        parent: QObject | None = None,
    ) -> None:
        super().__init__(parent)
        self._thread = QThread(self)
        self._worker = FunctionWorker(task)
        self._started = False
        self._worker.moveToThread(self._thread)

        self._thread.started.connect(self._worker.run)
        self._worker.succeeded.connect(self.succeeded)
        self._worker.failed.connect(self.failed)
        self._worker.finished.connect(self._thread.quit)
        self._worker.finished.connect(self._worker.deleteLater)
        self._thread.finished.connect(self._on_thread_finished)

    @Slot()
    def _on_thread_finished(self) -> None:
        # Do not delete the QThread here: Python callers may still query
        # is_running() after receiving finished. It is a child of this object
        # and will be released together with the wrapper.
        self.finished.emit()

    def start(self) -> None:
        if self._started:
            raise RuntimeError("This WorkerThread is one-shot; create a new instance.")
        self._started = True
        self._thread.start()

    def is_running(self) -> bool:
        return self._thread.isRunning()
