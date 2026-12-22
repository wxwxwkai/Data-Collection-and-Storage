"""Native Qt main window: sidebar, six placeholder pages and status chrome."""

from __future__ import annotations

from PySide6.QtCore import QPointF, QSize, Qt
from PySide6.QtGui import QColor, QPainter, QPainterPath, QPen
from PySide6.QtWidgets import (
    QButtonGroup,
    QFrame,
    QHBoxLayout,
    QLabel,
    QMainWindow,
    QPushButton,
    QSizePolicy,
    QStackedWidget,
    QVBoxLayout,
    QWidget,
)

from .. import __version__
from .pages import PAGE_SPECS, PageSpec


class PulseMark(QWidget):
    """Small programmatic mark drawn with QPainter (no image/web asset)."""

    def __init__(self, parent: QWidget | None = None, size: int = 42) -> None:
        super().__init__(parent)
        self._size = size
        self.setFixedSize(size, size)
        self.setAccessibleName("PulseMonitor 图形标识")

    def sizeHint(self) -> QSize:
        return QSize(self._size, self._size)

    def paintEvent(self, event) -> None:  # noqa: N802 - Qt naming convention
        del event
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(QColor("#6DE1CC"))
        painter.drawRoundedRect(0, 0, self._size - 1, self._size - 1, 12, 12)

        points = (
            (0.12, 0.54),
            (0.30, 0.54),
            (0.39, 0.24),
            (0.50, 0.79),
            (0.60, 0.40),
            (0.68, 0.54),
            (0.88, 0.54),
        )
        path = QPainterPath()
        path.moveTo(QPointF(points[0][0] * self._size, points[0][1] * self._size))
        for x, y in points[1:]:
            path.lineTo(QPointF(x * self._size, y * self._size))
        pen = QPen(QColor("#0B302E"), 2.5)
        pen.setCapStyle(Qt.PenCapStyle.RoundCap)
        pen.setJoinStyle(Qt.PenJoinStyle.RoundJoin)
        painter.setPen(pen)
        painter.setBrush(Qt.BrushStyle.NoBrush)
        painter.drawPath(path)
        painter.end()


class PlaceholderPage(QWidget):
    """A deliberately honest placeholder that states planned scope and boundary."""

    def __init__(self, spec: PageSpec, parent: QWidget | None = None) -> None:
        super().__init__(parent)
        self.spec = spec
        self.setObjectName(f"page_{spec.key}")
        self.setProperty("page_key", spec.key)

        root = QVBoxLayout(self)
        root.setContentsMargins(0, 0, 0, 0)
        root.setSpacing(18)

        root.addWidget(self._build_hero(spec))

        lower = QHBoxLayout()
        lower.setSpacing(18)
        lower.addWidget(self._build_planned(spec), 3)
        lower.addWidget(self._build_boundary(spec), 2)
        root.addLayout(lower, 1)

    @staticmethod
    def _build_hero(spec: PageSpec) -> QFrame:
        hero = QFrame()
        hero.setObjectName("heroCard")
        hero.setMinimumHeight(172)
        layout = QHBoxLayout(hero)
        layout.setContentsMargins(30, 23, 24, 23)
        layout.setSpacing(18)

        left = QVBoxLayout()
        left.setSpacing(12)
        chip = QLabel(spec.status)
        chip.setObjectName("statusChip")
        chip.setSizePolicy(QSizePolicy.Policy.Maximum, QSizePolicy.Policy.Fixed)
        left.addWidget(chip)
        summary = QLabel(spec.summary)
        summary.setObjectName("heroSummary")
        summary.setWordWrap(True)
        left.addWidget(summary)
        left.addStretch(1)
        layout.addLayout(left, 1)

        number = QLabel(spec.number)
        number.setObjectName("heroNumber")
        number.setAlignment(Qt.AlignmentFlag.AlignRight | Qt.AlignmentFlag.AlignVCenter)
        number.setMinimumWidth(130)
        layout.addWidget(number, 0, Qt.AlignmentFlag.AlignVCenter)
        return hero

    @staticmethod
    def _build_planned(spec: PageSpec) -> QFrame:
        card = QFrame()
        card.setObjectName("plannedCard")
        card.setMinimumHeight(218)
        layout = QVBoxLayout(card)
        layout.setContentsMargins(26, 23, 26, 23)
        layout.setSpacing(14)

        caption = QLabel("本页将承载")
        caption.setObjectName("cardCaption")
        layout.addWidget(caption)

        for index, item in enumerate(spec.planned, start=1):
            row = QHBoxLayout()
            row.setSpacing(12)
            badge = QLabel(f"{index:02d}")
            badge.setObjectName("planIndex")
            badge.setAlignment(Qt.AlignmentFlag.AlignCenter)
            row.addWidget(badge, 0, Qt.AlignmentFlag.AlignTop)
            text = QLabel(item)
            text.setObjectName("planText")
            text.setWordWrap(True)
            row.addWidget(text, 1)
            layout.addLayout(row)
        layout.addStretch(1)
        return card

    @staticmethod
    def _build_boundary(spec: PageSpec) -> QFrame:
        card = QFrame()
        card.setObjectName("boundaryCard")
        card.setMinimumHeight(218)
        layout = QVBoxLayout(card)
        layout.setContentsMargins(25, 23, 25, 23)
        layout.setSpacing(14)

        caption = QLabel("当前边界")
        caption.setObjectName("boundaryCaption")
        layout.addWidget(caption)
        text = QLabel(spec.boundary)
        text.setObjectName("boundaryText")
        text.setWordWrap(True)
        text.setAlignment(Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignTop)
        layout.addWidget(text)
        layout.addStretch(1)
        return card


class MainWindow(QMainWindow):
    """One native window with six navigation destinations and no business logic."""

    def __init__(self) -> None:
        super().__init__()
        self.setObjectName("mainWindow")
        self.setWindowTitle("脉搏数据采集与监测系统 · Qt 软件骨架")
        self.resize(1240, 800)
        self.setMinimumSize(1080, 720)

        self._specs = PAGE_SPECS
        self._buttons: list[QPushButton] = []
        self._pages: list[PlaceholderPage] = []

        root = QWidget()
        root.setObjectName("appRoot")
        self.setCentralWidget(root)
        root_layout = QHBoxLayout(root)
        root_layout.setContentsMargins(0, 0, 0, 0)
        root_layout.setSpacing(0)

        root_layout.addWidget(self._build_sidebar())
        root_layout.addWidget(self._build_content(), 1)

        self._nav_group.idClicked.connect(self._set_current_page)
        self._set_current_page(0)

    # --- construction helpers -------------------------------------------------
    def _build_sidebar(self) -> QFrame:
        sidebar = QFrame()
        sidebar.setObjectName("sidebar")
        sidebar.setFixedWidth(272)
        layout = QVBoxLayout(sidebar)
        layout.setContentsMargins(22, 26, 22, 22)
        layout.setSpacing(0)

        brand = QHBoxLayout()
        brand.setSpacing(12)
        brand.addWidget(PulseMark(size=42), 0, Qt.AlignmentFlag.AlignVCenter)
        titles = QVBoxLayout()
        titles.setSpacing(2)
        title = QLabel("脉搏数据监测")
        title.setObjectName("brandTitle")
        subtitle = QLabel("教学观察 · Qt 桌面端")
        subtitle.setObjectName("brandSubtitle")
        titles.addWidget(title)
        titles.addWidget(subtitle)
        brand.addLayout(titles, 1)
        layout.addLayout(brand)
        layout.addSpacing(34)

        caption = QLabel("工作导航")
        caption.setObjectName("sectionCaption")
        layout.addWidget(caption)
        layout.addSpacing(11)

        self._nav_group = QButtonGroup(self)
        self._nav_group.setExclusive(True)
        for index, spec in enumerate(self._specs):
            button = QPushButton(f"{spec.number}    {spec.nav_title}")
            button.setObjectName("navButton")
            button.setProperty("page_key", spec.key)
            button.setCheckable(True)
            button.setCursor(Qt.CursorShape.PointingHandCursor)
            button.setToolTip(f"{spec.title} · {spec.priority}")
            button.setAccessibleName(spec.nav_title)
            self._nav_group.addButton(button, index)
            self._buttons.append(button)
            layout.addWidget(button)
            layout.addSpacing(6)

        layout.addStretch(1)

        footer = QFrame()
        footer.setObjectName("sideFoot")
        footer_layout = QVBoxLayout(footer)
        footer_layout.setContentsMargins(16, 14, 16, 15)
        footer_layout.setSpacing(5)
        foot_caption = QLabel("当前阶段")
        foot_caption.setObjectName("footCaption")
        foot_title = QLabel("Qt 桌面骨架")
        foot_title.setObjectName("footTitle")
        foot_text = QLabel(f"v{__version__} · 占位界面\n未连接真实硬件 · 无 Web 依赖")
        foot_text.setObjectName("footText")
        foot_text.setWordWrap(True)
        footer_layout.addWidget(foot_caption)
        footer_layout.addWidget(foot_title)
        footer_layout.addSpacing(3)
        footer_layout.addWidget(foot_text)
        layout.addWidget(footer)
        return sidebar

    def _build_content(self) -> QWidget:
        content = QWidget()
        content.setObjectName("contentArea")
        layout = QVBoxLayout(content)
        layout.setContentsMargins(38, 28, 38, 20)
        layout.setSpacing(0)

        header = QHBoxLayout()
        header.setSpacing(18)
        titles = QVBoxLayout()
        titles.setSpacing(5)
        self._eyebrow = QLabel()
        self._eyebrow.setObjectName("eyebrow")
        self._page_title = QLabel()
        self._page_title.setObjectName("pageTitle")
        titles.addWidget(self._eyebrow)
        titles.addWidget(self._page_title)
        header.addLayout(titles, 1)

        badge = QLabel("软件骨架 · 占位界面")
        badge.setObjectName("stageBadge")
        badge.setSizePolicy(QSizePolicy.Policy.Maximum, QSizePolicy.Policy.Fixed)
        header.addWidget(badge, 0, Qt.AlignmentFlag.AlignTop)
        layout.addLayout(header)
        layout.addSpacing(22)

        self._stack = QStackedWidget()
        self._stack.setObjectName("pageStack")
        for spec in self._specs:
            page = PlaceholderPage(spec)
            self._pages.append(page)
            self._stack.addWidget(page)
        layout.addWidget(self._stack, 1)
        layout.addSpacing(15)

        footer_row = QHBoxLayout()
        footer_row.setSpacing(8)
        strong = QLabel("本地 Qt Widgets 应用")
        strong.setObjectName("footerStrong")
        note = QLabel("· 仅用于教学观察，不作为诊断依据 · 当前页面均为占位，不代表已实现功能")
        note.setObjectName("footerNote")
        note.setWordWrap(True)
        footer_row.addWidget(strong)
        footer_row.addWidget(note, 1)
        layout.addLayout(footer_row)
        return content

    # --- public inspection helpers (used by smoke tests) ----------------------
    def navigation_buttons(self) -> tuple[QPushButton, ...]:
        return tuple(self._buttons)

    def page_stack(self) -> QStackedWidget:
        return self._stack

    @property
    def current_page_key(self) -> str:
        return self._specs[self._stack.currentIndex()].key

    @property
    def heading_text(self) -> str:
        return self._page_title.text()

    # --- slots ---------------------------------------------------------------
    def _set_current_page(self, index: int) -> None:
        if not 0 <= index < len(self._specs):
            return
        spec = self._specs[index]
        self._stack.setCurrentIndex(index)
        self._page_title.setText(spec.title)
        self._eyebrow.setText(f"{spec.number} / 06   ·   {spec.priority}")
        button = self._buttons[index]
        if not button.isChecked():
            button.setChecked(True)

