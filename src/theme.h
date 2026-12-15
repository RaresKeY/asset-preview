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

inline QColor mint(bool dark) { return QColor(dark ? "#62e7d5" : "#00685f"); }

inline QString controls(bool dark) {
    return QStringLiteral(R"(
        QComboBox, QToolButton, QLineEdit, QCheckBox {
            background:%1; color:%2; border:1px solid %3; border-radius:5px;
            padding:0 5px; min-height:23px;
        }
        QToolButton { background:transparent; border-color:transparent; padding:0 4px; }
        QToolButton#explorerToggle { padding:0; }
        QToolButton#explorerToggle:hover { border-color:%4; background:%7; }
        QCheckBox { spacing:4px; padding:0 4px; border-color:transparent; background:transparent; }
        QCheckBox::indicator { width:9px; height:9px; border-radius:2px; border:1px solid %4; }
        QCheckBox::indicator:checked { background:%5; border-color:%5; }
        QToolButton:checked { background:%6; color:%5; }
        QComboBox:hover, QToolButton:hover, QCheckBox:hover, QLineEdit:hover { border-color:%4; background:%7; }
        QComboBox:focus, QToolButton:focus, QCheckBox:focus, QLineEdit:focus { border-color:%5; }
        QToolButton:pressed { background:%6; }
        QToolButton:disabled, QComboBox:disabled { color:%4; border-color:transparent; background:transparent; }
        QToolButton#openFiles { color:%8; background:%5; border-color:%5; padding:0 7px; font-weight:600; }
        QToolButton#openFiles:hover, QToolButton#openFiles:focus { color:%5; background:%6; }
        QToolButton#closeAll { color:%9; }
        QToolButton#closeAll:hover { border-color:%9; }
        QComboBox::drop-down { width:20px; border:none; }
        QComboBox::down-arrow { width:0; height:0; }
        QComboBox { combobox-popup:0; padding-right:3px; background:transparent; border-color:transparent; }
        QComboBox:on { background:%7; border-color:%3; }
        QComboBox QAbstractItemView {
            color:palette(text); background:palette(alternate-base);
            border:1px solid palette(mid); padding:3px 0;
        }
        QLineEdit { padding:0 7px; }
        QLabel#previewCount { color:%5; font-weight:600; }
    )").arg("palette(button)","palette(button-text)","palette(mid)",
            "palette(placeholder-text)","palette(highlight)",dark?"#1b2926":"#daefed",
            "palette(midlight)","palette(highlighted-text)",dark?"#ffafa9":"#a33732");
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
    const QColor foreground(dark ? "#f5f7fa" : "#15191f");
    const QColor muted(dark ? "#97979b" : "#596675");
    palette.setColor(QPalette::Window, QColor(dark ? "#09090a" : "#f5f7fa"));
    palette.setColor(QPalette::WindowText, foreground);
    palette.setColor(QPalette::Base, QColor(dark ? "#09090a" : "#ffffff"));
    palette.setColor(QPalette::AlternateBase, QColor(dark ? "#131314" : "#f2f6f8"));
    palette.setColor(QPalette::Text, foreground);
    palette.setColor(QPalette::Button, QColor(dark ? "#141415" : "#f5f7fa"));
    palette.setColor(QPalette::ButtonText, foreground);
    palette.setColor(QPalette::BrightText, QColor(dark ? "#ffffff" : "#a51c30"));
    palette.setColor(QPalette::Light, QColor(dark ? "#515154" : "#ffffff"));
    palette.setColor(QPalette::Midlight, QColor(dark ? "#262628" : "#e2e5e7"));
    palette.setColor(QPalette::Mid, QColor(dark ? "#353536" : "#a4acb2"));
    palette.setColor(QPalette::Dark, QColor(dark ? "#060607" : "#7d878f"));
    palette.setColor(QPalette::Shadow, QColor(dark ? "#040405" : "#535c63"));
    palette.setColor(QPalette::Highlight, QColor(dark ? "#62e7d5" : "#00685f"));
    palette.setColor(QPalette::HighlightedText, QColor(dark ? "#10191c" : "#ffffff"));
    palette.setColor(QPalette::Link, QColor(dark ? "#62e7d5" : "#00685f"));
    palette.setColor(QPalette::LinkVisited, QColor(dark ? "#c59be8" : "#6d3c91"));
    palette.setColor(QPalette::ToolTipBase, QColor(dark ? "#141415" : "#ffffdc"));
    palette.setColor(QPalette::ToolTipText, foreground);
    palette.setColor(QPalette::PlaceholderText, QColor(dark ? "#b2b2b6" : "#626b72"));
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    palette.setColor(QPalette::Accent, QColor(dark ? "#62e7d5" : "#00685f"));
#endif
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText,
                            QPalette::PlaceholderText})
        palette.setColor(QPalette::Disabled, role, muted);
    palette.setColor(QPalette::Disabled, QPalette::Highlight, QColor(dark ? "#303032" : "#d7dbde"));
    palette.setColor(QPalette::Disabled, QPalette::HighlightedText, muted);
    QApplication::setPalette(palette);
    QToolTip::setPalette(QApplication::palette());
}
}
