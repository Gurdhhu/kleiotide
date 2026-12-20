#include "test_preferences.hpp"
#include "gui/blast_dialog.hpp"
#include "gui/trace_link_dialog.hpp"
#include "gui/blast_data.hpp"
#include "core/abif.hpp"
#include "core/trace_linking.hpp"
#include "../tests/abif_fixture.hpp"
#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QPlainTextEdit>
#include "gui/app_settings.hpp"
#include <QDialog>
#include <QFile>
#include <QFileInfo>
#include <QAbstractItemView>
#include <QDir>
#include <QFileDialog>
#include <QLabel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTableView>
#include <QTableWidget>
#include <QTabWidget>
#include <QToolButton>
#include <QTimer>
#include <QUrlQuery>
#include <QJsonArray>
#include <QJsonDocument>
#include <QElapsedTimer>
#include <sstream>
#include <iostream>
#include <stdexcept>
using namespace kleiotide;
namespace {void need(bool b,const char* m){if(!b)throw std::runtime_error(m);}
template<class T>T* child(QObject& p,const char* id){auto* w=p.findChild<T*>(id);need(w,id);return w;}
QByteArray response(){return R"({"BlastOutput2":[{"report":{"results":{"search":{"query_title":"q1","query_len":24,"hits":[{"description":[{"accession":"TEST.1","title":"Test sequence","sciname":"Test species"}],"hsps":[{"bit_score":99,"evalue":1e-15,"identity":24,"align_len":24,"query_from":1,"query_to":24,"hit_from":1,"hit_to":24,"gaps":0}]}]}}}}]})";}
}
int main(int argc,char** argv){QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);QApplication app(argc,argv);try{TestPreferences prefs;QTemporaryDir temp;auto source=std::make_shared<Document>();source->load({{"query A","ACGTTGCACTAGATCGACCTTGGA"},{"query B","ACGTTGCACTAGATCGACCTTGGA"}});const auto before=source->state_id();QString ab1Path;bool expectSingle=false,sawSingle=false;QTimer modal;modal.setInterval(2);QObject::connect(&modal,&QTimer::timeout,[&]{if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget()))if(auto* yes=box->button(QMessageBox::Yes))yes->click();else box->accept();else if(auto* file=qobject_cast<QFileDialog*>(QApplication::activeModalWidget());file&&!ab1Path.isEmpty()){if(expectSingle){need(file->fileMode()==QFileDialog::ExistingFile,"Per-row AB1 picker accepts one file only");sawSingle=true;}file->selectFile(ab1Path);QMetaObject::invokeMethod(file,"accept",Qt::QueuedConnection);}});modal.start();
 // Real loopback HTTP transport; no request leaves the machine.
 QTcpServer server;need(server.listen(QHostAddress::LocalHost),"Fixture listen");QString fixtureMode;int submitted=0,polls=0,records=0;bool forbiddenName=false;QString failure;QByteArray postBody,recordBody;int expectedSubmissions=1,expectedPolls=2;
 QObject::connect(&server,&QTcpServer::newConnection,[&]{while(auto* socket=server.nextPendingConnection()){auto input=std::make_shared<QByteArray>();QObject::connect(socket,&QTcpSocket::readyRead,[&,socket,input]{*input+=socket->readAll();const int end=input->indexOf("\r\n\r\n");if(end<0)return;const auto header=input->left(end);int length=0;for(const auto& line:header.split('\n'))if(line.toLower().startsWith("content-length:"))length=line.mid(15).trimmed().toInt();if(input->size()<end+4+length)return;const auto first=header.split('\n').first();const auto body=input->mid(end+4,length);QByteArray output;
 if(first.contains("/records")){recordBody=body;++records;output="<GBSet><GBSeq><GBSeq_accession-version>TEST.1</GBSeq_accession-version><GBSeq_organism>Verified species</GBSeq_organism><GBSeq_taxonomy>Eukaryota</GBSeq_taxonomy></GBSeq></GBSet>";}
 else if(first.startsWith("POST")){++submitted;postBody=body;forbiddenName=body.contains("query%20A")||body.contains("query+A");output=fixtureMode=="no-rid" ? QByteArray("<!DOCTYPE html><html><!--\nQBlastInfoBegin\n    RID = \n    RTOE = 0\nQBlastInfoEnd\n-->"+QByteArray(4096,'x')+"</html>") : QByteArray("RID = TEST-RID\nRTOE = 0\n");}
 else{++polls;if(fixtureMode=="failed")output="Status \t= FAILED\n<!DOCTYPE html><html>"+QByteArray(4096,'x')+"</html>";else if(fixtureMode=="waiting")output="Status = WAITING";else output=polls==1?QByteArray("Status   =   WAITING\r\n"):response();}
 socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nConnection: close\r\nContent-Length: "+QByteArray::number(output.size())+"\r\n\r\n"+output);socket->disconnectFromHost();QObject::connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);});}});
 BlastServices services;services.search=QUrl(QString("http://127.0.0.1:%1/search").arg(server.serverPort()));services.records=QUrl(QString("http://127.0.0.1:%1/records").arg(server.serverPort()));services.contactMs=1;services.pollMs=1;services.jobDirectory=temp.filePath("jobs");int stage=0;QElapsedTimer deadline;deadline.start();QTimer drive;drive.setInterval(2);
 QObject::connect(&drive,&QTimer::timeout,[&]{try{if(deadline.elapsed()>=10000){auto* active=qobject_cast<QDialog*>(QApplication::activeModalWidget());QString statusText=active&&active->findChild<QLabel*>("blastStatus")?active->findChild<QLabel*>("blastStatus")->text():"no dialog";throw std::runtime_error(QString("BLAST workflow timeout: submit=%1 polls=%2 records=%3 stage=%4 status=%5").arg(submitted).arg(polls).arg(records).arg(stage).arg(statusText).toStdString());}if(auto* box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){if(auto* yes=box->button(QMessageBox::Yes))yes->click();else box->accept();return;}auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d||d->objectName()!="blastDialog")return;need(!child<QLabel>(*d,"blastStatus")->text().contains("batch 2/1",Qt::CaseInsensitive),"Batch display remains in range");
 if(stage==0){stage=1;
    auto* advanced=child<QToolButton>(*d,"blastAdvanced");
    need(!advanced->isChecked()&&!child<QWidget>(*d,"blastWord")->isVisible(),"Scoring starts collapsed");
    advanced->click();
    need(child<QWidget>(*d,"blastWord")->isVisible(),"Advanced reveals scoring");
    advanced->click();
    need(!child<QComboBox>(*d,"blastDatabase")->isEditable(),"Database choice is not editable");child<QLineEdit>(*d,"blastEmail")->setText("fixture@example.org");child<QPushButton>(*d,"blastStart")->click();}
 else if(stage==1&&records&&child<QPushButton>(*d,"blastStart")->isEnabled()){auto* table=child<QTableView>(*d,"blastResults");need(table->model()->headerData(7,Qt::Horizontal)=="Graphic summary" &&
    table->model()->index(0,7).data(Qt::ToolTipRole).toString().contains("24 positions"),
    "Graphic summary precedes query cover");
    need(table->model()->rowCount()==2,"Duplicate results expanded to both names");need(table->model()->index(0,5).data().toString()=="Verified species","HTTP metadata enriched");need(submitted==expectedSubmissions&&polls==expectedPolls&&!forbiddenName,"One deduplicated submission, waiting poll and synthetic names");if(argc>1)d->grab().save(QString::fromLocal8Bit(argv[1])+"/blast.png");stage=2;d->reject();drive.stop();}
 }catch(const std::exception& e){failure=e.what();drive.stop();if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget())){d->reject();QTimer::singleShot(10,d,&QDialog::reject);}}});drive.start();blast_dialog(source,{1,2},false,nullptr,services);need(failure.isEmpty(),qPrintable(failure));need(stage==2&&source->state_id()==before,"Read-only HTTP search completes");
 // Cancel after an RID, then resume that RID without another POST.
 services.pollMs=100;stage=0;deadline.restart();const int beforeSubmit=submitted;QString savedJob;QTimer stopJob;stopJob.setInterval(2);QObject::connect(&stopJob,&QTimer::timeout,[&]{try{need(deadline.elapsed()<10000,"Cancel workflow timeout");auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d||d->objectName()!="blastDialog")return;if(stage==0){stage=1;child<QLineEdit>(*d,"blastEmail")->setText("fixture@example.org");child<QPushButton>(*d,"blastStart")->click();}else if(stage==1&&child<QLabel>(*d,"blastStatus")->text().contains("RID TEST-RID")){d->findChild<QTabWidget*>()->setCurrentIndex(2);
    child<QPushButton>(*d,"blastStopMonitoring")->click();
    need(child<QPushButton>(*d,"blastStart")->isEnabled(),"Stop monitoring restores controls");for(const auto& name:QDir(services.jobDirectory).entryList({"*.json"},QDir::Files)){QFile f(QDir(services.jobDirectory).filePath(name));if(f.open(QIODevice::ReadOnly)&&QJsonDocument::fromJson(f.readAll()).object()["rid"]=="TEST-RID")savedJob=f.fileName();}need(!savedJob.isEmpty(),"Cancelled RID persisted");stage=2;stopJob.stop();d->reject();}}catch(const std::exception& e){failure=e.what();stopJob.stop();if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();}});stopJob.start();blast_dialog(source,{1,2},false,nullptr,services);need(stage==2&&submitted==beforeSubmit+1&&failure.isEmpty(),qPrintable(failure.isEmpty()?"Cancel RID":failure));
 ab1Path=savedJob;stage=0;deadline.restart();QTimer resumeJob;resumeJob.setInterval(2);QObject::connect(&resumeJob,&QTimer::timeout,[&]{try{need(deadline.elapsed()<10000,"Resume workflow timeout");auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d||d->objectName()!="blastDialog")return;if(stage==0){stage=1;child<QPushButton>(*d,"blastOpenJob")->click();}else if(stage==1&&child<QPushButton>(*d,"blastStart")->isEnabled()&&child<QTableView>(*d,"blastResults")->model()->rowCount()==2){need(submitted==beforeSubmit+1,"Resume reuses RID without POST");stage=2;resumeJob.stop();d->reject();}}catch(const std::exception& e){failure=e.what();resumeJob.stop();if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();}});resumeJob.start();blast_dialog(source,{1,2},false,nullptr,services);ab1Path.clear();need(stage==2&&failure.isEmpty(),qPrintable(failure.isEmpty()?"Resume result":failure));
 // Simulate two saved, unfinished jobs and resume their RIDs from the list.
 const int pollsBeforeQueue=polls;
 for(int n=1;n<=2;++n){
    QFile original(savedJob);
    need(original.open(QIODevice::ReadOnly),"Read history fixture");
    auto job=QJsonDocument::fromJson(original.readAll()).object();
    job["rid"]=QString("QUEUE-%1").arg(n);
    job["batch"]=0;
    job["completed"]=QJsonArray{};
    job.remove("batchCount");
    job.remove("finishedAt");
    QFile other(QDir(services.jobDirectory).filePath(QString(32,QChar('a'+n))+".json"));
    need(other.open(QIODevice::WriteOnly),"Write paused job fixture");
    other.write(QJsonDocument(job).toJson());
 }
 QTimer queue;
 deadline.restart();
 stage=0;
 queue.setInterval(5);
 QObject::connect(&queue,&QTimer::timeout,[&]{
    auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if(!d||d->objectName()!="blastDialog")return;
    try{
       need(deadline.elapsed()<10000,"History queue timeout");
       if(stage==0){
          stage=1;
          d->findChild<QTabWidget*>()->setCurrentIndex(2);
          auto* history=child<QTableWidget>(*d,"blastHistory");
          need(history->rowCount()==4,"Recent searches include old and new formats");
          for(int row=0;row<history->rowCount();++row)
             if(history->item(row,7)->text().startsWith("QUEUE-"))
                history->selectionModel()->select(history->model()->index(row,0),
                     QItemSelectionModel::Select|QItemSelectionModel::Rows);
          auto* button=child<QPushButton>(*d,"blastResume");
          need(button->isEnabled(),"Two pending jobs can resume together");
          button->click();
       }else if(polls>=pollsBeforeQueue+2 && child<QPushButton>(*d,"blastStart")->isEnabled()){
          need(submitted==beforeSubmit+1,"Queued RIDs reuse existing submissions");
          stage=2;
          queue.stop();
          d->reject();
       }
    }catch(const std::exception& e){failure=e.what();queue.stop();d->reject();}
 });
 queue.start();
 blast_dialog(source,{1,2},false,nullptr,services);
 need(stage==2 && failure.isEmpty(),qPrintable(failure));
 // A new dialog retrieves the completed search with no new HTTP requests, then clears only managed jobs.
 const auto kept=QDir(services.jobDirectory).filePath("manual-copy.json");
 need(QFile::copy(savedJob,kept),"Make a separate exported copy");
 const int previousPolls=polls,previousRecords=records;
 bool retrieved=false;
 QTimer::singleShot(0,[&]{
    auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
    try {
        auto* tabs=d->findChild<QTabWidget*>();
        tabs->setCurrentIndex(2);
        auto* history=child<QTableWidget>(*d,"blastHistory");
        need(history->rowCount()==4,"Recent searches persist across sessions");
        history->selectRow(0);
        need(child<QPlainTextEdit>(*d,"blastJobDetails")->toPlainText().contains("query A"),"Saved query names");
        auto* retrieve=child<QPushButton>(*d,"blastRetrieve");
        need(retrieve->isEnabled(),"Completed job can be retrieved");
        QMetaObject::invokeMethod(history,"itemDoubleClicked",Qt::DirectConnection,
                                  Q_ARG(QTableWidgetItem*,history->item(0,1)));
        need(tabs->currentIndex()==1 && child<QTableView>(*d,"blastResults")->model()->rowCount()==2 &&
             polls==previousPolls && records==previousRecords && submitted==beforeSubmit+1,
             "Retrieve completed results without a request");
        tabs->setCurrentIndex(2);
        need(history->isSortingEnabled(),"History supports sorting");
        history->setFocus();
        QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
        QApplication::sendEvent(history,&enter);
        need(tabs->currentIndex()==1 && polls==previousPolls,"Enter retrieves the selected saved job offline");
        tabs->setCurrentIndex(2);
        history->sortItems(7,Qt::AscendingOrder);
        history->selectRow(1);
        const auto removed=history->item(1,0)->data(Qt::UserRole).toString();
        history->sortItems(4,Qt::DescendingOrder);
        child<QPushButton>(*d,"blastDeleteJob")->click();
        need(history->rowCount()==3 && !QFile::exists(removed) && QFile::exists(kept),
             "Remove only the selected automatic job after sorting");
        child<QPushButton>(*d,"blastClearHistory")->click();
        need(!history->rowCount() && QFile::exists(kept) && !QFile::exists(savedJob),"Only automatic jobs removed");
        retrieved=true;
    } catch(const std::exception& e){failure=e.what();}
    d->reject();
 });
 blast_dialog(source,{1,2},false,nullptr,services);
 need(retrieved&&failure.isEmpty(),qPrintable(failure));
 // Warnings are visible on Search options; missing contact must never send.
 stage=0;deadline.restart();QTimer missing;missing.setInterval(2);const int beforeMissing=submitted;
 QObject::connect(&missing,&QTimer::timeout,[&]{try{need(deadline.elapsed()<10000,"Missing email workflow timeout");auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d||d->objectName()!="blastDialog")return;if(stage==0){stage=1;need(child<QLineEdit>(*d,"blastEmail")->text()=="fixture@example.org","Next search recalls the submitted contact");child<QLineEdit>(*d,"blastEmail")->clear();need(child<QLineEdit>(*d,"blastEmail")->placeholderText().contains("Settings"),"Email placeholder directs to Settings");child<QPushButton>(*d,"blastStart")->click();}else{need(submitted==beforeMissing&&child<QPushButton>(*d,"blastStart")->isEnabled(),"Invalid email never submits");stage=2;missing.stop();d->reject();}}catch(const std::exception& e){failure=e.what();missing.stop();if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();}});missing.start();blast_dialog(source,{1,2},false,nullptr,services);need(stage==2&&failure.isEmpty(),qPrintable(failure));
 // Definitive server failure, indefinite WAITING and silent external clients stop
 // visibly, retaining the saved RID/results rather than looping without a report.
 auto stopped=[&](const QString& mode,bool client){fixtureMode=mode;services.testTimeoutMs=1000;services.pollMs=20;stage=0;deadline.restart();QTimer check;check.setInterval(5);QObject::connect(&check,&QTimer::timeout,[&]{try{need(deadline.elapsed()<10000,"Stopped job workflow timeout");auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d||d->objectName()!="blastDialog")return;if(stage==0){stage=1;child<QLineEdit>(*d,"blastEmail")->setText("fixture@example.org");child<QPushButton>(*d,"blastStart")->click();}else if(stage==1&&child<QPushButton>(*d,"blastStart")->isEnabled()){const auto text=child<QLabel>(*d,"blastStatus")->text();need(text.contains(mode=="no-rid"?"did not return a request ID":mode=="failed"?"failed or expired":"Monitoring time limit"),qPrintable(text));need(text.size()<420&&!text.contains("<html>"),"Failure stays compact and omits HTML");need(!child<QPlainTextEdit>(*d,"blastDiagnostics")->toPlainText().isEmpty(),"Stopped jobs retain diagnostics");if(!client)need(child<QPushButton>(*d,"blastOpenRid")->isEnabled()==(mode!="no-rid"),"Only a genuine RID is available after failure or timeout");stage=2;check.stop();d->reject();}}catch(const std::exception& e){failure=e.what();check.stop();if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();}});check.start();blast_dialog(source,{1,2},false,nullptr,services);need(stage==2&&failure.isEmpty(),qPrintable(failure));fixtureMode.clear();services.testTimeoutMs=0;};
 const auto pollsBeforeMissingRid=polls;
 stopped("no-rid",false);
 need(polls==pollsBeforeMissingRid,"A blank RID cannot trigger a follow-up poll");
 stopped("failed",false);stopped("waiting",false);
 // A real two-second polling interval visibly counts down while preserving RID.
 fixtureMode="waiting";services.pollMs=2200;stage=0;deadline.restart();QString firstCountdown;QTimer countdown;countdown.setInterval(10);QObject::connect(&countdown,&QTimer::timeout,[&]{try{need(deadline.elapsed()<10000,"Countdown workflow timeout");auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d||d->objectName()!="blastDialog")return;if(stage==0){stage=1;child<QLineEdit>(*d,"blastEmail")->setText("fixture@example.org");child<QPushButton>(*d,"blastStart")->click();}else if(stage==1){const auto text=child<QLabel>(*d,"blastStatus")->text();if(text.contains("RID TEST-RID")&&text.contains("Next contact in")){if(firstCountdown.isEmpty())firstCountdown=text;else if(text!=firstCountdown&&text.contains("elapsed 0 min 1 s")){need(child<QPushButton>(*d,"blastOpenRid")->isEnabled(),"Live RID action");child<QPushButton>(*d,"blastCancel")->click();stage=2;countdown.stop();d->reject();}}}}catch(const std::exception& e){failure=e.what();countdown.stop();if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();}});countdown.start();blast_dialog(source,{1,2},false,nullptr,services);need(stage==2&&failure.isEmpty(),qPrintable(failure));fixtureMode.clear();services.pollMs=1;
 // Saved BLAST preferences seed new dialogs and per-job drafts leave them alone.
 auto settings=AppSettings::instance().values();auto customized=settings;customized.blastEmail="default@example.org";customized.blastNucleotideDatabase="refseq_rna";customized.blastMaxHits=17;customized.blastnLauncher="configured-blastn";need(AppSettings::instance().apply(customized),"Save BLAST defaults");stage=0;QTimer defaults;defaults.setInterval(2);QObject::connect(&defaults,&QTimer::timeout,[&]{try{auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d||d->objectName()!="blastDialog")return;need(child<QLineEdit>(*d,"blastEmail")->text()=="default@example.org"&&child<QComboBox>(*d,"blastDatabase")->currentText()=="refseq_rna"&&!d->findChild<QLineEdit*>("blastLauncher")&&!d->findChild<QCheckBox*>("blastUseToolkit"),"Remote defaults and removal of toolkit controls");child<QLineEdit>(*d,"blastEmail")->setText("per-job@example.org");stage=1;defaults.stop();d->reject();}catch(const std::exception& e){failure=e.what();defaults.stop();if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();}});defaults.start();blast_dialog(source,{1,2},false,nullptr,services);need(stage==1&&failure.isEmpty()&&AppSettings::instance().values()==customized,"Per-job options do not change global defaults");need(AppSettings::instance().apply(settings),"Restore isolated defaults");
 // Trace file assignment, asynchronous preview and one Undo.
 const std::string calls="ACGTTGCACTAGATCGACCTTGGA";const auto ab1=temp.filePath("query A_"+QString(120,'b')+".ab1");ab1Path=ab1;{QFile f(ab1);need(f.open(QIODevice::WriteOnly),"AB1 fixture");f.write(QByteArray::fromStdString(test::synthetic_abif(calls)));}stage=0;deadline.restart();QTimer traces;traces.setInterval(2);QObject::connect(&traces,&QTimer::timeout,[&]{try{need(deadline.elapsed()<10000,"Trace workflow timeout");if(auto* file=qobject_cast<QFileDialog*>(QApplication::activeModalWidget())){file->selectFile(ab1);QMetaObject::invokeMethod(file,"accept",Qt::QueuedConnection);return;}auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d||d->objectName()!="traceLinkDialog")return;
 if(stage==0){stage=1;child<QPushButton>(*d,"traceLinkAdd")->click();}
 else if(stage==1&&child<QPushButton>(*d,"traceLinkApply")->isEnabled()){auto* table=child<QTableView>(*d,"traceAssignments");need(table->model()->index(0,1).data().toString()==QFileInfo(ab1).fileName(),"Exact filename suggestion");need(table->model()->index(1,2).data().toString()=="Not attempted"&&table->model()->index(1,4).data().toString().contains("manually"),"Unassigned rows show no mapping attempted and advice");need(table->model()->index(0,4).data().toString()=="File name match","Assignment reason");QMetaObject::invokeMethod(table,"clicked",Qt::DirectConnection,Q_ARG(QModelIndex,table->model()->index(0,1)));auto* combo=table->findChild<QComboBox*>();need(combo&&combo->isVisible()&&combo->itemText(1)==QFileInfo(ab1).fileName()&&combo->itemData(1,Qt::ToolTipRole).toString()==QFileInfo(ab1).absoluteFilePath(),"Single-click opens filename-first dropdown with full-path tooltip");need(combo->view()->minimumWidth()>table->columnWidth(1),"Long filename popup can exceed column width");combo->hidePopup();QMetaObject::invokeMethod(combo,"activated",Qt::DirectConnection,Q_ARG(int,combo->currentIndex()));table->model()->setData(table->model()->index(1,1),0,Qt::EditRole);need(table->model()->index(1,4).data().toString()=="Manual assignment","Manual reason");stage=2;}
 else if(stage==2&&child<QPushButton>(*d,"traceLinkApply")->isEnabled()){auto* table=child<QTableView>(*d,"traceAssignments");need(table->model()->index(0,2).data().toString()=="Forward"&&table->model()->index(1,3).data().toString().startsWith("Perfect (overlap "),"Trace orientation/quality preview");if(argc>1)d->grab().save(QString::fromLocal8Bit(argv[1])+"/trace_link.png");stage=3;traces.stop();child<QPushButton>(*d,"traceLinkApply")->click();}
 }catch(const std::exception& e){failure=e.what();traces.stop();if(auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget()))d->reject();}});traces.start();need(link_trace_dialog(source,{1,2},nullptr)&&stage==3&&failure.isEmpty(),qPrintable(failure.isEmpty()?"Trace apply":failure));need(source->sequence(1).trace->original==source->sequence(2).trace->original,"Many-to-one original evidence");source->undo();need(source->state_id()==before&&!source->sequence(1).trace&&!source->sequence(2).trace,"One Undo restores both rows");
 // Per-row Add must use a single-file picker and assign only that row.
 expectSingle=true;
 stage=0;
 deadline.restart();
 QTimer single;
 single.setInterval(5);
 QObject::connect(&single,&QTimer::timeout,[&]{
    auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
    if(!d||d->objectName()!="traceLinkDialog")return;
    try {
       need(deadline.elapsed()<10000,"Single AB1 workflow timeout");
       auto* table=child<QTableView>(*d,"traceAssignments");
       if(stage==0){
          stage=1;
          need(child<QPushButton>(*d,"traceLinkAdd")->text().startsWith("Batch add"),"First batch step is prominent");
          table->sortByColumn(0,Qt::DescendingOrder);
          need(table->model()->index(0,0).data().toString()=="query B","Assignments sort by sequence name");
          QMetaObject::invokeMethod(table,"clicked",Qt::DirectConnection,Q_ARG(QModelIndex,table->model()->index(0,5)));
       }else if(stage==1&&child<QPushButton>(*d,"traceLinkApply")->isEnabled()){
          need(sawSingle,"Single-file dialog inspected");
          need(table->model()->index(0,0).data().toString()=="query B" &&
               table->model()->index(0,4).data().toString().startsWith("Manual assignment") &&
               table->model()->index(1,1).data().toString().contains("Unassigned"),
               "Per-row import assigns only the selected source row in a sorted view");
          stage=2;
          single.stop();
          d->reject();
       }
    }catch(const std::exception& e){failure=e.what();single.stop();d->reject();}
 });
 single.start();
 link_trace_dialog(source,{1,2},nullptr);
 need(stage==2&&failure.isEmpty(),qPrintable(failure));
 expectSingle=false;
 std::cout<<"PASS loopback BLAST nucleotide submission, whitespace WAITING/poll/metadata, numbering/dedup/read-only source; stop monitoring, multi-job resume, offline retrieval, automatic history cleanup, missing-email warning, failed RID, pending monitoring limits, live countdown, saved defaults; filename-first one-click trace dropdown, reasons/unattempted state, shared assignment, async mapping, Apply/history and per-row single-file selection\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
