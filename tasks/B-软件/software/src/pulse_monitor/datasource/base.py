"""Data-source boundary for step 2 — deliberately no frame protocol here.

The concrete serial protocol and the synthetic/replay source are later steps.
Do not add guessed serial fields to this module before A's protocol documents
are frozen. The boundary only says that a source can be started/stopped and can
publish connection state, sample batches and failures.
"""

from __future__ import annotations

from enum import Enum

from PySide6.QtCore import QObject, Signal


class SourceKind(str, Enum):
    """Origin categories that must remain distinguishable in UI and storage."""

    SIMULATED = "SIMULATED"
    SERIAL_DEVICE = "SERIAL_DEVICE"


class DataSource(QObject):
    """Abstract boundary implemented later by simulated and serial sources.

    ``samples_available`` carries an opaque batch object in this skeleton. Its
    concrete payload shape is intentionally undefined until the protocol is
    frozen and the storage/processing contracts are designed.
    """

    connection_changed = Signal(bool)
    samples_available = Signal(object)
    error_occurred = Signal(str)

    @property
    def kind(self) -> SourceKind:
        raise NotImplementedError("数据源边界尚未实现具体来源。")

    @property
    def origin_label(self) -> str:
        """UI/storage marker. A simulated source must return exactly SIMULATED."""
        raise NotImplementedError("数据源边界尚未实现具体来源标识。")

    @property
    def is_connected(self) -> bool:
        raise NotImplementedError("数据源边界尚未实现连接状态。")

    def start(self) -> None:
        raise NotImplementedError("当前为骨架：不打开串口，也不启动任何采集。")

    def stop(self) -> None:
        raise NotImplementedError("当前为骨架：没有运行中的数据源。")

