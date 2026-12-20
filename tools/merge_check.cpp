#include "test_preferences.hpp"
#include "gui/main_window.hpp"
#include "gui/alignment_view.hpp"
#include "gui/merge_dialog.hpp"
#include "core/session.hpp"
#include "core/abif.hpp"
#include "../tests/abif_fixture.hpp"
#include <QAction>
#include <QClipboard>
#include <QMouseEvent>
#include <QAbstractScrollArea>
#include <QScrollArea>
#include <QScrollBar>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QHeaderView>
#include <QFileDialog>
#include <QMenu>
#include <QMessageBox>
#include <QTableWidget>
#include <QMimeData>
#include <QDialog>
#include <QElapsedTimer>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using namespace kleiotide;
namespace {
void need(bool b,const char* message){if(!b)throw std::runtime_error(message);}
template<class T>T* child(QObject& parent,const char* name){auto* result=parent.findChild<T*>(name);need(result,name);return result;}
template<class F>void until(QApplication& app,F done){QElapsedTimer elapsed;elapsed.start();while(!done()&&elapsed.elapsed()<20000){app.processEvents();QThread::msleep(1);}need(done(),"GUI timeout");}
template<class F>void workflow(MainWindow& window,const char* action,F step){
    bool done=false;QString error;QElapsedTimer elapsed;elapsed.start();QTimer timer;timer.setInterval(2);
    QObject::connect(&timer,&QTimer::timeout,[&]{try{need(elapsed.elapsed()<20000,"Dialog timeout");if(auto* dialog=window.findChild<QDialog*>("mergeDialog")){if(step(*dialog)){done=true;timer.stop();}}}catch(const std::exception& e){error=e.what();timer.stop();if(auto* d=window.findChild<QDialog*>("mergeDialog"))d->reject();}});
    timer.start();child<QAction>(window,action)->trigger();need(error.isEmpty(),qPrintable(error));need(done,"Workflow completed");
}
Record traced(std::string name,std::string bases,std::vector<std::uint8_t> q){std::istringstream in(test::synthetic_abif(bases));auto r=read_abif(in,name,"missing.ab1");auto original=std::make_shared<Chromatogram>(*r.trace->original);original->quality=std::move(q);auto link=std::make_shared<TraceLink>(*r.trace);link->original=original;r.trace=link;return r;}
}
QString consensus_preview(QDialog& d){auto* copy=d.findChild<QPushButton*>("mergeCopyAlignment");if(!copy)throw std::runtime_error("Missing read alignment copy");copy->click();return QApplication::clipboard()->text().section('\n',1,1);}
int main(int argc,char** argv){QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);QApplication app(argc,argv);try{kleiotide::TestPreferences testPreferences;
    QTemporaryDir directory;Document source;source.load({{"first","AGATACACA-------"},{"second","----ACACAGATATAG"},{"left","AGATACACA-------"},{"middle","----ACACAGAT----"},{"right","-------CAGATATAG"},{"protein","MDEF",RowKind::Protein},{"mask","0123",RowKind::Mask},traced("trace1","ACGT",{40,30,30,0}),traced("trace2","GTAC",{20,30,25,0})});
    source.apply_groups({{1,"Originals",0x0072b2}},{{1,1},{2,1},{8,1},{9,1}});
    const auto path=directory.filePath("merge.kleio");{std::ofstream out(path.toStdString(),std::ios::binary);write_session(out,source);}
    MainWindow window;window.resize(1400,960);window.show();window.open_path(path);auto* view=dynamic_cast<AlignmentView*>(window.centralWidget());need(view,"Alignment view");
    until(app,[&]{return view->isEnabled()&&window.current_document().rows().size()==9;});
    auto standard=[&](const QKeySequence& shortcut){for(auto* action:window.findChildren<QAction*>())if(action->shortcut()==shortcut)return action;throw std::runtime_error("Missing Undo/Redo");};
    view->unselect_all();need(!child<QAction>(window,"mergeSelectedSequences")->isEnabled(),"No selection disables merge");view->select_ids({1});need(!child<QAction>(window,"findOverlapAndMerge")->isEnabled(),"Single name disables merge");view->select_ids({1,6});need(!child<QAction>(window,"mergeSelectedSequences")->isEnabled(),"Protein mixed selection disables merge");view->select_ids({1,7});need(!child<QAction>(window,"findOverlapAndMerge")->isEnabled(),"Mask mixed selection disables overlap merge");
    view->select_ids({1,2});const auto before=window.current_document().state_id();const auto trace=window.current_document().sequence(8).trace;
    workflow(window,"mergeSelectedSequences",[&](QDialog& d){if(!child<QPushButton>(d,"mergeApply")->isEnabled())return false;auto* status=child<QLabel>(d,"mergeStatus");need(status->height()>=status->heightForWidth(status->width()),"Wrapped merge statistics fit their label");need(child<QLabel>(d,"mergeHeading")->geometry().bottom()<status->geometry().top(),"Merge heading and statistics never overlap");need(d.findChild<QPushButton*>("mergeApply")->isVisible(),"Merge footer remains visible");need(child<QLineEdit>(d,"mergeName")->text()=="first_merged","Default first name");auto* readPreview=child<QAbstractScrollArea>(d,"mergeAlignment");QApplication::sendPostedEvents(nullptr,QEvent::LayoutRequest);if(readPreview->parentWidget()->layout())readPreview->parentWidget()->layout()->activate();need(readPreview->geometry().bottom()<child<QPushButton>(d,"mergeCopyAlignment")->geometry().top(),"Read preview and Copy button do not overlap");const int divider=std::min(280,readPreview->viewport()->width()-70);auto pointer=[&](QEvent::Type type,int x,Qt::MouseButton button,Qt::MouseButtons buttons){QPointF local(x,12),global=readPreview->viewport()->mapToGlobal(QPoint(x,12));QMouseEvent event(type,local,global,button,buttons,Qt::NoModifier);QApplication::sendEvent(readPreview->viewport(),&event);};pointer(QEvent::MouseButtonPress,180,Qt::LeftButton,Qt::LeftButton);pointer(QEvent::MouseMove,divider,Qt::NoButton,Qt::LeftButton);pointer(QEvent::MouseButtonRelease,divider,Qt::LeftButton,Qt::NoButton);const auto frame=readPreview->viewport()->grab();const auto pixels=frame.toImage();bool dividerPainted=false;const int pixelX=qRound((divider-1)*frame.devicePixelRatio());for(int delta=-3;delta<=3;++delta){const auto c=pixels.pixelColor(std::clamp(pixelX+delta,0,pixels.width()-1),qRound(2*frame.devicePixelRatio()));if(std::abs(c.red()-101)<50&&std::abs(c.green()-117)<50&&std::abs(c.blue()-137)<50)dividerPainted=true;}need(dividerPainted,"Name divider follows a real mouse drag");need(consensus_preview(d)=="AGATACACAGATATAG","Aligned preview");need(child<QLabel>(d,"mergeStatus")->text().contains("5 overlapping"),"Overlap count visible");need(!child<QCheckBox>(d,"mergeQuality")->isEnabled(),"Missing traces disable Q");child<QLineEdit>(d,"mergeName")->setText("custom_merged");child<QPushButton>(d,"mergeCopyAlignment")->click();const auto copied=QApplication::clipboard()->text().split('\n');need(copied.size()==7&&copied[0]==">custom_merged"&&copied[2]==">first"&&copied[4]==">second","Clipboard contains consensus and source FASTA headers");need(copied[1].size()==copied[3].size()&&copied[1].size()==copied[5].size()&&copied[3].contains('-'),"Clipboard alignment retains equal width and gap padding");if(argc>1){d.layout()->activate();need(d.grab().save(QString::fromLocal8Bit(argv[1])+"/merge_aligned.png"),"Aligned screenshot");auto* alignment=d.findChild<QAbstractScrollArea*>("mergeAlignment");need(alignment,"Read alignment preview");for(auto* parent=alignment->parentWidget();parent;parent=parent->parentWidget())if(auto* scroll=qobject_cast<QScrollArea*>(parent)){scroll->ensureWidgetVisible(alignment);break;}need(d.grab().save(QString::fromLocal8Bit(argv[1])+"/merge_read_alignment.png"),"Read alignment screenshot");}child<QPushButton>(d,"mergeApply")->click();return true;});
    const auto id=window.current_document().rows().back().id;need(window.current_document().rows().size()==10&&window.current_document().sequence(id).name=="custom_merged"&&!window.current_document().sequence(id).trace,"Append custom untraced result");need(window.current_document().sequence(1).symbols.text()=="AGATACACA-------"&&window.current_document().sequence(2).groupId==1&&window.current_document().sequence(8).trace==trace,"Originals and metadata preserved");need(view->selected_ids()==std::vector<SequenceId>({id}),"Result selected");standard(QKeySequence::Undo)->trigger();need(window.current_document().rows().size()==9&&window.current_document().state_id()==before,"One Undo");standard(QKeySequence::Redo)->trigger();need(window.current_document().rows().back().id==id,"One Redo stable result ID");standard(QKeySequence::Undo)->trigger();
    view->select_ids({3,4,5});int stage=0;
    workflow(window,"findOverlapAndMerge",[&](QDialog& d){auto* preview=child<QPushButton>(d,"mergePreview");auto* apply=child<QPushButton>(d,"mergeApply");if(stage==0&&preview->isEnabled()){need(!apply->isEnabled(),"Minimum 20 rejects short example");child<QSpinBox>(d,"mergeMinimumOverlap")->setValue(4);preview->click();stage=1;}else if(stage==1&&apply->isEnabled()){need(consensus_preview(d)=="AGATACACAGATATAG","Chained exact preview");need(!child<QCheckBox>(d,"mergeQuality")->isEnabled(),"Exact mode never relaxes using Q");if(argc>1){d.layout()->activate();need(d.grab().save(QString::fromLocal8Bit(argv[1])+"/merge_overlap.png"),"Overlap screenshot");}apply->click();return true;}return false;});
    need(window.current_document().rows().back().symbols.text()=="AGATACACAGATATAG","Exact result starts in column one");standard(QKeySequence::Undo)->trigger();
    view->select_ids({8,9});stage=0;
    workflow(window,"mergeSelectedSequences",[&](QDialog& d){auto* preview=child<QPushButton>(d,"mergePreview");auto* apply=child<QPushButton>(d,"mergeApply");if(stage==0&&apply->isEnabled()){need(consensus_preview(d)=="RYRY","Default IUPAC preview");need(child<QCheckBox>(d,"mergeQuality")->isEnabled(),"All traces enable Q");child<QCheckBox>(d,"mergeQuality")->setChecked(true);child<QSpinBox>(d,"mergeQualityMargin")->setValue(5);need(!apply->isEnabled(),"Setting change invalidates preview");preview->click();stage=1;}else if(stage==1&&apply->isEnabled()){need(consensus_preview(d)=="AYGY"&&child<QLabel>(d,"mergeStatus")->text().contains("2 resolved by Q"),"Q preview and resolved count");
        auto* conflicts=child<QTableView>(d,"mergeConflicts");
        const auto choices=conflicts->model()->index(0,2).data(Qt::UserRole).toStringList();
        need(choices.front()=="A" && choices.contains("R"),"Retain the IUPAC union after Q resolution");
        need(!child<QComboBox>(d,"mergeContigChoice")->isVisible(),"Aligned merges hide the contig chooser");
        need(child<QAbstractScrollArea>(d,"mergeTraces")->isVisible(),"Linked traces beside conflicts");
        child<QPushButton>(d,"mergeCopyConflicts")->click();
        need(QApplication::clipboard()->text().contains("State counts"),"Copy conflict table");
        child<QLineEdit>(d,"mergeName")->clear();need(!apply->isEnabled(),"Empty title disables Apply");child<QLineEdit>(d,"mergeName")->setText("quality_consensus");if(argc>1){d.layout()->activate();need(d.grab().save(QString::fromLocal8Bit(argv[1])+"/merge_quality.png"),"Quality screenshot");}apply->click();return true;}return false;});
    need(window.current_document().rows().back().symbols.text()=="AYGY"&&window.current_document().sequence(8).trace==trace,"Q result retains source evidence");standard(QKeySequence::Undo)->trigger();
    view->select_ids({1,2});workflow(window,"mergeSelectedSequences",[&](QDialog& d){if(!child<QPushButton>(d,"mergeApply")->isEnabled())return false;d.reject();return true;});need(window.current_document().state_id()==before,"Cancel does not mutate source");

    Document linked;
    linked.load({traced("one","ACGTAC",{35,34,33,32,31,30}),{"two","ATGT-C"}});
    linked.split_partition(3,"left","right");
    const auto linkedPath=directory.filePath("partitioned.kleio");
    {std::ofstream out(linkedPath.toStdString(),std::ios::binary);write_session(out,linked);}
    MainWindow partitionWindow;
    partitionWindow.show();
    partitionWindow.open_path(linkedPath);
    auto* splitView=dynamic_cast<AlignmentView*>(partitionWindow.centralWidget());
    until(app,[&]{return splitView->isEnabled()&&partitionWindow.current_document().rows().size()==2;});
    splitView->select_ids({1,2});
    workflow(partitionWindow,"mergeSelectedSequences",[&](QDialog& d){
        if(!child<QPushButton>(d,"mergeApply")->isEnabled())return false;
        auto* table=child<QTableView>(d,"mergeConflicts");
        auto* conflicts=table->model();
        need(conflicts->rowCount()==2 && conflicts->index(1,0).data()=="right","Partition names in conflict table");
        table->setCurrentIndex(conflicts->index(1,0));
        need(child<QAbstractScrollArea>(d,"mergeTraces")->isVisible(),"Trace beside second partition");
        need(conflicts->index(0,3).data().toString().contains("C × 1"),"Conflict counts");
        const auto choice=conflicts->index(0,2);
        table->setCurrentIndex(choice);
        table->clicked(choice);
        auto* editor=table->findChild<QComboBox*>();
        need(editor && editor->findData("N")>=0,"Open the editable consensus dropdown");
        editor->setCurrentIndex(editor->findData("N"));
        editor->hidePopup();
        editor->activated(editor->currentIndex());
        need(choice.data()=="N" && conflicts->setData(conflicts->index(1,2),"-"),
             "Choose N and a gap in the conflict model");
        need(consensus_preview(d)=="ANGT-C","Copy uses manual resolutions");
        const auto bytes=QApplication::clipboard()->mimeData()->data("application/x-kleiotide-sequences");
        std::istringstream input(bytes.toStdString());
        const auto restored=read_session(input);
        need(restored.document.partitions()==linked.partitions() && restored.document.rows().size()==3,
             "Copied consensus and reads retain partitions");
        child<QPushButton>(d,"mergeApply")->click();
        return true;
    });
    need(partitionWindow.current_document().rows().back().symbols.text()=="ANGT-C","Apply honors manual consensus");

    // Refined menu structure and tolerant/partial workflows.
    auto* menu=qobject_cast<QMenu*>(child<QAction>(window,"setSequenceType")->parent());need(menu,"Sequence menu owner");const auto actions=menu->actions();
    need(actions.size()>10&&actions[0]->objectName()=="setSequenceType"&&actions[1]->isSeparator()&&
        actions[2]->objectName()=="linkTrace"&&actions[3]->objectName()=="deleteTrace"&&actions[4]->isSeparator()&&
        actions[5]->objectName()=="doublePeakCalling"&&actions[6]->isSeparator()&&
        actions[7]->objectName()=="mergeSelectedSequences"&&actions[8]->objectName()=="findOverlapAndMerge"&&
        actions[9]->objectName()=="collapseIdentical"&&actions[10]->isSeparator(),"Type, trace, double peak and merge subsections");
    Document expanded;expanded.load({{"left","acgtACGTTAGC"},{"substitution","ACGCTAGCttaa"},{"insertion","ACGATTAGCttaa"},{"isolated",std::string(40,'T')},{"exact_right","ACGTTAGCttaa"},{"other_left","TTTTCCCCCTTTTCCC"},{"other_right","CCCTTTTCCCCAAA"}});
    const auto expandedPath=directory.filePath("refined.kleio");{std::ofstream out(expandedPath.toStdString(),std::ios::binary);write_session(out,expanded);}
    MainWindow refined;refined.resize(1400,1000);refined.show();refined.open_path(expandedPath);auto* refinedView=dynamic_cast<AlignmentView*>(refined.centralWidget());until(app,[&]{return refinedView->isEnabled()&&refined.current_document().rows().size()==7;});const auto cleanState=refined.current_document().state_id();
    refinedView->select_ids({1,2});stage=0;
    workflow(refined,"findOverlapAndMerge",[&](QDialog& d){auto* preview=child<QPushButton>(d,"mergePreview");auto* apply=child<QPushButton>(d,"mergeApply");if(stage==0&&preview->isEnabled()&&child<QFrame>(d,"mergeNotice")->property("mergeState")!="working"){need(child<QFrame>(d,"mergeNotice")->property("mergeState")=="error","Failed search has a prominent error banner");if(argc>1)need(d.grab().save(QString::fromLocal8Bit(argv[1])+"/merge_failure.png"),"Failure screenshot");child<QSpinBox>(d,"mergeMinimumOverlap")->setValue(7);child<QSpinBox>(d,"mergeMaximumEdits")->setValue(1);preview->click();stage=1;}else if(stage==1&&apply->isEnabled()){need(consensus_preview(d)=="acgtACGYTAGCttaa","Tolerant preview preserves lowercase flanks");need(d.findChild<QAbstractScrollArea*>("mergeAlignment"),"Original read alignment is visible");need(!d.findChild<QPlainTextEdit*>("mergeSequence"),"Contig-only preview removed");need(child<QFrame>(d,"mergeNotice")->property("mergeState")=="ready"&&child<QLabel>(d,"mergeHeading")->font().bold(),"Prominent result banner");need(!d.findChild<QPushButton*>("mergeNextConflict")&&!d.findChild<QPushButton*>("mergePreviousConflict"),"Conflict navigation buttons removed");if(argc>1)need(d.grab().save(QString::fromLocal8Bit(argv[1])+"/merge_tolerant.png"),"Tolerant screenshot");apply->click();return true;}return false;});need(refined.current_document().rows().back().symbols.text()=="acgtACGYTAGCttaa","Tolerant Apply");
    for(auto* a:refined.findChildren<QAction*>())if(a->shortcut()==QKeySequence::Undo){a->trigger();break;}
    refinedView->select_ids({1,3});stage=0;
    workflow(refined,"findOverlapAndMerge",[&](QDialog& d){auto* preview=child<QPushButton>(d,"mergePreview");if(stage==0&&preview->isEnabled()){child<QSpinBox>(d,"mergeMinimumOverlap")->setValue(8);child<QSpinBox>(d,"mergeMaximumEdits")->setValue(1);preview->click();stage=1;}else if(stage==1&&child<QPushButton>(d,"mergeApply")->isEnabled()){need(consensus_preview(d)=="acgtACGATTAGCttaa"&&child<QLabel>(d,"mergeStatus")->text().contains("1 indel"),"Indel merge preview and count");d.reject();return true;}return false;});
    refinedView->select_ids({1,2,4});stage=0;const auto savedPath=directory.filePath("partial.fasta");QTimer picker;picker.setInterval(2);QObject::connect(&picker,&QTimer::timeout,[&]{if(auto* dialog=qobject_cast<QFileDialog*>(QApplication::activeModalWidget())){picker.stop();dialog->selectFile(savedPath);QMetaObject::invokeMethod(dialog,"accept",Qt::QueuedConnection);}});
    workflow(refined,"findOverlapAndMerge",[&](QDialog& d){auto* preview=child<QPushButton>(d,"mergePreview");if(stage==0&&preview->isEnabled()){child<QSpinBox>(d,"mergeMinimumOverlap")->setValue(7);child<QSpinBox>(d,"mergeMaximumEdits")->setValue(1);preview->click();stage=1;}else if(stage==1&&child<QFrame>(d,"mergeNotice")->property("mergeState")=="partial"){need(child<QPushButton>(d,"mergeApply")->isEnabled()&&child<QPushButton>(d,"mergeSaveFasta")->isEnabled()&&!d.findChild<QCheckBox*>("mergeAllowPartial"),"Partial result is usable by default without opt-in");auto* table=child<QTableWidget>(d,"mergePlacements");
        auto placementHeight=[table]{
            const auto actual=table->height(),minimum=table->minimumHeight(),maximum=table->maximumHeight();
            if(actual!=minimum || actual!=maximum)
                throw std::runtime_error(QString("Placement height follows the row count (height %1, minimum %2, maximum %3)")
                                         .arg(actual).arg(minimum).arg(maximum).toStdString());
        };
        placementHeight();
        const int rowsBottom=table->rowViewportPosition(2)+table->rowHeight(2);
        if(rowsBottom>table->viewport()->height())
            throw std::runtime_error(QString("Short placement tables show every row (rows %1, viewport %2, table %3, header %4/%5, scrollbar range %6)")
                .arg(rowsBottom).arg(table->viewport()->height()).arg(table->height())
                .arg(table->horizontalHeader()->height()).arg(table->horizontalHeader()->sizeHint().height())
                .arg(table->horizontalScrollBar()->maximum()).toStdString());
        need(table->verticalScrollBar()->maximum()==0,"Short placement tables do not need vertical scrolling");
        child<QPushButton>(d,"mergeCopyPlacements")->click();
        need(QApplication::clipboard()->text().contains("Source sequence"),"Copy placements independently");
        need(table->rowCount()==3&&table->item(2,1)->text().startsWith("Excluded:"),"Excluded read identified");need(child<QFrame>(d,"mergeNotice")->property("mergeState")=="partial","Distinct partial banner");need(child<QPushButton>(d,"mergeApply")->isEnabled(),"Partial Apply enabled");if(argc>1)need(d.grab().save(QString::fromLocal8Bit(argv[1])+"/merge_partial.png"),"Partial screenshot");stage=2;picker.start();child<QPushButton>(d,"mergeSaveFasta")->click();stage=3;}else if(stage==3){std::ifstream input(savedPath.toStdString());std::string content((std::istreambuf_iterator<char>(input)),{});need(content==">left_merged\nacgtACGYTAGCttaa\n","Saved partial FASTA matches preview/name/case");d.reject();return true;}return false;});need(refined.current_document().state_id()==cleanState&&refined.current_document().rows().size()==7,"Save FASTA is read-only for source alignment");
    refinedView->select_ids({1,2,3,4,5,6});
    stage=0;
    int originalWidth=0;
    QElapsedTimer placementResize;
    workflow(refined,"findOverlapAndMerge",[&](QDialog& d){
        auto* table=child<QTableWidget>(d,"mergePlacements");
        if(stage==0 && table->rowCount()==6){
            originalWidth=table->columnWidth(1);
            table->setColumnWidth(1,table->width()+100);
            placementResize.start();
            stage=1;
        }else if(stage==1){
            const int fifthRowBottom=table->rowViewportPosition(4)+table->rowHeight(4);
            const bool showsFiveRows=table->horizontalScrollBar()->maximum()>0 &&
                table->verticalScrollBar()->maximum()>0 && fifthRowBottom<=table->viewport()->height();
            if(!showsFiveRows && placementResize.elapsed()<1000)return false;
            if(!showsFiveRows)
                throw std::runtime_error(QString("Six placements show five full rows (fifth row bottom %1, viewport %2, table %3, horizontal range %4, vertical range %5)")
                    .arg(fifthRowBottom).arg(table->viewport()->height()).arg(table->height())
                    .arg(table->horizontalScrollBar()->maximum()).arg(table->verticalScrollBar()->maximum()).toStdString());
            need(table->height()==table->minimumHeight() && table->height()==table->maximumHeight(),
                 "Placement height stays fixed after showing the horizontal scrollbar");
            table->setColumnWidth(1,originalWidth);
            stage=2;
        }else if(stage==2){
            need(table->height()==table->minimumHeight() && table->height()==table->maximumHeight(),
                 "Placement height stays fixed after restoring column width");
            d.reject();
            return true;
        }
        return false;
    });
    refinedView->select_ids({1,5,6,7});stage=0;
    workflow(refined,"findOverlapAndMerge",[&](QDialog& d){auto* preview=child<QPushButton>(d,"mergePreview");if(stage==0&&preview->isEnabled()){child<QSpinBox>(d,"mergeMinimumOverlap")->setValue(8);preview->click();stage=1;}else if(stage==1&&child<QComboBox>(d,"mergeContigChoice")->count()==2){auto* combo=child<QComboBox>(d,"mergeContigChoice");const auto first=consensus_preview(d);combo->setCurrentIndex(1);need(consensus_preview(d)!=first&&child<QPushButton>(d,"mergeApply")->isEnabled(),"Contig selection changes preview and remains usable");child<QPushButton>(d,"mergeApply")->click();return true;}return false;});need(refined.current_document().rows().size()==8,"Chosen separate component appended");

    Document repeatSource;repeatSource.load({{"seq1","TTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTAT"},{"seq2","TTTTTTTTTTTTTTTTTTTTTTTTTATTTTTTTTTTTTTTT"}});const auto repeatPath=directory.filePath("repeat_priority.kleio");{std::ofstream out(repeatPath.toStdString(),std::ios::binary);write_session(out,repeatSource);}MainWindow repeatWindow;repeatWindow.show();repeatWindow.open_path(repeatPath);auto* repeatView=dynamic_cast<AlignmentView*>(repeatWindow.centralWidget());until(app,[&]{return repeatView->isEnabled()&&repeatWindow.current_document().rows().size()==2;});repeatView->select_ids({1,2});stage=0;
    workflow(repeatWindow,"findOverlapAndMerge",[&](QDialog& d){auto* apply=child<QPushButton>(d,"mergeApply");if(!apply->isEnabled())return false;need(consensus_preview(d)=="TTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTTATTTTTTTTTTTTTTT","User repeat example has the exact no-conflict contig at every allowance");need(child<QLabel>(d,"mergeStatus")->text().contains("0 edit events"),"Zero assumed differences shown");if(stage<2){child<QSpinBox>(d,"mergeMaximumEdits")->setValue(++stage);child<QPushButton>(d,"mergePreview")->click();return false;}auto* status=child<QLabel>(d,"mergeStatus");auto* notice=child<QFrame>(d,"mergeNotice");d.layout()->activate();need(status->mapTo(notice,QPoint(0,0)).y()+status->height()<=notice->height(),"Full statistics label fits inside result banner");if(argc>1)need(d.grab().save(QString::fromLocal8Bit(argv[1])+"/merge_minimum_edits.png"),"Minimum-edit screenshot");apply->click();return true;});need(repeatWindow.current_document().rows().size()==3,"Minimum-edit contig Apply");
    if(argc>2){MainWindow recovered;recovered.show();bool recoveryMessage=false;QTimer acknowledge;acknowledge.setInterval(2);QObject::connect(&acknowledge,&QTimer::timeout,[&]{if(auto* message=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());message&&message->windowTitle()=="AB1 import notes"){recoveryMessage=message->text().contains("23 bytes");message->accept();acknowledge.stop();}});acknowledge.start();recovered.open_path(QString::fromLocal8Bit(argv[2]));until(app,[&]{return recoveryMessage&&recovered.current_document().rows().size()==1;});need(recovered.current_document().rows()[0].trace->original->calls.size()==580,"Actual renamed AB1 opens through GUI");}
    // Independent dialog rejects a plan if another owner changed the document.
    auto stale=std::make_shared<Document>();stale->load({{"one","ACGT"},{"two","ATGT"}});stage=0;QTimer staleTimer;staleTimer.setInterval(2);QObject::connect(&staleTimer,&QTimer::timeout,[&]{if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());d&&d->objectName()=="mergeDialog"){if(stage==0&&child<QPushButton>(*d,"mergeApply")->isEnabled()){stale->rename({{1,"external rename"}});child<QPushButton>(*d,"mergeApply")->click();stage=1;}else if(stage==1&&child<QLabel>(*d,"mergeStatus")->text().contains("alignment changed")){stage=2;staleTimer.stop();d->reject();}}});staleTimer.start();need(!merge_sequences_dialog(stale,{1,2},MergeMode::Aligned,&window)&&stage==2&&stale->rows().size()==2,"Stale plan rejected atomically");
    auto large=std::make_shared<Document>();large->load({{"one",std::string(12000,'A')},{"two",std::string(12000,'A')}});QTimer cancel;cancel.setInterval(1);QObject::connect(&cancel,&QTimer::timeout,[&]{if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());d&&d->objectName()=="mergeDialog"){cancel.stop();d->reject();}});std::size_t ticks=0;QTimer heartbeat;heartbeat.setInterval(1);QObject::connect(&heartbeat,&QTimer::timeout,[&]{++ticks;});heartbeat.start();cancel.start();need(!merge_sequences_dialog(large,{1,2},MergeMode::ExactOverlap,&window)&&ticks>0&&!large->can_undo(),"Running cancellation is responsive and read-only");
    std::cout<<"PASS merge GUI: zero-edit priority at allowances 0/1/2, tolerant substitutions/indels, conflict highlights without navigation buttons, lowercase, default partial results, component selection, read-only FASTA save, renamed AB1 recovery, menu section; menu eligibility, aligned/exact/Q preview and Apply, custom/empty name, source evidence/groups, single Undo/Redo, Cancel, stale rejection and running cancellation\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
