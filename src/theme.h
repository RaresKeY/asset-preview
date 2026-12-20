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

inline const QColor overlayAccent("#9bbaff");
inline const QColor overlayInk("#101d3b");

inline QString overlay() {
    return QStringLiteral(R"(
        QFrame#viewOverlay, QFrame#videoPlayback {
            background:#191f2b; border:1px solid #3b4559; border-radius:8px;
        }
        QFrame#videoPlayback { border:none; border-radius:0; }
        QLabel { color:#edf2ff; background:transparent; border:none; }
        QToolButton {
            color:#edf2ff; background:#242d3e; border:1px solid transparent;
            border-radius:6px; padding:0;
        }
        QToolButton:checked { background:#354f80; border-color:#88affc; }
        QToolButton:hover { background:#384766; border-color:#687b9f; }
        QToolButton:pressed { background:#455b89; }
        QToolButton#removePreview:hover { background:#953d50; border-color:#ff95a5; }
        QToolButton#removePreview:pressed { background:#712739; }
        QToolButton:focus { border-color:%1; }
        QToolButton:disabled { background:#1c2331; color:#78869c; }
    )").arg(overlayAccent.name());
}

inline QString scrollBar() {
    return QStringLiteral(R"(
        QScrollBar:vertical { width:12px; background:transparent; margin:3px 2px; }
        QScrollBar::handle:vertical { background:palette(mid); min-height:28px; border-radius:4px; }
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
            border-radius:7px; padding:4px 6px;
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
            border-radius:7px; padding:0 8px; min-height:28px;
        }
        QComboBox:hover, QLineEdit:hover { border-color:palette(placeholder-text); }
        QComboBox:focus, QLineEdit:focus { border-color:palette(highlight); }
        QComboBox:on { background:palette(midlight); border-color:palette(highlight); }
        QComboBox:disabled { color:palette(button-text); background:transparent; border-color:transparent; }
        QComboBox::drop-down { width:22px; border:none; }
        QComboBox::down-arrow { width:0; height:0; }
        QComboBox { combobox-popup:0; padding-right:4px; }
        QComboBox QAbstractItemView {
            color:palette(text); background:palette(alternate-base);
            border:1px solid palette(mid); padding:4px 0;
        }
        QLineEdit { background:palette(base); padding:0 9px; }
    )");
}

inline QString menu() {
    return QStringLiteral(R"(
        QMenu { background:palette(alternate-base); color:palette(text); border:1px solid palette(mid); padding:4px; }
        QMenu::item { padding:5px 25px 5px 26px; border-radius:5px; }
        QMenu::item:selected { color:palette(highlighted-text); background:palette(highlight); }
        QMenu::item:disabled { color:palette(placeholder-text); }
        QMenu::separator { margin:4px 6px; height:1px; background:palette(mid); }
    )");
}

inline QString controls(bool dark) {
    return actions()+fields()+QStringLiteral(R"(
        QToolButton { min-height:28px; padding:0 6px; }
        QToolButton#explorerToggle, QToolButton#previousPreview, QToolButton#nextPreview { padding:0; }
        QToolButton#openFiles:enabled {
            color:palette(highlighted-text); background:palette(highlight); border-color:palette(highlight);
            padding:0 9px; font-weight:600;
        }
        QToolButton#openFiles:hover { background:%5; border-color:palette(window-text); }
        QToolButton#openFiles:focus { border:2px solid palette(window-text); padding:0 8px; min-height:26px; }
        QToolButton#openFiles:pressed { background:%1; color:%2; }
        QToolButton#closeAll:enabled { color:%3; }
        QToolButton#closeAll:hover, QToolButton#dismissIncoming:hover { background:%4; color:%3; border-color:%3; }
        QToolButton#closeAll:pressed, QToolButton#dismissIncoming:pressed { color:white; background:#953d50; }
        QLabel#previewCount { color:palette(placeholder-text); padding:0 3px; }
    )").arg(dark?"#769de9":"#213d9f",dark?"#081533":"white",dark?"#ffadb8":"#a02942",dark?"#432633":"#ffe3e9",dark?"#bdd1ff":"#3a63d6");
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
    const QColor accent=dark?overlayAccent:QColor("#2c51bc");
    const QColor foreground(dark ? "#f0f4ff" : "#1c263c");
    const QColor muted(dark ? "#75829a" : "#768198");
    palette.setColor(QPalette::Window, QColor(dark ? "#11141b" : "#f3f6fc"));
    palette.setColor(QPalette::WindowText, foreground);
    palette.setColor(QPalette::Base, QColor(dark ? "#11141b" : "#ffffff"));
    palette.setColor(QPalette::AlternateBase, QColor(dark ? "#1d2330" : "#ffffff"));
    palette.setColor(QPalette::Text, foreground);
    palette.setColor(QPalette::Button, QColor(dark ? "#242c3b" : "#ffffff"));
    palette.setColor(QPalette::ButtonText, foreground);
    palette.setColor(QPalette::BrightText, QColor(dark ? "#ffffff" : "#a51c30"));
    palette.setColor(QPalette::Light, QColor(dark ? "#53617b" : "#ffffff"));
    palette.setColor(QPalette::Midlight, QColor(dark ? "#303d55" : "#e0e9fb"));
    palette.setColor(QPalette::Mid, QColor(dark ? "#394357" : "#bdc9de"));
    palette.setColor(QPalette::Dark, QColor(dark ? "#0d1017" : "#8797b1"));
    palette.setColor(QPalette::Shadow, QColor(dark ? "#090b11" : "#51617d"));
    palette.setColor(QPalette::Highlight, accent);
    palette.setColor(QPalette::HighlightedText, dark?overlayInk:QColor("#ffffff"));
    palette.setColor(QPalette::Link, accent);
    palette.setColor(QPalette::LinkVisited, QColor(dark ? "#c59be8" : "#6d3c91"));
    palette.setColor(QPalette::ToolTipBase, QColor(dark ? "#242c3b" : "#ffffff"));
    palette.setColor(QPalette::ToolTipText, foreground);
    palette.setColor(QPalette::PlaceholderText, QColor(dark ? "#a5b2c9" : "#51607b"));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    palette.setColor(QPalette::Accent, accent);
#endif
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText,
                            QPalette::PlaceholderText})
        palette.setColor(QPalette::Disabled, role, muted);
    palette.setColor(QPalette::Disabled, QPalette::Highlight, QColor(dark ? "#273043" : "#dae1ef"));
    palette.setColor(QPalette::Disabled, QPalette::HighlightedText, muted);
    QApplication::setPalette(palette);
    QToolTip::setPalette(QApplication::palette());
}
}
