#include "gui/alignment_view.hpp"
#include "gui/chromatogram_view.hpp"
#include "gui/main_window.hpp"
#include "core/session.hpp"
#include "test_preferences.hpp"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QClipboard>
#include <QToolBar>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace kleiotide;

namespace {
void check(bool condition,const char* message) {
    if (!condition) throw std::runtime_error(message);
}
template<class T>
T* child(QWidget* widget,const char* name) {
    auto* value=widget->findChild<T*>(name);
    check(value,name);
    return value;
}
void until(const auto& condition) {
    QElapsedTimer timer;timer.start();
    while (!condition() && timer.elapsed()<5000) {
        QApplication::processEvents();
        QThread::msleep(2);
    }
    check(condition(),"Timed out waiting for the partition window.");
}
void fasta(const QString& path,std::string_view data) {
    std::ofstream output(path.toStdString(),std::ios::binary);
    output<<data;
    check(bool(output),"Write test FASTA");
}
void drop_files(QListWidget* list,const QStringList& paths) {
    QMimeData mime;
    QList<QUrl> urls;
    for (const auto& path:paths) urls.push_back(QUrl::fromLocalFile(path));
    mime.setUrls(urls);
    const QPoint point(20,20);
    QDragEnterEvent enter(point,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(list->viewport(),&enter);
    QDropEvent drop(QPointF(point),Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(list->viewport(),&drop);
    check(enter.isAccepted() && drop.isAccepted(),"Local file drop accepted");
}
void mouse(AlignmentView* view,QEvent::Type type,QPoint at) {
    const auto button=type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton;
    const auto buttons=type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton;
    QMouseEvent event(type,at,view->viewport()->mapToGlobal(at),button,buttons,Qt::NoModifier);
    QApplication::sendEvent(view->viewport(),&event);
}
void click(AlignmentView* view,QPoint at) {
    mouse(view,QEvent::MouseButtonPress,at);
    mouse(view,QEvent::MouseButtonRelease,at);
}

}

int main(int argc,char** argv) {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc,argv);
    try {
        TestPreferences preferences;
        QTemporaryDir directory;
        const auto its=directory.filePath("ITS.fasta");
        const auto lsu=directory.filePath("LSU.fasta");
        fasta(its,">ITS_A::specimen A\nAC-T\n>ITS_B::specimen B\nAC\n");
        fasta(lsu,">LSU_A::specimen A\nGCT\n>LSU_C::specimen C\nG-T\n");
        MainWindow window;
        window.show();
        auto* toolbar=child<QToolBar>(&window,"editingToolbar");
        const auto actions=toolbar->actions();
        const auto index=[&](const char* name){return actions.indexOf(child<QAction>(&window,name));};
        check(index("translationToggle")==index("motifSearchToggle")+1 &&
              index("identityDots")+1==index("residueDisplay.monochrome") &&
              index("appSettingsAction")>index("residueDisplay.backgrounds"),"Editing toolbar order");
        check(!child<QAction>(&window,"appSettingsAction")->icon().isNull() &&
              !child<QCheckBox>(&window,"motifScope")->isChecked(),"Settings icon and default whole-alignment motif scope");
        check(index("lockAllGaps")>=0 && index("unlockAllGaps")==index("lockAllGaps")+1 &&
              !child<QAction>(&window,"lockAllGaps")->isCheckable() &&
              !child<QAction>(&window,"unlockAllGaps")->isCheckable(),"Separate one-shot gap actions");
        QString failure;
        QTimer::singleShot(0,&window,[&] {
            auto* dialog=dynamic_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) { failure="Missing concatenation dialog";return; }
            try {
                auto* list=child<QListWidget>(dialog,"inputAlignments");
                auto* open=child<QPushButton>(dialog,"openConcatenatedAlignment");
                auto* grid=child<QTableView>(dialog,"sampleOccupancy");
                auto* includeCurrent=child<QCheckBox>(dialog,"includeCurrentAlignment");
                check(!includeCurrent->isChecked()&&!includeCurrent->isEnabled(),"Empty sessions are excluded by default");
                drop_files(list,{its});
                check(list->count()==1 && !open->isEnabled(),"First drop alone cannot create an alignment");
                drop_files(list,{lsu});
                until([&]{return open->isEnabled();});
                check(list->count()==2 && grid->model()->rowCount()==4,"Second drop updates exact-name matching");
                const auto* notice=child<QLabel>(dialog,"concatenationNotice");
                check(notice->isVisible() && notice->text().startsWith("Warning"),"Disconnected partitions warn");
                auto* coverage=child<QTableWidget>(dialog,"partitionCounts");
                check(!coverage->isVisible(),"Sample occupancy inset starts collapsed");
                child<QToolButton>(dialog,"sampleCoverageToggle")->click();
                check(coverage->isVisible() && coverage->rowCount()==2 && coverage->item(1,1)->text()=="0",
                      "Coverage includes zero-count categories");
                check(!child<QComboBox>(dialog,"identifierSeparator")->isVisible(),"Exact mode hides identifier fields");
                child<QComboBox>(dialog,"sampleMatching")->setCurrentIndex(1);
                auto* separator=child<QComboBox>(dialog,"identifierSeparator");
                auto* field=child<QSpinBox>(dialog,"identifierField");
                separator->setCurrentIndex(0);field->setValue(2);
                check(grid->model()->rowCount()==3 && grid->model()->index(0,0).data().toString()=="A","Whitespace identifier matching");
                separator->setCurrentIndex(1);
                check(grid->model()->rowCount()==3,"Underscore identifier matches shared header fields");
                separator->setCurrentIndex(2);
                child<QLineEdit>(dialog,"customIdentifierSeparator")->setText("::");
                check(grid->model()->rowCount()==3 && grid->model()->index(0,0).data().toString()=="specimen A","Literal multi-character delimiter");
                auto* minimum=child<QCheckBox>(dialog,"minimumPartitionFilter");
                minimum->setChecked(true);
                auto* threshold=child<QSpinBox>(dialog,"minimumPartitions");
                check(threshold->minimum()==1,"Coverage can exclude only empty samples");
                threshold->setValue(2);
                check(grid->model()->index(0,1).data().toString()=="Data" && grid->model()->index(0,1).data(Qt::UserRole).toDouble()==0.75,
                      "Coverage bar encodes actual fraction of known cells");
                for (auto* button:dialog->findChildren<QPushButton*>()) if (button->text()=="Copy table") button->click();
                check(QApplication::clipboard()->text().contains("Data (3/4)"),"Copied coverage includes known-site counts.");

                check(grid->model()->rowCount()==1 && child<QSpinBox>(dialog,"minimumPartitions")->maximum()==2,
                      "Minimum occupancy filters the preview");
                check(child<QLabel>(dialog,"concatenationSummary")->text().contains("14.3% missing"),
                      "Summary counts gaps in the retained samples");
                minimum->setChecked(false);
                field->setValue(3);
                check(!open->isEnabled(),"Missing identifier field prevents concatenation");
                field->setValue(2);
                open->click();
            } catch (const std::exception& error) {
                failure=QString::fromUtf8(error.what());
                dialog->reject();
            }
        });
        child<QAction>(&window,"concatenateAlignments")->trigger();
        if (!failure.isEmpty()) throw std::runtime_error(failure.toStdString());
        MainWindow* result=nullptr;
        until([&] {
            for (auto* top:QApplication::topLevelWidgets())
                if (auto* main=dynamic_cast<MainWindow*>(top);main && main!=&window && main->current_document().columns()==7)
                    result=main;
            return result;
        });
        check(window.current_document().rows().empty(),"Concat leaves the source window intact");
        const auto& document=result->current_document();
        check(document.partitions().size()==2 && document.rows().size()==3 &&
            document.rows()[0].symbols.text()=="AC-TGCT","Opened result has the expected partition and sample data");
        auto* view=dynamic_cast<AlignmentView*>(result->centralWidget());
        check(view,"Result alignment view");
        const auto native=directory.filePath("loci.kleio");
        {
            std::ofstream out(native.toStdString(),std::ios::binary);
            write_session(out,document);
        }
        QTimer::singleShot(0,&window,[&] {
            auto* dialog=dynamic_cast<QDialog*>(QApplication::activeModalWidget());
            try {
                auto* list=child<QListWidget>(dialog,"inputAlignments");
                auto* open=child<QPushButton>(dialog,"openConcatenatedAlignment");
                drop_files(list,{native});
                until([&]{return open->isEnabled();});
                check(list->count()==2 && list->item(0)->text()=="ITS" && list->item(1)->text()=="LSU",
                      "A native file adds its individual partitions");
                list->item(0)->setText("ITS renamed");
                drop_files(list,{its});
                until([&]{return open->isEnabled();});
                check(list->count()==3 && list->item(0)->text()=="ITS renamed",
                      "Native partition labels survive the next batch");
                list->item(2)->setText("LSU");
                check(!open->isEnabled() && child<QLabel>(dialog,"concatenationNotice")->text().contains("Duplicate"),
                      "Duplicate partition names show a blocking error");
            } catch (const std::exception& error) {
                failure=QString::fromUtf8(error.what());
            }
            dialog->reject();
        });
        child<QAction>(&window,"concatenateAlignments")->trigger();
        if (!failure.isEmpty()) throw std::runtime_error(failure.toStdString());

        QTimer::singleShot(0,result,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            try {
                auto* list=child<QListWidget>(dialog,"inputAlignments");
                auto* open=child<QPushButton>(dialog,"openConcatenatedAlignment");
                auto* includeCurrent=child<QCheckBox>(dialog,"includeCurrentAlignment");
                until([&]{return list->count()==2&&open->isEnabled();});
                check(includeCurrent->isChecked()&&list->item(0)->text()=="ITS"&&list->item(1)->text()=="LSU",
                      "Existing session partitions are included by default");
                const auto extra=directory.filePath("extra.fasta");
                fasta(extra,">specimen A\nAAAA\n");
                drop_files(list,{extra});
                until([&]{return list->count()==3&&open->isEnabled();});
                includeCurrent->setChecked(false);
                until([&]{return list->count()==1;});
                check(list->item(0)->text()=="extra"&&!open->isEnabled(),"Disabling the current alignment keeps external inputs");
                includeCurrent->setChecked(true);
                until([&]{return list->count()==3&&open->isEnabled();});
                const auto large=directory.filePath("many.fasta");
                std::string data;
                for(int i=0;i<270;++i)data+=">Read_"+std::to_string(i)+"\nACCT\n";
                fasta(large,data);
                drop_files(list,{large});
                auto* grid=child<QTableView>(dialog,"sampleOccupancy");
                until([&]{return grid->model()->rowCount()>270;});
                check(grid->isSortingEnabled(),"Coverage preview supports column sorting");
                child<QLineEdit>(dialog,"sampleNameFilter")->setText("read_269");
                grid->sortByColumn(1,Qt::DescendingOrder);
                QApplication::processEvents();
                int shown=0;
                for(int r=0;r<grid->model()->rowCount();++r)if(!grid->isRowHidden(r))++shown;
                check(shown==1,"Name filter survives coverage sorting beyond row 250");
            } catch (const std::exception& error) { failure=QString::fromUtf8(error.what()); }
            dialog->reject();
        });
        child<QAction>(result,"concatenateAlignments")->trigger();
        if (!failure.isEmpty()) throw std::runtime_error(failure.toStdString());

        const auto validScheme=directory.filePath("whole.nex");
        const auto invalidScheme=directory.filePath("gapped.txt");
        fasta(validScheme,"#NEXUS\nBEGIN SETS; CHARSET whole=1-7; END;\n");
        fasta(invalidScheme,"DNA, scattered = 1-7\\3\n");
        const auto beforeImport=document.state_id();
        QTimer::singleShot(0,result,[&]{
            auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            try {
                auto* list=child<QListWidget>(dialog,"managedPartitionList");
                auto* button=child<QPushButton>(dialog,"importPartitionFile");
                const auto import=[&](const QString& path){
                    bool chose=false,warned=false,timedOut=false;
                    QElapsedTimer deadline;deadline.start();
                    QTimer driver;
                    driver.setInterval(4);
                    QObject::connect(&driver,&QTimer::timeout,dialog,[&]{
                        auto* active=QApplication::activeModalWidget();
                        if (deadline.elapsed()>4000) {
                            timedOut=true;
                            if (auto* nested=qobject_cast<QDialog*>(active);nested&&nested!=dialog) nested->reject();
                            return;
                        }
                        if (!chose) if (auto* files=qobject_cast<QFileDialog*>(active)) {
                            chose=true;
                            const QFileInfo input(path);
                            files->setDirectory(input.absolutePath());
                            if (auto* name=files->findChild<QLineEdit*>("fileNameEdit")) name->setText(input.fileName());
                            QMetaObject::invokeMethod(files,"accept",Qt::QueuedConnection);
                        }
                        if (auto* warning=qobject_cast<QMessageBox*>(active)) {
                            warned=warning->text().contains("non-adjacent");warning->accept();
                        }
                    });
                    driver.start();button->click();driver.stop();
                    check(chose&&!timedOut,"Partition import should accept the chosen file");
                    return warned;
                };
                check(import(invalidScheme)&&list->count()==2&&document.state_id()==beforeImport,
                      "Discontinuous import warns without changing the existing scheme");
                check(!import(validScheme)&&list->count()==1&&list->item(0)->text().startsWith("whole")&&
                      document.state_id()==beforeImport,"A valid import replaces only the preview");
                auto* buttons=dialog->findChild<QDialogButtonBox*>();
                check(buttons&&buttons->button(QDialogButtonBox::Apply)->isEnabled(),"A valid import enables Apply");
                QString applyError;
                QTimer guard;
                QObject::connect(&guard,&QTimer::timeout,dialog,[&]{
                    if (auto* warning=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                        applyError=warning->text();warning->reject();
                    }
                });
                guard.start(4);buttons->button(QDialogButtonBox::Apply)->click();guard.stop();
                if (!applyError.isEmpty()) throw std::runtime_error(applyError.toStdString());
            } catch (const std::exception& error) { failure=QString::fromUtf8(error.what());dialog->reject(); }
        });
        child<QAction>(result,"managePartitions")->trigger();
        if (!failure.isEmpty()) throw std::runtime_error(failure.toStdString());
        check(document.partitions().size()==1&&document.partitions()[0].name=="whole"&&
              document.sequence(1).symbols.text()=="AC-TGCT","Apply replaces an existing scheme without reordering residues");
        child<QAction>(result,"editUndo")->trigger();
        check(document.state_id()==beforeImport&&document.partitions().size()==2,"Undo restores the original scheme");

        view->set_mode(AlignmentView::Mode::Rewrite);
        const int y=view->ruler_height()+view->row_height()/2;
        const int x=view->name_area_width()+view->cell_width()*3+view->cell_width()/2;
        const auto beforeDrag=document.state_id();
        view->select_fragment({{1},3,2});
        bool warned=false;
        QTimer::singleShot(0,view,[&]{
            if (auto* warning=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                warned=warning->windowTitle()=="Selection crosses partitions";
                warning->accept();
            }
        });
        mouse(view,QEvent::MouseButtonPress,{x,y});
        mouse(view,QEvent::MouseMove,{x+view->cell_width(),y});
        mouse(view,QEvent::MouseButtonRelease,{x+view->cell_width(),y});
        check(warned && document.state_id()==beforeDrag,"Cross-partition drag warns and leaves data untouched");
        view->select_fragment({{1},3,1});
        check(view->caret_partition()==document.partitions().front().id,"The active partition follows the caret");
        mouse(view,QEvent::MouseButtonPress,{x,y});
        mouse(view,QEvent::MouseMove,{x+2*view->cell_width(),y});
        mouse(view,QEvent::MouseButtonRelease,{x+2*view->cell_width(),y});
        check(document.partition_range(document.partitions()[1].id).start==6 && view->fragment()->start==5,
              "Dragging at the boundary grows the clicked partition by the full offset.");
        for (auto* action:result->findChildren<QAction*>()) if (action->text()=="&Undo") {action->trigger();break;}
        check(document.state_id()==beforeDrag && view->fragment()->start==3,"Undo returns to the original fragment and boundary.");

        view->select_ids({1,2});
        check(child<QAction>(result,"mergeSelectedSequences")->isEnabled(),"Partitioned aligned merge is enabled");
        check(!child<QAction>(result,"findOverlapAndMerge")->isEnabled(),"Partitioned overlap merge is disabled");
        if (argc>=3) {
            const auto fixture=QString::fromLocal8Bit(argv[2]);
            QAction *align=nullptr,*alignSelected=nullptr;
            for (auto* action : result->findChildren<QAction*>()) {
                if (action->text()=="Align whole alignment…") align=action;
                if (action->text()=="Align selected sequences…") alignSelected=action;
            }
            check(align&&alignSelected,"Partition MAFFT action");
            QStringList stages;
            QTimer settings;
            settings.setInterval(3);
            QObject::connect(&settings,&QTimer::timeout,&window,[&] {
                auto* dialog=dynamic_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                if (dialog->objectName()=="mafftSettings") {
                    child<QLineEdit>(dialog,"mafftLauncher")->setText(fixture);
                } else if (dialog->objectName()=="partitionScopeDialog") {
                    child<QListWidget>(dialog,"partitionScopeList")->item(1)->setCheckState(Qt::Unchecked);
                } else return;
                stages<<dialog->objectName();
                dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            });
            const auto before=result->current_document().sequence(1).symbols.text();
            settings.start();
            align->trigger();
            settings.stop();
            check(stages==QStringList{"partitionScopeDialog","mafftSettings"},"MAFFT partition scope precedes settings");
            MainWindow* realigned=nullptr;
            until([&] {
                for (auto* top:QApplication::topLevelWidgets())
                    if (auto* main=dynamic_cast<MainWindow*>(top);main && main!=result &&
                        main->windowTitle().startsWith("MAFFT")) realigned=main;
                return realigned;
            });
            const auto& alignment=realigned->current_document();
            check(alignment.partitions().size()==2 && alignment.rows().size()==3 &&
                alignment.sequence(1).symbols.text()=="ACT~GCT" &&
                alignment.sequence(3).symbols.text().starts_with("~~~~") &&
                result->current_document().sequence(1).symbols.text()==before,
                "MAFFT realigned only the checked block and preserved missing segments and source");
            stages.clear();
            settings.start();
            alignSelected->trigger();
            settings.stop();
            check(stages==QStringList{"partitionScopeDialog","mafftSettings"},"Selected MAFFT takes scope before settings");
            MainWindow* selectedResult=nullptr;
            until([&] {
                for (auto* top:QApplication::topLevelWidgets())
                    if (auto* main=dynamic_cast<MainWindow*>(top);main && main!=result && main!=realigned &&
                        main->windowTitle().startsWith("MAFFT")) selectedResult=main;
                return selectedResult;
            });
            const auto& selectedAlignment=selectedResult->current_document();
            check(selectedAlignment.partitions().size()==1 && selectedAlignment.partitions().front().name=="ITS" &&
                  selectedAlignment.rows().size()==2 && document.state_id()==beforeDrag,
                  "Selected MAFFT preserves only requested samples and partitions, leaving source unchanged");

        }
        Document traced;
        auto original=std::make_shared<Chromatogram>();
        original->calls="ACT";
        original->peaks={12,20,28};
        for (auto& channel:original->channels) channel.assign(40,0);
        auto link=std::make_shared<TraceLink>();
        link->original=original;
        link->originalCalls={0,1,2};
        traced.load({{"First","ACT",RowKind::Nucleotide,link},
                     {"Second","ACT",RowKind::Nucleotide,link},{"Untraced","ACT"}});
        const auto traceFile=directory.filePath("unpartitioned.kleio");
        {
            std::ofstream out(traceFile.toStdString(),std::ios::binary);
            write_session(out,traced);
        }
        window.open_path(traceFile);
        until([&]{return window.current_document().rows().size()==3;});
        auto* traceView=dynamic_cast<AlignmentView*>(window.centralWidget());
        auto* canvas=dynamic_cast<TraceCanvas*>(window.findChild<QWidget*>("traceCanvas"));
        check(traceView&&canvas,"Unpartitioned alignment and trace panel");
        traceView->set_mode(AlignmentView::Mode::Rewrite);
        const auto rowAt=[&](int row){return traceView->ruler_height()+row*traceView->row_height()+traceView->row_height()/2;};
        const int col=traceView->name_area_width()+traceView->cell_width()/2;
        click(traceView,{col,rowAt(1)});
        check(canvas->sequence_id()==2,"Selecting a residue follows its chromatogram");
        click(traceView,{20,rowAt(0)});
        check(canvas->sequence_id()==1,"Clicking a name previews that trace");
        click(traceView,{col,rowAt(1)});
        check(canvas->sequence_id()==2,"Clicking the same residue restores trace following after a name preview");
        click(traceView,{col,rowAt(2)});
        check(canvas->sequence_id()==0,"Clicking an untraced residue clears the earlier trace");

        std::cout<<"Concatenation, partition edits, MAFFT scopes and mouse trace following verified.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
