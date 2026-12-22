"""Visual language for the native Qt Widgets shell.

Qt Style Sheets only; there is no HTML/CSS engine, QWebEngine or web asset.
"""

from __future__ import annotations

APP_STYLESHEET = r"""
QMainWindow {
    background-color: #F2F6F4;
}
QWidget#appRoot {
    background-color: #F2F6F4;
}

/* ---------- Sidebar ---------- */
QFrame#sidebar {
    background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
                                stop:0 #0A2928, stop:0.55 #0E3432, stop:1 #123E3B);
    border: none;
}
QFrame#sidebar QLabel {
    background: transparent;
    color: #E8F5F2;
}
QLabel#brandTitle {
    color: #F7FFFD;
    font-size: 21px;
    font-weight: 700;
}
QLabel#brandSubtitle {
    color: #91BDB7;
    font-size: 12px;
}
QLabel#sectionCaption {
    color: #76A9A2;
    font-size: 11px;
    font-weight: 600;
    letter-spacing: 2px;
}
QPushButton#navButton {
    background-color: transparent;
    color: #BBD5D1;
    border: none;
    border-left: 4px solid transparent;
    border-radius: 9px;
    text-align: left;
    padding: 0px 14px;
    min-height: 48px;
    font-size: 15px;
    font-weight: 500;
}
QPushButton#navButton:hover {
    background-color: #153F3D;
    color: #F2FFFC;
}
QPushButton#navButton:checked {
    background-color: #1B4B47;
    border-left: 4px solid #6DE1CC;
    color: #FFFFFF;
    font-weight: 600;
}
QPushButton#navButton:focus {
    border: 1px solid #6DE1CC;
}
QFrame#sideFoot {
    background-color: #143B39;
    border: 1px solid #24514D;
    border-radius: 12px;
}
QFrame#sideFoot QLabel {
    color: #B9D8D3;
    background: transparent;
}
QLabel#footCaption {
    color: #6DE1CC;
    font-size: 11px;
    font-weight: 600;
    letter-spacing: 1px;
}
QLabel#footTitle {
    color: #F1FFFC;
    font-size: 14px;
    font-weight: 600;
}
QLabel#footText {
    color: #93B9B3;
    font-size: 12px;
}

/* ---------- Header ---------- */
QWidget#contentArea {
    background-color: #F2F6F4;
}
QLabel#eyebrow {
    color: #2C7F73;
    font-size: 12px;
    font-weight: 600;
    letter-spacing: 1px;
}
QLabel#pageTitle {
    color: #123432;
    font-size: 30px;
    font-weight: 700;
}
QLabel#stageBadge {
    color: #375F59;
    background-color: #E2EFEB;
    border: 1px solid #C5DDD7;
    border-radius: 14px;
    padding: 7px 14px;
    font-size: 12px;
    font-weight: 600;
}

/* ---------- Page cards ---------- */
QFrame#heroCard {
    background-color: #FFFFFF;
    border: 1px solid #D9E6E2;
    border-radius: 18px;
}
QFrame#plannedCard {
    background-color: #FFFFFF;
    border: 1px solid #D9E6E2;
    border-radius: 16px;
}
QFrame#boundaryCard {
    background-color: #FFF9EC;
    border: 1px solid #F0DFC0;
    border-radius: 16px;
}
QLabel#statusChip {
    color: #8A5718;
    background-color: #FFF2D8;
    border: 1px solid #EFD6A8;
    border-radius: 12px;
    padding: 5px 11px;
    font-size: 12px;
    font-weight: 600;
}
QLabel#heroSummary {
    color: #183B38;
    font-size: 21px;
    font-weight: 600;
}
QLabel#heroNumber {
    color: #DCECE7;
    font-size: 88px;
    font-weight: 700;
}
QLabel#cardCaption {
    color: #1C7669;
    font-size: 12px;
    font-weight: 700;
    letter-spacing: 1px;
}
QLabel#planIndex {
    color: #2C9C8B;
    background-color: #E7F6F2;
    border-radius: 11px;
    min-width: 24px;
    max-width: 24px;
    min-height: 24px;
    max-height: 24px;
    font-size: 11px;
    font-weight: 700;
}
QLabel#planText {
    color: #274A46;
    font-size: 15px;
}
QLabel#boundaryCaption {
    color: #986016;
    font-size: 12px;
    font-weight: 700;
    letter-spacing: 1px;
}
QLabel#boundaryText {
    color: #614C2D;
    font-size: 14px;
}
QLabel#footerNote {
    color: #6E8581;
    font-size: 12px;
}
QLabel#footerStrong {
    color: #315A55;
    font-size: 12px;
    font-weight: 600;
}
"""

