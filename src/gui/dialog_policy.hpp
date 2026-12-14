#pragma once
class QPalette;
class QWidget;
namespace kleiotide {
void install_dialog_policy();
void set_session_palette(QWidget& session,const QPalette& palette);
}
