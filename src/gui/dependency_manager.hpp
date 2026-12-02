#pragma once
class QString;
class QWidget;

namespace kleiotide {
void manage_dependency(QWidget* parent,bool mafft);
#ifdef _WIN32
int run_dependency_helper(const QString& operation,const QString& tool);
#endif
}
