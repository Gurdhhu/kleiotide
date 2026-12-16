#include "gui/sequence_identifier.hpp"
#include <QTextLayout>
#include <QPainter>
#include <QSpinBox>
#include <QHBoxLayout>
#include "gui/file_output.hpp"
#include "gui/trace_link_dialog.hpp"
#include "core/abif.hpp"
#include "core/trace_linking.hpp"
#include <QAbstractTableModel>
#include <QComboBox>
#include <QCompleter>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QLabel>
#include <QScreen>
#include <QMessageBox>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QStyleOptionButton>
#include <QStyleOptionComboBox>
#include <QListView>
#include <QScrollBar>
#include <QLineEdit>
#include <QHash>
#include <QApplication>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <atomic>
#include <filesystem>
#include <fstream>
namespace kleiotide {namespace {
struct File {QString path,note;std::shared_ptr<const Chromatogram> original;};
class Model final:public QAbstractTableModel{
public:
 std::shared_ptr<Document> source;std::vector<SequenceId> ids;std::vector<File> files;std::vector<int> assignments;std::vector<bool> manual;std::vector<std::optional<IdentifierRange>> identifiers;std::vector<QString> reasons;std::vector<TraceMapping> results;std::function<void()> invalidate;
 int rowCount(const QModelIndex& p={})const override{return p.isValid()?0:int(ids.size());}int columnCount(const QModelIndex& p={})const override{return p.isValid()?0:6;}
 QVariant headerData(int c,Qt::Orientation o,int role)const override{if(o==Qt::Horizontal&&role==Qt::DisplayRole)return QStringList{"Sequence","AB1 file","Orientation","Peak mapping","Assignment reason","Add AB1…"}.value(c);return {};}
 QVariant data(const QModelIndex& i,int role)const override{const auto row=std::size_t(i.row());if(!i.isValid()||row>=ids.size())return {};
  if (i.column()==0 && role==Qt::UserRole && row<identifiers.size() && identifiers[row])
   return QVariantList{QVariant::fromValue<qlonglong>(identifiers[row]->start),QVariant::fromValue<qlonglong>(identifiers[row]->length)};
  if (i.column()==0 && role==Qt::ToolTipRole) return QString::fromStdString(source->sequence(ids[row]).name);
  if(assignments[row]>=0&&row<results.size()&&(i.column()==2||i.column()==3)){
   if(role==Qt::BackgroundRole) return QColor(!results[row].link?"#f9d8dc":results[row].quality=="Terrible"?"#fff0bd":"#d8efdf");
   if(role==Qt::ForegroundRole) return QColor("#17212b");
  }
  if(role==Qt::ToolTipRole){if(i.column()==5)return "Load one AB1 file and assign it to this sequence.";if(i.column()==1&&assignments[row]>=0)return files[assignments[row]].path+"\n"+files[assignments[row]].note;if(i.column()==4)return reasons[row];if(assignments[row]<0)return "Mapping not attempted: assign an AB1 file manually, then Preview.";if(row<results.size())return QString::fromStdString(results[row].reason);}
  if(role==Qt::EditRole&&i.column()==1)return assignments[row];
  if(role!=Qt::DisplayRole)return {};
  if(i.column()==0)return QString::fromStdString(source->sequence(ids[row]).name);
  if(i.column()==1)return assignments[row]<0?"— Unassigned":QFileInfo(files[assignments[row]].path).fileName();
  if(i.column()==5)return "Add AB1…";
  if(i.column()==4)return reasons[row];
  if(assignments[row]<0)return "Not attempted";
  if(row>=results.size())return "Mapping pending";
  const auto& mapping=results[row];
  if(i.column()==2)return QString::fromStdString(mapping.orientation);
  return QString("%1 (overlap %2 bp, %3% identity)").arg(QString::fromStdString(mapping.quality))
      .arg(mapping.aligned).arg(mapping.identity*100,0,'f',1);
 }
 Qt::ItemFlags flags(const QModelIndex& i)const override{return QAbstractTableModel::flags(i)|(i.column()==1?Qt::ItemIsEditable:Qt::NoItemFlags);}
 bool setData(const QModelIndex& i,const QVariant& value,int role)override{if(role!=Qt::EditRole||i.column()!=1)return false;const auto file=value.toInt();if(file< -1||file>=int(files.size()))return false;if(assignments[i.row()]==file)return true;assignments[i.row()]=file;manual[i.row()]=true;reasons[i.row()]=file<0?"Unassigned manually — choose an AB1 to map":"Manual assignment";if(invalidate)invalidate();emit dataChanged(index(0,0),index(rowCount()-1,5));return true;}
 void refresh(){beginResetModel();endResetModel();}
};
class IdentifierDelegate final:public QStyledItemDelegate {
public:
 using QStyledItemDelegate::QStyledItemDelegate;
 void paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex& index) const override {
  const auto identifier=index.data(Qt::UserRole).toList();
  if (identifier.size()!=2) { QStyledItemDelegate::paint(painter,option,index);return; }
  auto item=option;initStyleOption(&item,index);
  const auto name=item.text;
  auto* style=item.widget?item.widget->style():QApplication::style();
  const auto r=style->subElementRect(QStyle::SE_ItemViewItemText,&item,item.widget).adjusted(3,0,-1,0);
  item.text.clear();
  style->drawControl(QStyle::CE_ItemViewItem,&item,painter,item.widget);
  const QFontMetrics metrics(item.font);
  const auto text=metrics.elidedText(name,Qt::ElideRight,r.width());
  QTextLayout layout(text,item.font,painter->device());
  QTextCharFormat format;format.setBackground(QColor("#b5dcfc"));format.setForeground(QColor("#123651"));
  const int begin=identifier[0].toInt(),end=begin+identifier[1].toInt();
  const int length=static_cast<int>(text.size())-(text.endsWith(QChar(0x2026))?1:0);
  if (begin<length) layout.setFormats({QTextLayout::FormatRange{begin,std::min(end,length)-begin,format}});
  layout.beginLayout();const auto line=layout.createLine();layout.endLayout();
  if (!line.isValid()) return;
  painter->save();painter->setClipRect(r);painter->setPen(item.palette.color(
   item.state.testFlag(QStyle::State_Selected)?QPalette::HighlightedText:QPalette::Text));
  layout.draw(painter,QPointF(r.left(),r.center().y()-line.height()/2));
  painter->restore();
 }
};
class Delegate final:public QStyledItemDelegate{public:Model* model;Delegate(Model* m,QObject* p):QStyledItemDelegate(p),model(m){}
 void paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex& index)const override{
  QStyleOptionComboBox combo;combo.rect=option.rect.adjusted(1,2,-1,-2);combo.state=option.state;combo.palette=option.palette;combo.currentText=index.data().toString();combo.editable=false;auto* style=option.widget?option.widget->style():QApplication::style();style->drawComplexControl(QStyle::CC_ComboBox,&combo,painter);style->drawControl(QStyle::CE_ComboBoxLabel,&combo,painter);
 }
 QWidget* createEditor(QWidget* parent,const QStyleOptionViewItem&,const QModelIndex&)const override{
  auto* c=new QComboBox(parent);c->setEditable(true);c->setInsertPolicy(QComboBox::NoInsert);c->setToolTip("Choose or search by AB1 filename; hover an item for its full path.");c->addItem("— Unassigned",-1);
  QHash<QString,int> counts;for(const auto& f:model->files)++counts[QFileInfo(f.path).fileName()];
  int popupWidth=240;for(std::size_t i=0;i<model->files.size();++i){const auto& f=model->files[i];const auto name=QFileInfo(f.path).fileName();const int duplicates=counts.value(name);const auto label=duplicates>1?name+" — "+QFileInfo(f.path).absolutePath():name;c->addItem(label,int(i));c->setItemData(int(i)+1,f.path,Qt::ToolTipRole);popupWidth=std::max(popupWidth,c->fontMetrics().horizontalAdvance(label)+48);}
  auto* view=new QListView(c);view->setTextElideMode(Qt::ElideNone);view->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);if(auto* screen=c->screen())popupWidth=std::min(popupWidth,screen->availableGeometry().width()-64);view->setMinimumWidth(popupWidth);c->setView(view);c->setMaxVisibleItems(16);c->completer()->setCompletionMode(QCompleter::PopupCompletion);c->completer()->setFilterMode(Qt::MatchContains);c->completer()->setCaseSensitivity(Qt::CaseInsensitive);c->completer()->popup()->setMinimumWidth(popupWidth);auto* self=const_cast<Delegate*>(this);QObject::connect(c,qOverload<int>(&QComboBox::activated),self,[self,c]{emit self->commitData(c);emit self->closeEditor(c);});return c;
 }
 void setEditorData(QWidget* w,const QModelIndex& i)const override{auto* c=static_cast<QComboBox*>(w);c->setCurrentIndex(c->findData(i.data(Qt::EditRole)));c->lineEdit()->setCursorPosition(0);}
 void setModelData(QWidget* w,QAbstractItemModel* m,const QModelIndex& i)const override{auto* c=static_cast<QComboBox*>(w);const int found=c->findText(c->currentText(),Qt::MatchExactly);if(found>=0)m->setData(i,c->itemData(found),Qt::EditRole);}
};
class AddDelegate final:public QStyledItemDelegate {public:using QStyledItemDelegate::QStyledItemDelegate;
 void paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex&)const override{QStyleOptionButton button;button.rect=option.rect.adjusted(3,3,-3,-3);button.text="Add AB1…";button.state=QStyle::State_Enabled;button.palette=option.palette;QApplication::style()->drawControl(QStyle::CE_PushButton,&button,painter);}
};
class Dialog final:public QDialog{public:
 Model model;QTableView* table;QLabel* status;QPushButton *apply,*preview,*add;std::shared_ptr<std::atomic_bool> cancel;bool running=false,closing=false,applied=false;std::uint64_t revision=0;
 QWidget* matchControls;
 QComboBox *matchMode,*separator;
 QLineEdit* literal;
 QSpinBox* field;
 Dialog(std::shared_ptr<Document> d,std::vector<SequenceId> ids,QWidget* p,const QString& partition):QDialog(p){setObjectName("traceLinkDialog");setWindowTitle("Link trace (AB1)");resize(1000,600);model.source=std::move(d);model.ids=std::move(ids);model.assignments.assign(model.ids.size(),-1);model.manual.resize(model.ids.size());model.reasons.assign(model.ids.size(),"No name match — try assigning manually");
  auto* l=new QVBoxLayout(this);auto* help=new QLabel("Assign AB1 files (click a file dropdown to choose/search). Add AB1… in a row assigns a new file there. The same trace may serve multiple sequences. Unassigned sequences and unused files are allowed. Assigned traces map automatically. Mapping certainty is separate from Phred quality.");help->setWordWrap(true);
  matchControls=new QWidget(this);
  auto* matchingLayout=new QHBoxLayout(matchControls);matchingLayout->setContentsMargins(0,0,0,0);
  matchMode=new QComboBox(matchControls);matchMode->setObjectName("traceMatchMode");
  matchMode->addItems({"Sequence name","Identifier within sequence name"});
  separator=new QComboBox(matchControls);separator->setObjectName("traceIdentifierSeparator");
  separator->addItems({"Whitespace","Underscore","Custom separator"});separator->setCurrentIndex(1);
  field=new QSpinBox(matchControls);field->setObjectName("traceIdentifierField");field->setRange(1,10000);
  literal=new QLineEdit(matchControls);literal->setObjectName("traceIdentifierLiteral");literal->setPlaceholderText("Separator");literal->setMaximumWidth(105);
  auto* separatorLabel=new QLabel("Field separator",matchControls);auto* fieldLabel=new QLabel("Field number",matchControls);
  matchingLayout->addWidget(new QLabel("Match by",matchControls));matchingLayout->addWidget(matchMode);
  matchingLayout->addWidget(separatorLabel);matchingLayout->addWidget(separator);matchingLayout->addWidget(literal);
  matchingLayout->addWidget(fieldLabel);matchingLayout->addWidget(field);matchingLayout->addStretch();
  l->addWidget(matchControls);
  matchMode->setToolTip("Extract an identifier from each sequence name and look for it in the AB1 filename, then in the internal AB1 sample name.");
  const auto optionsChanged=[this,separatorLabel,fieldLabel]{
   const bool active=matchMode->currentIndex()==1;
   separatorLabel->setVisible(active);fieldLabel->setVisible(active);
   separator->setVisible(active);field->setVisible(active);literal->setVisible(active&&separator->currentIndex()==2);
   rebuild_identifiers();
   if (!model.files.empty()) { model.invalidate();suggest_files({},true); }
   else model.refresh();
  };
  table=new QTableView(this);table->setObjectName("traceAssignments");table->setModel(&model);table->setItemDelegateForColumn(0,new IdentifierDelegate(table));table->setItemDelegateForColumn(1,new Delegate(&model,table));table->setItemDelegateForColumn(5,new AddDelegate(table));table->setWordWrap(false);table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);const int widths[]={180,260,100,310,230,100};for(int c=0;c<6;++c)table->setColumnWidth(c,widths[c]);table->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);table->setMaximumHeight(table->horizontalHeader()->sizeHint().height()+int(std::min<std::size_t>(16,model.ids.size()))*table->verticalHeader()->defaultSectionSize()+table->horizontalScrollBar()->sizeHint().height()+4);l->addWidget(table,1);
  status=new QLabel("Add AB1 files to begin.");status->setObjectName("traceLinkStatus");status->setWordWrap(true);l->addWidget(status);auto* b=new QDialogButtonBox(QDialogButtonBox::Apply|QDialogButtonBox::Cancel);l->addWidget(b);apply=b->button(QDialogButtonBox::Apply);apply->setObjectName("traceLinkApply");apply->setEnabled(false);preview=b->addButton("Preview",QDialogButtonBox::ActionRole);preview->setObjectName("traceLinkPreview");add=b->addButton("Add AB1 files…",QDialogButtonBox::ActionRole);add->setObjectName("traceLinkAdd");b->removeButton(add);l->insertWidget(0,add,0,Qt::AlignLeft);auto firstFont=add->font();firstFont.setBold(true);add->setFont(firstFont);add->setText("Batch add AB1 files…");add->setToolTip("Load a batch of AB1 files and suggest their matching sequences.");auto* firstNote=new QLabel("Start by batch adding AB1 files; matching names are assigned automatically. Then review, correct and apply the assignments.");firstNote->setWordWrap(true);l->insertWidget(1,firstNote);l->insertWidget(l->count()-1,help);
  if (!partition.isEmpty()) {
   auto* heading = new QLabel(tr("Partition: %1").arg(partition), this);
   heading->setObjectName("traceLinkPartition");
   heading->setTextFormat(Qt::PlainText);
   heading->setWordWrap(true);
   auto font = heading->font();
   font.setBold(true);
   heading->setFont(font);
   l->insertWidget(0, heading);
  }
  if(auto* screen=this->screen()){const auto size=screen->availableGeometry().size();resize(std::min(1000,std::max(360,size.width()-48)),std::min(std::min(600,table->maximumHeight()+200),std::max(360,size.height()-64)));}
  model.invalidate=[this]{setProperty("traceAssignmentsRevision",property("traceAssignmentsRevision").toLongLong()+1);model.results.clear();apply->setEnabled(false);status->setText("Assignments changed; updating peak mapping…");};
  connect(matchMode,&QComboBox::currentIndexChanged,this,optionsChanged);
  connect(separator,&QComboBox::currentIndexChanged,this,optionsChanged);
  connect(field,&QSpinBox::valueChanged,this,optionsChanged);
  connect(literal,&QLineEdit::editingFinished,this,optionsChanged);
  optionsChanged();
  connect(add,&QPushButton::clicked,this,[this]{add_files(-1);});connect(table,&QTableView::clicked,this,[this](auto i){if(i.column()==5)add_files(i.row());else if(i.column()==1){table->edit(i);if(auto* c=table->findChild<QComboBox*>())c->showPopup();}});connect(b,&QDialogButtonBox::rejected,this,&Dialog::reject);
  connect(preview,&QPushButton::clicked,this,[this]{run_preview();});connect(apply,&QPushButton::clicked,this,[this]{if(running||revision!=model.source->state_id()){status->setText("The alignment changed; reopen trace linking.");return;}try{std::vector<std::pair<SequenceId,std::shared_ptr<const TraceLink>>> links;for(std::size_t i=0;i<model.results.size();++i)if(model.results[i].link)links.push_back({model.ids[i],model.results[i].link});apply_trace_links(*model.source,links);applied=true;accept();}catch(const std::exception& e){status->setText(e.what());}});
 }
 void reject()override{if(running){closing=true;if(cancel)cancel->store(true);status->setText("Cancelling…");return;}QDialog::reject();}
 void busy(bool value){running=value;matchControls->setEnabled(!value);table->setEnabled(!value);preview->setEnabled(!value);add->setEnabled(!value);apply->setEnabled(false);}
 void add_files(int row){QStringList paths;if(row<0)paths=choose_open_files(this,"Add a batch of AB1 files",{},"Sanger chromatograms (*.ab1 *.abi);;All files (*)");else {auto path=choose_open_file(this,"Assign one AB1 file",{},"Sanger chromatograms (*.ab1 *.abi);;All files (*)");if(!path.isEmpty())paths<<path;}if(paths.isEmpty())return;cancel=std::make_shared<std::atomic_bool>(false);busy(true);auto* watcher=new QFutureWatcher<std::vector<File>>(this);
  connect(watcher,&QFutureWatcher<std::vector<File>>::finished,this,[this,watcher,row]{const auto added=watcher->result();watcher->deleteLater();busy(false);int first=-1;QStringList errors;
   for(const auto& f:added){if(!f.original){errors<<f.path+": "+f.note;continue;}auto found=std::find_if(model.files.begin(),model.files.end(),[&](const auto& old){return old.path==f.path;});int index=found==model.files.end()?int(model.files.size()):int(found-model.files.begin());if(found==model.files.end())model.files.push_back(f);if(first<0)first=index;}
   model.invalidate();
   if(row>=0&&first>=0){model.assignments[row]=first;model.manual[row]=true;model.reasons[row]="Manual assignment (added file)";model.refresh();status->setText(errors.isEmpty()?"File assigned. Preview again.":errors.join("\n"));if(closing)QDialog::reject();return;}
   suggest_files(errors,matchMode->currentIndex()==1);});
  const auto evidenceBudget=std::min<std::size_t>(model.source->bulk_edit_memory_limit(),512*1024*1024);std::size_t existing=0;for(const auto& f:model.files){existing+=f.original->calls.size()+f.original->quality.size()+f.original->peaks.size()*4;for(const auto& channel:f.original->channels)existing+=channel.size()*4;}
  watcher->setFuture(QtConcurrent::run([paths,cancelled=cancel,evidenceBudget,existing]{std::size_t used=existing;std::vector<File> result;for(const auto& path:paths){if(cancelled->load())break;File f;f.path=QFileInfo(path).absoluteFilePath();try{if(QFileInfo(path).size()>64*1024*1024)throw std::length_error("AB1 file exceeds the 64 MiB linking-input limit");
#ifdef _WIN32
   std::ifstream in(std::filesystem::path(f.path.toStdWString()),std::ios::binary);
#else
   std::ifstream in(f.path.toStdString(),std::ios::binary);
#endif
   if(!in)throw std::runtime_error("Could not read file");
   std::string note;const auto r=read_abif(in,QFileInfo(path).completeBaseName().toStdString(),f.path.toUtf8().toStdString(),&note);std::size_t bytes=r.trace->original->calls.size()+r.trace->original->quality.size()+r.trace->original->peaks.size()*4;for(const auto& channel:r.trace->original->channels)bytes+=channel.size()*4;if(used>evidenceBudget||bytes>evidenceBudget-used)throw std::length_error("Loaded trace evidence exceeds the working-memory limit; use a smaller batch");used+=bytes;f.original=r.trace->original;f.note=QString::fromStdString(note);
   }catch(const std::exception& e){f.note=e.what();}result.push_back(std::move(f));}return result;}));
 }
 void rebuild_identifiers() {
  model.identifiers.clear();
  if (matchMode->currentIndex()!=1) return;
  for (const auto id:model.ids) {
   const auto name=QString::fromStdString(model.source->sequence(id).name);
   model.identifiers.push_back(identifier_range(name,separator->currentIndex(),literal->text(),field->value()-1));
  }
 }
 void suggest_files(const QStringList& errors,bool recompute) {
  busy(true);
  auto stems=std::make_shared<std::vector<std::string>>();
  auto internal=std::make_shared<std::vector<std::string>>();
  auto names=std::make_shared<QStringList>();
  auto samples=std::make_shared<QStringList>();
  for (const auto& file:model.files) {
   const auto stem=QFileInfo(file.path).completeBaseName();
   stems->push_back(stem.toStdString());internal->push_back(file.original->sampleName);
   names->push_back(stem);samples->push_back(QString::fromStdString(file.original->sampleName));
  }
  auto counts=std::make_shared<QHash<QString,int>>();
  for (std::size_t i=0;i<model.identifiers.size();++i) if (const auto id=model.identifiers[i]) {
   const auto name=QString::fromStdString(model.source->sequence(model.ids[i]).name);
   ++(*counts)[name.mid(id->start,id->length).toCaseFolded()];
  }
  auto position=std::make_shared<std::size_t>(0);
  auto* matching=new QTimer(this);
  connect(matching,&QTimer::timeout,this,[this,matching,position,stems,internal,names,samples,counts,errors,recompute]{
   if (closing) { matching->stop();matching->deleteLater();busy(false);QDialog::reject();return; }
   QElapsedTimer elapsed;elapsed.start();
   while (*position<model.ids.size() && elapsed.elapsed()<3) {
    const auto i=(*position)++;
    if (model.manual[i] || (!recompute && model.assignments[i]>=0)) continue;
    const auto& name=model.source->sequence(model.ids[i]).name;
    int chosen=-1;QString reason="No unique name match — try assigning manually";
    if (matchMode->currentIndex()==1) {
     const auto id=model.identifiers[i];
     const auto identifier=id?QString::fromStdString(name).mid(id->start,id->length):QString{};
     const auto find=[&](const QStringList& values) {
      int result=-1;
      for (qsizetype j=0;j<values.size();++j) if (values[j].contains(identifier,Qt::CaseInsensitive)) {
       if (result>=0) return -2;
       result=static_cast<int>(j);
      }
      return result;
     };
     if (identifier.isEmpty()) reason="No identifier at this field";
     else if (counts->value(identifier.toCaseFolded())>1) reason="Identifier occurs in more than one sequence";
     else {
      chosen=find(*names);
      if (chosen>=0) reason="Identifier in file name";
      else if (chosen==-1) {
       chosen=find(*samples);
       if (chosen>=0) reason="Identifier in AB1 sample name";
      }
      if (chosen==-2) reason="Identifier matches several AB1 files";
     }
    } else {
     chosen=suggest_trace(name,*stems,*internal);
     if (chosen>=0) {
      const auto& stem=(*stems)[chosen];
      reason=name==stem||name.find(stem)!=std::string::npos||stem.find(name)!=std::string::npos?
       "File name match":"AB1 sequence name match";
     }
    }
    model.assignments[i]=std::max(-1,chosen);model.reasons[i]=reason;
   }
   status->setText(QString("Matching names: %1/%2").arg(*position).arg(model.ids.size()));
   if (*position!=model.ids.size()) return;
   matching->stop();matching->deleteLater();busy(false);model.refresh();
   status->setText(errors.isEmpty()?QString("%1 files loaded. Review assignments, then Preview.").arg(model.files.size()):errors.join("\n"));
  });matching->start(0);
 }
 void run_preview(){if(running)return;
  const auto budget=std::min<std::size_t>(model.source->bulk_edit_memory_limit(),256*1024*1024);std::size_t planned=model.ids.size()*sizeof(TraceMapping);
  for(std::size_t i=0;i<model.ids.size();++i)if(model.assignments[i]>=0){const auto count=model.source->sequence(model.ids[i]).symbols.residue_count();if(planned>budget||count>(budget-planned)/(2*sizeof(std::int32_t))){status->setText("Mapping output exceeds the working-memory limit. Assign fewer/shorter sequences; this preview respects the bulk setting and a 256 MiB cap.");return;}planned+=count*2*sizeof(std::int32_t);}
  if(planned>=budget){status->setText("Mapping preview exceeds the working-memory limit; choose fewer sequences.");return;}
  const auto cells=std::min<std::size_t>(8000000,(budget-planned)/16);
  busy(true);model.results.clear();model.refresh();revision=model.source->state_id();cancel=std::make_shared<std::atomic_bool>(false);auto* w=new QFutureWatcher<std::vector<TraceMapping>>(this);const auto source=model.source;const auto ids=model.ids;const auto files=model.files;const auto assignments=model.assignments;const auto cancelled=cancel;status->setText("Mapping both orientations…");
  connect(w,&QFutureWatcher<std::vector<TraceMapping>>::finished,this,[this,w]{model.results=w->result();w->deleteLater();busy(false);model.refresh();if(closing){QDialog::reject();return;}bool valid=false;std::size_t failed=0;for(const auto& r:model.results){valid|=bool(r.link);failed+=!r.link;}apply->setEnabled(valid&&revision==model.source->state_id());
   const auto unassigned=std::count(model.assignments.begin(),model.assignments.end(),-1);
   const auto weak=std::count_if(model.results.begin(),model.results.end(),[](const auto& r){return r.link&&r.quality=="Terrible";});
   status->setText(QString("<table cellspacing='4' cellpadding='5' style='color:#17212b'><tr>"
       "<td bgcolor='#d8efdf'>Mappings ready: <b>%1</b></td>"
       "<td bgcolor='#e0e5ee'>Unassigned: <b>%2</b></td>"
       "<td bgcolor='#fff0bd'>Review needed: <b>%3</b></td></tr></table>")
       .arg(model.results.size()-failed-weak).arg(unassigned).arg(failed-unassigned+weak));
   status->setToolTip("Review failed and Terrible mappings. Apply includes Terrible mappings. Failed and unassigned rows keep their existing traces.");
  });
  w->setFuture(QtConcurrent::run([source,ids,files,assignments,cancelled,cells]{std::vector<TraceMapping> results;for(std::size_t i=0;i<ids.size();++i){TraceMapping result;try{if(cancelled->load())break;if(assignments[i]>=0)result=map_trace(source->sequence(ids[i]).symbols.text(),files[assignments[i]].original,[cancelled]{return cancelled->load();},cells);}catch(const std::exception& e){result.reason=e.what();}results.push_back(std::move(result));}return results;}));
 }
};}
bool link_trace_dialog(std::shared_ptr<Document> d,const std::vector<SequenceId>& ids,QWidget* p,const QString& partition){Dialog dialog(std::move(d),ids,p,partition);dialog.exec();return dialog.applied;}
}
