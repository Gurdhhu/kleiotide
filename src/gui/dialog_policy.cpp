#include "gui/dialog_policy.hpp"
#include "gui/table_export.hpp"
#include <QClipboard>
#include <QMessageBox>
#include <QScrollArea>
#include <QScreen>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFontDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include <QPainter>
#include <QStyleOptionMenuItem>
#include <QPlainTextEdit>
#include <QProxyStyle>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
#include <QTableView>
#include <QHeaderView>
#include <QFileDialog>
#include <QTimer>
#include <QWindow>
#include <memory>
namespace kleiotide {
namespace {
QString field_label(QWidget *widget) {
  auto *parent = widget->parentWidget();
  if (!parent || !parent->layout())
    return {};
  auto *form = qobject_cast<QFormLayout *>(parent->layout());
  if (form)
    if (auto *label = qobject_cast<QLabel *>(form->labelForField(widget)))
      return label->text();
  return {};
}
class ButtonStyle final : public QProxyStyle {
public:
  ButtonStyle() : QProxyStyle("fusion") {}
  int styleHint(StyleHint hint, const QStyleOption *option = nullptr,
                const QWidget *widget = nullptr,
                QStyleHintReturn *result = nullptr) const override {
    if (hint == QStyle::SH_DialogButtonLayout)
      return QDialogButtonBox::WinLayout;
    return QProxyStyle::styleHint(hint, option, widget, result);
  }
};
class MenuStyle final : public QProxyStyle {
public:
  MenuStyle() : QProxyStyle("fusion") {}
  void drawControl(ControlElement element,const QStyleOption* option,QPainter* painter,
                   const QWidget* widget=nullptr) const override {
    const auto* menu=qstyleoption_cast<const QStyleOptionMenuItem*>(option);
    if (element!=CE_MenuItem||!menu||menu->palette.color(QPalette::Window).lightness()>=128) {
      QProxyStyle::drawControl(element,option,painter,widget);
      return;
    }
    if (menu->menuItemType==QStyleOptionMenuItem::Separator&&menu->text.isEmpty()) {
      painter->save();
      painter->setPen(QColor("#68788f"));
      const auto y=menu->rect.center().y();
      painter->drawLine(menu->rect.left()+6,y,menu->rect.right()-6,y);
      painter->restore();
      return;
    }
    auto item=*menu;
    if (!item.state.testFlag(State_Enabled)) {
      // Draw disabled items once, with flat muted ink and a disabled icon.
      const auto ink=QColor("#9daabd");
      item.state.setFlag(State_Enabled,true);
      item.state.setFlag(State_Selected,false);
      for (auto role:{QPalette::Text,QPalette::WindowText,QPalette::ButtonText})
        item.palette.setColor(role,ink);
      if (!item.icon.isNull())
        item.icon=QIcon(item.icon.pixmap(pixelMetric(PM_SmallIconSize,&item,widget),
                                       QIcon::Disabled,item.checked?QIcon::On:QIcon::Off));
    }
    QProxyStyle::drawControl(element,&item,painter,widget);
  }
};

constexpr auto sessionThemeProperty="kleiotideSessionTheme";

QWidget* session_owner(QWidget* widget) {
  for (auto* parent=widget; parent; parent=parent->parentWidget())
    if (parent->property(sessionThemeProperty).toBool()) return parent;
  return nullptr;
}

bool uses_session_palette(QWidget* widget) {
  const auto type=widget->windowType();
  return qobject_cast<QDialog*>(widget)||qobject_cast<QMenu*>(widget)||
         type==Qt::Popup||type==Qt::ToolTip;
}

void apply_widget_palette(QWidget& widget,const QPalette& palette) {
  widget.setPalette(palette);
  if (qobject_cast<QMenu*>(&widget)&&!widget.property("kleiotideMenuStyle").toBool()) {
    auto* style=new MenuStyle;
    style->setParent(&widget);
    widget.setStyle(style);
    widget.setProperty("kleiotideMenuStyle",true);
  }
  for (auto* label:widget.findChildren<QLabel*>()) {
    auto html=label->text();
    if (label->textFormat()==Qt::PlainText||!html.contains("<a ",Qt::CaseInsensitive)) continue;
    const auto old=label->property("kleiotideLinkStyle").toString();
    if (!old.isEmpty()&&html.startsWith(old)) html.remove(0,old.size());
    const auto css=QString("<style>a { color: %1; }</style>").arg(palette.color(QPalette::Link).name());
    if (label->text()==css+html) continue;
    label->setProperty("kleiotideLinkStyle",css);
    label->setText(css+html);
  }
}

void inherit_session_palette(QWidget& widget) {
  auto* owner=session_owner(widget.parentWidget());
  // Qt may create a top-level popup without a widget parent.
  if (!owner&&!widget.parentWidget()) {
    owner=session_owner(QApplication::focusWidget());
    if (!owner) owner=session_owner(QApplication::activeWindow());
  }
  if (owner) apply_widget_palette(widget,owner->palette());
}

class Policy final : public QObject {
  bool eventFilter(QObject *object, QEvent *event) override {
    // QDialog::exec makes an ordinary dialog application-modal just before
    // show. Scope it to the owning window before the platform maps it.
    if (event->type()==QEvent::Polish || event->type()==QEvent::Show) {
      auto* dialog=qobject_cast<QDialog*>(object);
      if (dialog && dialog->parentWidget() && dialog->windowModality()==Qt::ApplicationModal) {
        dialog->setWindowModality(Qt::WindowModal);
        if (auto* handle=dialog->windowHandle()) handle->setModality(Qt::WindowModal);
      }
    }
    if (event->type()==QEvent::Show) {
      if (auto* widget=qobject_cast<QWidget*>(object);widget&&uses_session_palette(widget))
        inherit_session_palette(*widget);
    }
    if (event->type() == QEvent::Show)
      if (auto *dialog = qobject_cast<QDialog *>(object)) {
        // One-time dialog wiring: previews remain read-only until the named
        // action is clicked.
        if (!dialog->property("followupPolicy").toBool()) {
          dialog->setProperty("followupPolicy", true);
          for (auto *box : dialog->findChildren<QDialogButtonBox *>()) {
            auto *style = new ButtonStyle;
            style->setParent(box);
            box->setStyle(style);
            auto *cancel = box->button(QDialogButtonBox::Cancel);
            if (cancel) {
              QTimer::singleShot(0, box, [box, cancel] {
                if (auto *line = qobject_cast<QBoxLayout *>(box->layout())) {
                  line->removeWidget(cancel);
                  line->addWidget(cancel);
                }
              });
            }
          }
          auto buttonBoxes = dialog->findChildren<QDialogButtonBox *>();
          if (!buttonBoxes.isEmpty())
            for (auto *box : buttonBoxes) {
              for (auto *button : box->buttons())
                if (box->buttonRole(button) == QDialogButtonBox::RejectRole &&
                    !box->button(QDialogButtonBox::Cancel)) {
                  if (auto *close = qobject_cast<QPushButton *>(button)) {
                    auto *target = buttonBoxes.back();
                    if (target != box) {
                      box->removeButton(close);
                      target->addButton(close, QDialogButtonBox::RejectRole);
                    }
                    QTimer::singleShot(0, target, [target, close] {
                      if (auto *row =
                              qobject_cast<QBoxLayout *>(target->layout())) {
                        row->removeWidget(close);
                        row->addWidget(close);
                      }
                    });
                  }
                }
            }
          const QMap<QString,QString> previews = {
            {"batchRenameDialog","renamePreview"},{"traceLinkDialog","traceAssignments"},
            {"groupImportDialog","groupImportPreview"},
            {"traceQualityDialog","qualityPreview"},{"distanceDialog","distanceTable"},
            {"translationDialog","translationPreviewTable"}};
          if(previews.contains(dialog->objectName())){
            auto* table=dialog->findChild<QTableView*>(previews[dialog->objectName()]);
            if(!table&&dialog->objectName()=="translationDialog")table=dialog->findChild<QTableView*>();
            if(table){
              table->horizontalHeader()->setStretchLastSection(false);
              table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
              table->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
              table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
              table->setMinimumSize(0,80);
              if(!buttonBoxes.isEmpty()&&dialog->objectName()!="distanceDialog"){
                auto* copy=buttonBoxes.back()->addButton("Copy table",QDialogButtonBox::ActionRole);
                copy->setObjectName("copyPreviewTable");copy->setToolTip("Copy the current preview table as TSV.");
                connect(copy,&QPushButton::clicked,dialog,[dialog,table]{try{QApplication::clipboard()->setText(copy_model_table(table->model()));}catch(const std::exception& e){QMessageBox::warning(dialog,"Copy table",e.what());}});
              }
            }
          }
          // Content and footer fill the root layout; no AlignTop leaves a blank
          // resizable strip below confirmation buttons.
          if(dialog->layout())dialog->layout()->setAlignment({});
          QTimer::singleShot(0,dialog,[dialog]{
            auto* screen=dialog->screen();if(!screen||!dialog->layout())return;
            const auto area=screen->availableGeometry().adjusted(24,36,-24,-36);
            const auto name=dialog->objectName();
            const bool search=name=="blastDialog"||name=="localBlastDialog";
            const bool merge=name=="mergeDialog";
            const bool table=!dialog->findChildren<QTableView*>().isEmpty();
            const bool compact=!table&&name!="kleiotideLicense"&&!dialog->findChild<QScrollArea*>()&&
                !qobject_cast<QMessageBox*>(dialog)&&!qobject_cast<QFileDialog*>(dialog);
            const bool mafftOptions=name=="mafftSettings"||name=="mafftTemplates"||name=="mafftProgress"||name=="mafftReport";
            if(mafftOptions){
              auto* layout=dialog->layout();
              for(auto* form:dialog->findChildren<QFormLayout*>())
                form->setRowWrapPolicy(QFormLayout::WrapLongRows);
              layout->activate();
              const int width=std::min(area.width(),dialog->width());
              const int minWidth=std::min(width,std::max(480,layout->minimumSize().width()));
              const int height=name=="mafftSettings"
                  ? std::max(layout->minimumSize().height(),layout->totalHeightForWidth(minWidth))
                  : dialog->height();
              dialog->setMinimumWidth(minWidth);
              dialog->setMaximumWidth(area.width());
              dialog->setFixedHeight(std::min(area.height(),height));
              dialog->resize(width,dialog->height());
            }else if(compact){
              for(auto* label:dialog->findChildren<QLabel*>())if(label->wordWrap())label->setMaximumWidth(std::max(160,area.width()-40));
              for(auto* form:dialog->findChildren<QFormLayout*>())form->setRowWrapPolicy(QFormLayout::WrapLongRows);
              dialog->layout()->setSizeConstraint(QLayout::SetFixedSize);
              dialog->adjustSize();
            }else{
              dialog->setMinimumSize(0,0);
              dialog->setMaximumSize(area.size());
              const int width=std::min(area.width(),search?1140:merge?1120:dialog->width());
              const int height=std::min(area.height(),search?620:merge?800:dialog->height());
              dialog->resize(width,height);
            }
            const auto size=dialog->frameGeometry().size();
            dialog->move(screen->availableGeometry().center()-QPoint(size.width()/2,size.height()/2));
          });
          for (auto *label : dialog->findChildren<QLabel *>())
            if (label->text() == "Identical sequence clusters" ||
                label->text() == "Members of the selected cluster") {
              auto font = label->font();
              font.setBold(true);
              font.setPointSize(font.pointSize() + 1);
              label->setFont(font);
            }
          if (dialog->objectName() == "localBlastDialog")
            if (auto *combo =
                    dialog->findChild<QComboBox *>("localBlastDatabase")) {
              combo->view()->setTextElideMode(Qt::ElideNone);
            }
          const QMap<QString, QStringList> workflows = {
              {"batchRenameDialog",
               {"renamePreviewButton", "renameApplyButton", "Rename"}},
              {"mergeDialog", {"mergePreview", "mergeApply", "Merge"}},
              {"traceQualityDialog",
               {"qualityPreviewButton", "qualityApply", "Perform edit"}},
              {"collapseDialog",
               {"collapsePreview", "collapseApply", "Collapse"}},
              {"traceLinkDialog",
               {"traceLinkPreview", "traceLinkApply", "Link traces"}}};
          if (workflows.contains(dialog->objectName())) {
            auto config = workflows[dialog->objectName()];
            if (dialog->objectName() == "traceQualityDialog")
              config[2] = dialog->windowTitle().startsWith("Trim")
                              ? "Trim ends"
                              : "Convert calls to N";
            auto *preview = dialog->findChild<QPushButton *>(config[0]);
            auto *commit = dialog->findChild<QPushButton *>(config[1]);
            if (preview && commit) {
              preview->hide();
              preview->setDefault(false);
              preview->setAutoDefault(false);
              commit->setDefault(true);
              commit->setText(config[2]);
              for (auto *w : dialog->findChildren<QWidget *>()) {
                auto tip = w->toolTip();
                tip.replace("Apply", config[2]);
                w->setToolTip(tip);
                if (auto *label = qobject_cast<QLabel *>(w)) {
                  auto text = label->text();
                  text.replace("Apply", config[2]);
                  label->setText(text);
                }
              }
              auto *timer = new QTimer(dialog);
              timer->setInterval(100);
              auto pending = std::make_shared<QString>();
              auto last = std::make_shared<QString>();
              auto changedAt = std::make_shared<qint64>(0);
              connect(
                  timer, &QTimer::timeout, dialog,
                  [dialog, preview, commit, pending, last, changedAt] {
                    QString signature;
                    for (auto *w : dialog->findChildren<QWidget *>()) {
                      auto name = w->objectName();
                      if (!(name.startsWith("rename") ||
                            name.startsWith("merge") ||
                            name.startsWith("quality") ||
                            name.startsWith("collapse")))
                        continue;
                      if (name == "mergeContigChoice" || name=="mergeName" || name=="collapseNaming" || name=="collapseSeparator")
                        continue;
                      bool inTable = false;
                      for (auto *p = w->parentWidget(); p && p != dialog;
                           p = p->parentWidget())
                        if (qobject_cast<QAbstractItemView *>(p))
                          inTable = true;
                      if (inTable)
                        continue;
                      if (auto *combo = qobject_cast<QComboBox *>(w)) {
                        signature += name + ":" +
                                     QString::number(combo->currentIndex()) + ";";
                      } else if (auto *check = qobject_cast<QCheckBox *>(w)) {
                        signature += name + ":" +
                                     QString::number(check->isChecked()) + ";";
                      } else if (auto *spin = qobject_cast<QSpinBox *>(w)) {
                        signature += name + ":" +
                                     QString::number(spin->value()) + ";";
                      } else if (auto *doubleSpin =
                                     qobject_cast<QDoubleSpinBox *>(w)) {
                        signature += name + ":" +
                                     QString::number(doubleSpin->value()) + ";";
                      } else if (auto *lineEdit = qobject_cast<QLineEdit *>(w)) {
                        signature += name + ":" + lineEdit->text() + ";";
                      } else if (auto *plainText =
                                     qobject_cast<QPlainTextEdit *>(w);
                                 plainText && !plainText->isReadOnly()) {
                        signature += name + ":" + plainText->toPlainText() + ";";
                      }
                    }
                    if (auto *table =
                            dialog->findChild<QTableView *>("traceAssignments"))
                      for (int row = 0; row < table->model()->rowCount(); ++row)
                        signature += QString::number(table->model()
                                                         ->index(row, 1)
                                                         .data(Qt::EditRole)
                                                         .toInt()) +
                                     ",";
                    signature += QString::number(
                        dialog->property("traceAssignmentsRevision")
                            .toLongLong());
                    const auto now = QDateTime::currentMSecsSinceEpoch();
                    if(*last=="__initial__"&&commit->isEnabled())*last=signature;
                    if (signature != *pending) {
                      *pending = signature;
                      *changedAt = now;
                      return;
                    }
                    if (now - *changedAt >= 250 && signature != *last &&
                        preview->isEnabled()) {
                      *last = signature;
                      preview->click();
                    }
                  });
              *last = "__initial__";
              timer->start();
            }
          }
        }

        for (auto *widget : dialog->findChildren<QWidget *>()) {
          bool inTable = false;
          for (auto *parent = widget->parentWidget();
               parent && parent != dialog; parent = parent->parentWidget())
            if (qobject_cast<QAbstractItemView *>(parent)) {
              inTable = true;
              break;
            }
          if (inTable)
            continue;
          if (auto *spin = qobject_cast<QAbstractSpinBox *>(widget)) {
            const int width = std::min(
                spin->sizeHint().width(),
                spin->fontMetrics().horizontalAdvance("000000000000.00") + 40);
            spin->setMaximumWidth(width);
            spin->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
          } else if (auto *combo = qobject_cast<QComboBox *>(widget)) {
            if (!combo->isEditable() &&
                combo->maximumWidth() == QWIDGETSIZE_MAX) {
              combo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
              combo->setMaximumWidth(420);
              combo->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
            }
          }
          if (!widget->toolTip().isEmpty())
            continue;
          if (auto *button = qobject_cast<QAbstractButton *>(widget)) {
            auto title = button->text();
            title.remove('&');
            title.remove(QChar(0x2026));
            QString tip;
            if (title == "Apply")
              tip = "Apply the previewed changes.";
            else if (title == "Cancel")
              tip = "Close without applying pending changes.";
            else if (title == "Close")
              tip = "Close this window.";
            else if (title == "Preview")
              tip = "Calculate and review the result.";
            else if (title == "Browse..." || title == "Browse")
              tip = "Choose a file on this computer.";
            else if (title == "Restore Defaults" || title == "Restore defaults")
              tip = "Reset the displayed settings to their defaults.";
            else if (title == "OK")
              tip = "Apply these choices and close.";
            else if (qobject_cast<QCheckBox *>(button))
              tip = title + ".";
            else if (!title.isEmpty())
              tip = title + ".";
            button->setToolTip(tip);
          } else {
            auto label = field_label(widget);
            if (!label.isEmpty()) {
              label.remove('&');
              widget->setToolTip(
                  (qobject_cast<QComboBox *>(widget) ? "Choose " : "Set ") +
                  label.toLower() + ".");
            }
          }
        }
      }
    return QObject::eventFilter(object, event);
  }
};
} // namespace
void set_session_palette(QWidget& session,const QPalette& palette) {
  session.setProperty(sessionThemeProperty,true);
  session.setPalette(palette);
  for (auto* widget:QApplication::topLevelWidgets())
    if (widget->isVisible() && uses_session_palette(widget) && session_owner(widget->parentWidget())==&session)
      apply_widget_palette(*widget,palette);
}

void install_dialog_policy() {
  static Policy *policy = nullptr;
  if (!policy && qApp) {
    policy = new Policy;
    policy->setParent(qApp);
    qApp->installEventFilter(policy);
  }
}
} // namespace kleiotide
