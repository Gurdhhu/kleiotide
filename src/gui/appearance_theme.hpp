#pragma once
#include <QPalette>

namespace kleiotide {
inline QColor dark_alignment_background() { return QColor("#171e29"); }

inline QPalette dark_session_palette(QPalette palette) {
    palette.setColor(QPalette::Window,QColor("#252e3a"));
    palette.setColor(QPalette::Base,dark_alignment_background());
    palette.setColor(QPalette::AlternateBase,QColor("#202a37"));
    palette.setColor(QPalette::Button,QColor("#303d4e"));
    palette.setColor(QPalette::Mid,QColor("#516076"));
    palette.setColor(QPalette::ToolTipBase,QColor("#303d4e"));
    palette.setColor(QPalette::Highlight,QColor("#285486"));
    palette.setColor(QPalette::HighlightedText,Qt::white);
    palette.setColor(QPalette::Link,QColor("#84c7ff"));
    palette.setColor(QPalette::PlaceholderText,QColor("#a1afc2"));
    for (auto role:{QPalette::Text,QPalette::WindowText,QPalette::ButtonText,QPalette::ToolTipText}) {
        palette.setColor(role,QColor("#e7eef8"));
        palette.setColor(QPalette::Disabled,role,QColor("#8b9bb1"));
    }
    return palette;
}
}
