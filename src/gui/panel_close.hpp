#pragma once
#include <QToolButton>

namespace kleiotide {
inline QToolButton* panel_close(QWidget* parent, const QString& panel, const QString& label) {
    auto* button=new QToolButton(parent);
    button->setObjectName(panel+"Close");
    button->setText(QStringLiteral("×"));
    button->setAutoRaise(true);
    button->setFixedSize(22,22);
    button->setToolTip("Close "+label);
    button->setAccessibleName(button->toolTip());
    return button;
}
}
