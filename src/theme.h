#pragma once
#include <QApplication>
#include <QPalette>
#include <QString>
#include <QToolTip>

namespace Theme {
inline bool valid(const QString& mode) {
    return mode=="auto" || mode=="dark" || mode=="light";
}

inline QString effective() {
    return QApplication::palette().color(QPalette::Window).lightness()<128 ? "dark" : "light";
}

inline const QColor overlayAccent("#ffa16e");
inline const QColor overlayInk("#301505");

inline QString overlay() {
    return QStringLiteral(R"(
        QFrame#viewOverlay, QFrame#videoPlayback {
            background:#1e1e21; border:1px solid #39393e; border-radius:8px;
        }
        QFrame#videoPlayback { border:none; border-radius:0; }
        QLabel { color:#f6f5f4; background:transparent; border:none; }
        QToolButton {
            color:#f6f5f4; background:#29292c; border:1px solid transparent;
            border-radius:6px; padding:0;
        }
        QToolButton:checked { background:#573622; border-color:#ffab78; }
        QToolButton:hover { background:#39393e; border-color:#55555c; }
        QToolButton:pressed { background:#47474c; }
        QToolButton#removePreview:hover { background:#953d50; border-color:#ff95a5; }
        QToolButton#removePreview:pressed { background:#712739; }
        QToolButton:focus { border-color:%1; }
        QToolButton:disabled { background:#212124; color:#77777d; }
    )").arg(overlayAccent.name());
}

inline QString scrollBar() {
    return QStringLiteral(R"(
        QScrollBar:vertical { width:10px; background:transparent; margin:4px 3px; }
        QScrollBar::handle:vertical { background:palette(mid); min-height:28px; border-radius:2px; }
        QScrollBar::handle:vertical:hover { background:palette(link); }
        QScrollBar::handle:vertical:pressed { background:palette(highlight); }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height:0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:transparent; }
    )");
}

inline QString actions() {
    return QStringLiteral(R"(
        QToolButton, QPushButton {
            background:palette(button); color:palette(button-text); border:1px solid palette(mid);
            border-radius:9px; padding:4px 6px;
        }
        QLineEdit QToolButton { padding:0; border:0; min-height:0; background:transparent; }
        QToolButton:checked, QPushButton:checked { background:palette(midlight); border-color:palette(link); }
        QToolButton:hover, QPushButton:hover { background:palette(midlight); border-color:palette(placeholder-text); }
        QToolButton:pressed, QPushButton:pressed { background:palette(mid); }
        QToolButton:focus, QPushButton:focus { border-color:palette(highlight); }
        QToolButton:disabled, QPushButton:disabled { color:palette(button-text); background:transparent; border-color:transparent; }
        QPushButton:default:enabled { background:palette(highlight); color:palette(highlighted-text); }
    )");
}

inline QString fields() {
    return QStringLiteral(R"(
        QComboBox, QLineEdit {
            background:palette(button); color:palette(button-text); border:1px solid palette(mid);
            border-radius:9px; padding:0 8px; min-height:28px;
        }
        QComboBox:hover, QLineEdit:hover { border-color:palette(placeholder-text); }
        QComboBox:focus, QLineEdit:focus { border-color:palette(highlight); }
        QComboBox:on { background:palette(midlight); border-color:palette(highlight); }
        QComboBox:disabled { color:palette(button-text); background:transparent; border-color:transparent; }
        QComboBox::drop-down { width:22px; border:none; }
        QComboBox::down-arrow { width:0; height:0; }
        QComboBox { combobox-popup:0; padding-right:4px; }
        QLineEdit { background:palette(base); padding:0 9px; }
    )");
}

inline QString menu() {
    return QStringLiteral(R"(
        QMenu { background:transparent; color:palette(text); border:none; padding:13px; menu-scrollable:1; }
        QMenu::item { padding:8px 24px 8px 16px; border-radius:8px; }
        QMenu::icon { margin-left:8px; }
        QMenu::item:selected:enabled { color:palette(window-text); background:palette(midlight); }
        QMenu::item:disabled { color:palette(placeholder-text); }
        QMenu::separator { margin:4px 8px; height:1px; background:palette(mid); }
    )");
}

inline QString controls(bool dark) {
    return fields()+QStringLiteral(R"(
        QToolBar { background:palette(alternate-base); border:none; padding:0; }
        QToolButton {
            min-height:32px; padding:0 6px; color:palette(button-text);
            background:transparent; border:1px solid transparent; border-radius:9px;
        }
        QToolButton:hover, QToolButton:checked { background:palette(midlight); }
        QToolButton:pressed { background:palette(mid); }
        QToolButton:focus { border-color:palette(highlight); }
        QToolButton:disabled { color:palette(button-text); background:transparent; }
        QToolButton::menu-indicator { image:none; }
        QToolButton#openFiles { background:palette(highlight); color:palette(highlighted-text);
            font-weight:600; padding:0 11px; border-radius:10px; }
        QToolButton#openFiles:hover { background:%1; }
        QToolButton#openFiles:pressed { background:%2; }
        QToolButton#openFiles:focus { border:2px solid palette(window-text); padding:0 10px; min-height:30px; }
        QToolButton#closeAll, QToolButton#dismissIncoming { color:%3; }
        QToolButton#closeAll:hover, QToolButton#dismissIncoming:hover { background:%4; }
        QToolButton#incomingPreviews[pending="true"] { color:palette(link); background:%5; }
        QFrame#modeSwitch { background:%6; border-radius:11px; }
        QFrame#modeSwitch QToolButton:focus { border-color:palette(highlight); }
        QFrame#modeSwitch QToolButton { min-height:28px; padding:0; border-radius:8px; }
        QFrame#modeSwitch QToolButton:checked { background:palette(button); border-color:palette(mid); }
        QComboBox { background:transparent; border-color:transparent; border-radius:8px; }
        QComboBox:hover, QComboBox:on { background:palette(midlight); }
        QComboBox:focus { border-color:palette(highlight); }
        QFrame#modeSwitch QComboBox { padding:0; min-height:28px; }
        QComboBox#projectFilter, QComboBox#projectDensity {
            min-height:31px; border-radius:9px; border-color:palette(mid); background:palette(alternate-base);
        }
        QComboBox#projectFilter:hover, QComboBox#projectDensity:hover { background:palette(midlight); }
        QComboBox#projectFilter:focus, QComboBox#projectDensity:focus,
        QComboBox#projectFilter:on, QComboBox#projectDensity:on { border-color:palette(highlight); }
        QLineEdit#overviewSearch {
            background:palette(base); border:1px solid palette(mid); border-radius:11px;
            padding:0 9px; min-height:34px; color:palette(text);
        }
        QLineEdit#overviewSearch:hover { border-color:palette(placeholder-text); }
        QLineEdit#overviewSearch:focus { border-color:palette(highlight); }
        QLineEdit QToolButton { min-height:0; border:none; padding:0; background:transparent; }
        QLabel { background:transparent; color:palette(window-text); }
        QLabel#previewCount { color:palette(placeholder-text); }
        QFrame#hairline { background:palette(mid); border:none; }
    )").arg(dark?"#ffb78f":"#993b0b",dark?"#ff8d54":"#883408",
            dark?"#ffacb2":"#a02942",dark?"#48252b":"#ffe3e9",dark?"#442f25":"#ffe5d7",dark?"palette(base)":"#f0f0f2");
}

inline void apply(const QString& mode) {
    // An unresolved palette removes application overrides, so Auto follows the
    // current platform palette and subsequent system changes without polling.
    QPalette palette;
    if (mode=="auto") {
        QApplication::setPalette(palette);
        QToolTip::setPalette(QApplication::palette());
        return;
    }
    const bool dark=mode=="dark";
    const QColor accent=dark?overlayAccent:QColor("#ac430e");
    const QColor foreground(dark ? "#f6f5f4" : "#242325");
    const QColor muted(dark ? "#747479" : "#89898e");
    palette.setColor(QPalette::Window, QColor(dark ? "#141416" : "#f8f8f9"));
    palette.setColor(QPalette::WindowText, foreground);
    palette.setColor(QPalette::Base, QColor(dark ? "#141416" : "#ffffff"));
    palette.setColor(QPalette::AlternateBase, QColor(dark ? "#1d1d20" : "#ffffff"));
    palette.setColor(QPalette::Text, foreground);
    palette.setColor(QPalette::Button, QColor(dark ? "#27272a" : "#ffffff"));
    palette.setColor(QPalette::ButtonText, foreground);
    palette.setColor(QPalette::BrightText, QColor(dark ? "#ffffff" : "#a91e34"));
    palette.setColor(QPalette::Light, QColor(dark ? "#545458" : "#ffffff"));
    palette.setColor(QPalette::Midlight, QColor(dark ? "#343437" : "#e8e8eb"));
    palette.setColor(QPalette::Mid, QColor(dark ? "#38383c" : "#d9d9dd"));
    palette.setColor(QPalette::Dark, QColor(dark ? "#0c0c0e" : "#89898e"));
    palette.setColor(QPalette::Shadow, QColor(dark ? "#09090a" : "#444448"));
    palette.setColor(QPalette::Highlight, accent);
    palette.setColor(QPalette::HighlightedText, dark?overlayInk:QColor("#ffffff"));
    palette.setColor(QPalette::Link, accent);
    palette.setColor(QPalette::LinkVisited, QColor(dark ? "#c59be8" : "#6d3c91"));
    palette.setColor(QPalette::ToolTipBase, QColor(dark ? "#27272a" : "#ffffff"));
    palette.setColor(QPalette::ToolTipText, foreground);
    palette.setColor(QPalette::PlaceholderText, QColor(dark ? "#b1b1b8" : "#606067"));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    palette.setColor(QPalette::Accent, accent);
#endif
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText,
                            QPalette::PlaceholderText})
        palette.setColor(QPalette::Disabled, role, muted);
    palette.setColor(QPalette::Disabled, QPalette::Highlight, QColor(dark ? "#303034" : "#dddde2"));
    palette.setColor(QPalette::Disabled, QPalette::HighlightedText, muted);
    QApplication::setPalette(palette);
    QToolTip::setPalette(QApplication::palette());
}
}
