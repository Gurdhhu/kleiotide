#include "test_preferences.hpp"
#include "gui/app_settings.hpp"
#include "gui/main_window.hpp"
#include "gui/alignment_view.hpp"
#include "gui/mafft_dialog.hpp"
#include "gui/recovery.hpp"
#include "core/session.hpp"
#include <QAction>
#include <QApplication>
#include <QAbstractItemView>
#include <QColorDialog>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLayout>
#include <QMenu>
#include <QMessageBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <stdexcept>
namespace kleiotide {
struct RecoveryCheck { static void checkpoint(MainWindow& window) { window.write_recovery(true); } };
}
using namespace kleiotide;
namespace {
void need(bool ok,const char* m){if(!ok)throw std::runtime_error(m);}
template<class F>void wait(F f){QElapsedTimer t;t.start();while(!f()&&t.elapsed()<20000){QApplication::processEvents();QThread::msleep(1);}need(f(),"Async timeout");QApplication::processEvents();}
QAction* action(MainWindow& w,const char* id){auto* a=w.findChild<QAction*>(id);if(!a)for(auto* candidate:w.findChildren<QAction*>())if(candidate->text()==QString::fromUtf8(id)){a=candidate;break;}need(a,"Action exists");return a;}
AlignmentView* view(MainWindow& w){auto* v=dynamic_cast<AlignmentView*>(w.centralWidget());need(v,"Alignment view exists");return v;}
template<class F>void settings(MainWindow& w,F inspect){QString error;QTimer::singleShot(0,[&]{auto* d=dynamic_cast<QDialog*>(QApplication::activeModalWidget());try{need(d&&d->objectName()=="appSettings","Settings dialog");inspect(d);}catch(const std::exception& e){error=e.what();if(d)d->reject();}});action(w,"appSettingsAction")->trigger();if(!error.isEmpty())throw std::runtime_error(error.toStdString());}
void overwrite(MainWindow& w){auto& v=*view(w);v.select_fragment({{w.current_document().rows()[0].id},0,1});QKeyEvent key(QEvent::KeyPress,Qt::Key_T,Qt::NoModifier,"T");QApplication::sendEvent(&v,&key);QApplication::processEvents();}
void close_dirty(MainWindow* w){QTimer::singleShot(0,[]{if(auto* d=dynamic_cast<QMessageBox*>(QApplication::activeModalWidget()))d->done(QMessageBox::Discard);});w->close();QApplication::processEvents();}
MainWindow* recover(MainWindow& owner,bool copy){std::vector<MainWindow*> previous;for(auto* widget:QApplication::topLevelWidgets())if(auto* w=dynamic_cast<MainWindow*>(widget))previous.push_back(w);QString error;QTimer::singleShot(0,[&]{auto* d=dynamic_cast<QDialog*>(QApplication::activeModalWidget());try{need(d&&d->objectName()=="recoveryChooser","Recovery chooser");auto* b=d->findChild<QPushButton*>(copy?"openRecoveryCopy":"recoverSelected");need(b,"Recovery button");b->click();}catch(const std::exception& e){error=e.what();if(d)d->reject();}});owner.offer_recovery();if(!error.isEmpty())throw std::runtime_error(error.toStdString());MainWindow* result=nullptr;for(auto* widget:QApplication::topLevelWidgets())if(auto* w=dynamic_cast<MainWindow*>(widget);w&&std::find(previous.begin(),previous.end(),w)==previous.end())result=w;need(result,"Recovery opens separate window");wait([&]{return view(*result)->isEnabled();});return result;}
}
int main(int argc,char** argv){QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);QApplication app(argc,argv);QStandardPaths::setTestModeEnabled(true);app.setApplicationName("Kleiotide-settings-test-"+QUuid::createUuid().toString(QUuid::WithoutBraces));try{kleiotide::TestPreferences testPreferences;
    QTemporaryDir temp;need(temp.isValid(),"Test directory");QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
    auto& service=AppSettings::instance();service.reload();auto defaults=AppPreferences::defaults();defaults.recoveryEnabled=false;if(argc>2)defaults.mafftLauncher=QString::fromLocal8Bit(argv[2]);need(service.apply(defaults),"Initial defaults");
    const auto fasta=temp.filePath("fresh.fasta");{QFile file(fasta);need(file.open(QIODevice::WriteOnly),"Write FASTA");file.write(">one\nAAACCCGGGTAA\n>two\nAAACCCGGGTAA\n");}
    auto existing=std::make_unique<MainWindow>();existing->show();existing->open_path(fasta);wait([&]{return view(*existing)->isEnabled();});overwrite(*existing);
    const auto state=existing->current_document().state_id();
    const auto text=existing->current_document().rows()[0].symbols.text();
    need(existing->windowTitle().contains("*"),"Edited source is unsaved");
    const auto dark=[](MainWindow& window){return view(window)->palette().color(QPalette::Base).lightness()<128;};
    settings(*existing,[&](QDialog* dialog){
        RecoveryCheck::checkpoint(*existing);
        need(view(*existing)->isEnabled(),"Modal dialogs defer checkpointing");
        auto* preview=dialog->findChild<QLabel*>("settingsPreview");
        const auto lightPreview=preview->pixmap().toImage().pixelColor(0,0);
        dialog->findChild<QCheckBox*>("settingsDarkMode")->setChecked(true);
        need(lightPreview.lightness()>128&&preview->pixmap().toImage().pixelColor(0,0).lightness()<128,
             "Draft theme changes the font preview");
        dialog->findChild<QSpinBox*>("settingsFontSize")->setValue(14);
        dialog->findChild<QComboBox*>("settingsPalette")->setCurrentIndex(int(ResiduePalette::Chromas));
        auto* code=dialog->findChild<QComboBox*>("settingsCode");
        code->setCurrentIndex(code->findData(2));
        dialog->findChild<QComboBox*>("settingsViewMode")->setCurrentIndex(1);
        dialog->findChild<QComboBox*>("settingsEditMode")->setCurrentIndex(1);
        dialog->findChild<QSpinBox*>("settingsBulkMiB")->setValue(32);
        dialog->findChild<QSpinBox*>("settingsOverviewMiB")->setValue(1);
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
        dialog->reject();
    });
    need(service.values().darkMode&&service.values().font.pointSize()==14&&service.values().code==2,
         "Apply saves the default appearance and code");
    need(!dark(*existing)&&view(*existing)->font().pointSize()==11&&
          view(*existing)->residue_palette()==ResiduePalette::Classic&&
          existing->current_document().translation_settings().code==1&&
          existing->current_document().state_id()==state&&existing->current_document().rows()[0].symbols.text()==text,
         "Defaults never change an existing document");
    need(existing->current_document().bulk_edit_memory_limit()==32*1024*1024,"Operational limit updates existing window");
    MainWindow fresh;fresh.show();
    need(dark(fresh)&&fresh.current_document().translation_settings().code==2&&!fresh.current_document().can_undo()&&
         !fresh.windowTitle().contains("*"),"New blank document uses clean defaults");
    fresh.open_path(fasta);wait([&]{return view(fresh)->isEnabled();});
    need(dark(fresh)&&view(fresh)->font().pointSize()==14&&view(fresh)->residue_palette()==ResiduePalette::Chromas&&
         view(fresh)->mode()==AlignmentView::Mode::View&&fresh.current_document().translation_settings().code==2,
         "Fresh import uses global appearance, mode and code");
    const auto darkWidget=[](const QWidget& widget){return widget.palette().color(QPalette::Base).lightness()<128;};
    settings(fresh,[&](QDialog* dialog){
        need(darkWidget(*dialog),"Settings inherits its dark session palette");
        auto* options=dialog->findChild<QComboBox*>("settingsPalette");
        options->showPopup();
        auto* popup=options->view()->window();
        const bool darkPopup=popup&&popup->isVisible()&&darkWidget(*popup);
        options->hidePopup();
        need(darkPopup,"Settings drop-down inherits the session palette");

        auto* use=dialog->findChild<QPushButton*>("settingsUseAppearance");
        auto* apply=dialog->findChild<QPushButton*>("settingsApplyAppearance");
        auto* footer=dialog->findChild<QDialogButtonBox*>();
        auto* tabs=dialog->findChild<QTabWidget*>();
        dialog->layout()->activate();
        const auto useAt=use->mapTo(dialog,QPoint{});
        const auto applyAt=apply->mapTo(dialog,QPoint{});
        need(use->isVisible()&&apply->isVisible()&&useAt.y()==applyAt.y()&&useAt.x()<applyAt.x()&&
             applyAt.y()>tabs->geometry().bottom()&&applyAt.y()<footer->geometry().top(),
             "Appearance actions share a visible row above the main footer");
        tabs->setCurrentIndex(1);
        need(!use->isVisible()&&!apply->isVisible(),"Other Settings tabs hide the appearance actions");
        tabs->setCurrentIndex(0);
        dialog->findChild<QCheckBox*>("settingsDarkMode")->setChecked(false);
        dialog->findChild<QPushButton*>("settingsApplyAppearance")->click();
        need(!dark(fresh)&&!darkWidget(*dialog)&&!dark(*existing)&&service.values().darkMode,
             "Apply to current session recolors the open Settings and only its owner");
        dialog->reject();
    });
    action(fresh,"darkModeToggle")->trigger();
    need(dark(fresh)&&!dark(*existing)&&service.values().darkMode,"Toolbar theme affects only its own window");
    for (auto* session:{&fresh,existing.get()}) {
        const auto expectDark=session==&fresh;
        QMenu context(view(*session));
        context.addAction("Copy");
        context.popup(view(*session)->mapToGlobal(QPoint(10,10)));
        const bool darkContext=darkWidget(context);
        context.close();
        need(darkContext==expectDark,"A context menu inherits the specific session palette");
        QFileDialog chooser(session);
        chooser.setOption(QFileDialog::DontUseNativeDialog);
        chooser.show();
        const bool darkChooser=darkWidget(chooser);
        chooser.close();
        need(darkChooser==expectDark,"File picker inherits the specific session palette");
    }
    {
        QDialog lightDialog(existing.get()),darkDialog(&fresh);
        lightDialog.show();darkDialog.show();
        need(darkWidget(darkDialog)&&!darkWidget(lightDialog),"Modeless dialogs follow their owning session");
        action(fresh,"darkModeToggle")->trigger();
        need(!darkWidget(darkDialog)&&!darkWidget(lightDialog),"Open modeless dialogs update with their owner");
        action(fresh,"darkModeToggle")->trigger();
        need(darkWidget(darkDialog)&&!darkWidget(lightDialog),"Restoring dark mode remains scoped to its session");
    }
    bool licenseOpened=false;
    QTimer::singleShot(0,&fresh,[&]{
        auto* about=qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        if (!about) return;
        for (auto* label:about->findChildren<QLabel*>()) {
            if (!label->text().contains("href=\"kleiotide:license\"")) continue;
            if (!label->text().contains(about->palette().color(QPalette::Link).name())) break;
            QTimer::singleShot(0,about,[&]{
                auto* license=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!license||license==about) return;
                QApplication::processEvents();
                const bool resizable=license->minimumHeight()<license->maximumHeight();
                auto* text=license->findChild<QPlainTextEdit*>("licenseText");
                QFile resource(":/kleiotide/LICENSE");
                licenseOpened=license->objectName()=="kleiotideLicense"&&resizable&&darkWidget(*license)&&text&&text->isReadOnly()&&
                    resource.open(QIODevice::ReadOnly)&&text->toPlainText()==QString::fromUtf8(resource.readAll())&&
                    text->toPlainText().contains("END OF TERMS AND CONDITIONS");
                license->reject();
            });
            emit label->linkActivated("kleiotide:license");
            break;
        }
        about->accept();
    });
    action(fresh,"aboutKleiotide")->trigger();
    need(licenseOpened,"About license hyperlink opens the complete bundled text in a themed reader");

    Document native;native.load({{"saved","ACGT"}});QFont savedFont=defaults.font;savedFont.setPointSize(9);QJsonObject savedView{{"version",1},{"font",savedFont.toString()},{"residuePalette","okabe-ito"},{"mode",2},
                         {"darkMode",true},{"aminoColors",QJsonObject{{"M","#315873"}}}};
    const auto nativePath=temp.filePath("saved.kleio");{std::ofstream out(std::filesystem::path(nativePath.toStdU16String()),std::ios::binary);write_session(out,native,QJsonDocument(savedView).toJson().toStdString());}fresh.open_path(nativePath);wait([&]{return view(fresh)->isEnabled();});need(dark(fresh)&&view(fresh)->font().pointSize()==9&&view(fresh)->residue_palette()==ResiduePalette::OkabeIto&&
        view(fresh)->amino_colors()[amino_palette_symbols.find('M')]==QColor("#315873")&&
        fresh.current_document().translation_settings().code==1,"Saved session overrides appearance and code defaults");
    const auto legacy=temp.filePath("legacy.kleio");{std::ofstream out(std::filesystem::path(legacy.toStdU16String()),std::ios::binary);write_session(out,native);}fresh.open_path(legacy);wait([&]{return view(fresh)->isEnabled();});need(!dark(fresh)&&view(fresh)->font().pointSize()==11&&view(fresh)->residue_palette()==ResiduePalette::Classic&&view(fresh)->mode()==AlignmentView::Mode::Rewrite,"Legacy session defaults remain independent of globals");
    settings(*existing,[&](QDialog* d){auto* link=d->findChild<QLabel*>("settingsBlastDownload");need(link&&link->openExternalLinks()&&link->text().contains("https://ftp.ncbi.nlm.nih.gov/blast/executables/blast+/LATEST/"),"Settings provides BLAST+ download link");d->findChild<QLineEdit*>("settingsBlastEmail")->setText("settings@example.org");d->findChild<QComboBox*>("settingsBlastNdb")->setCurrentText("refseq_rna");d->findChild<QSpinBox*>("settingsBlastHits")->setValue(25);d->findChild<QSpinBox*>("settingsLocalBlastThreads")->setValue(3);d->findChild<QLineEdit*>("settingsMakeblastdb")->setText("makeblastdb-path");d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();d->reject();});service.reload();need(service.values().blastEmail=="settings@example.org"&&service.values().blastNucleotideDatabase=="refseq_rna"&&service.values().blastMaxHits==25&&service.values().localBlastThreads==3&&service.values().makeblastdbLauncher=="makeblastdb-path","BLAST defaults persist across reload");
    const auto persisted=service.values();
    settings(*existing,[&](QDialog* d){d->findChild<QPushButton*>("settingsUseAppearance")->click();need(d->findChild<QSpinBox*>("settingsFontSize")->value()==11&&d->findChild<QComboBox*>("settingsPalette")->currentIndex()==int(ResiduePalette::Classic),"Current appearance fills draft");d->findChild<QPushButton*>("settingsUseCode")->click();need(d->findChild<QComboBox*>("settingsCode")->currentData().toUInt()==1,"Current code fills draft");d->reject();});need(service.values()==persisted,"Draft copy does not commit implicitly");
    settings(*existing,[&](QDialog* d){d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::RestoreDefaults)->click();d->reject();});need(service.values()==persisted,"Restore defaults is draft-only until Apply/OK");
    const auto pickColor=[](QDialog* settingsDialog,const QString& symbol,const QColor& color,bool accept,const QString& prefix="residueColor."){
        auto* tabs=settingsDialog->findChild<QTabWidget*>();
        for(int i=0;i<tabs->count();++i)if(tabs->tabText(i)=="Residue palette")tabs->setCurrentIndex(i);
        auto* swatch=settingsDialog->findChild<QPushButton*>(prefix+symbol);
        need(swatch&&swatch->isVisible(),"Custom palette swatch is directly available in Settings");
        bool opened=false;
        QTimer::singleShot(0,[&]{
            auto* modal=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(auto* picker=qobject_cast<QColorDialog*>(modal)){
                opened=true;
                picker->setCurrentColor(color);
                modal->done(accept?QDialog::Accepted:QDialog::Rejected);
            }else if(modal&&modal!=settingsDialog)modal->reject();
        });
        swatch->click();
        need(opened,"Swatch opens its color picker");
        if(accept)need(swatch->styleSheet().contains(color.name()),"Swatch shows the chosen color");
    };
    settings(*existing,[&](QDialog* dialog){
        pickColor(dialog,"U",QColor("#416283"),false);
        auto* palette=dialog->findChild<QComboBox*>("settingsPalette");
        need(palette->currentIndex()==int(persisted.palette),"Cancelling the color picker keeps the draft palette");
        pickColor(dialog,"U",QColor("#416283"),true);
        need(palette->currentIndex()==int(ResiduePalette::Custom),"Editing a swatch selects Custom");
        dialog->reject();
    });
    need(service.values()==persisted,"Cancelling Settings discards the draft color");
    const auto appearanceBefore=view(*existing)->residue_palette();
    settings(*existing,[&](QDialog* dialog){
        pickColor(dialog,"M",QColor("#315873"),true,"aminoColor.");
        dialog->layout()->activate();
        auto* apply=dialog->findChild<QPushButton*>("settingsApplyAminoColors");
        auto* reset=dialog->findChild<QPushButton*>("settingsRestoreAminoColors");
        need(apply&&reset&&apply->isVisible()&&reset->y()==apply->y()&&reset->geometry().right()<apply->x(),
             "Session palette action sits to the right of Restore");
        dialog->findChild<QCheckBox*>("settingsDarkMode")->setChecked(true);
        apply->click();
        need(view(*existing)->amino_colors()[amino_palette_symbols.find('M')]==QColor("#315873")&&
             !dark(*existing)&&view(*existing)->residue_palette()==appearanceBefore&&service.values()==persisted,
             "Applying amino acid colors updates only that part of the current session");
        dialog->reject();
    });
    settings(*existing,[&](QDialog* dialog){
        pickColor(dialog,"U",QColor("#416283"),true);
        pickColor(dialog,"R",QColor("#653926"),true);
        pickColor(dialog,"M",QColor("#315873"),true,"aminoColor.");
        dialog->findChild<QPushButton*>("settingsRestoreAminoColors")->click();
        need(dialog->findChild<QPushButton*>("aminoColor.M")->styleSheet().contains(
                 default_amino_colors()[amino_palette_symbols.find('M')].name()),"Amino reset restores its own swatches");
        need(dialog->findChild<QPushButton*>("residueColor.R")->styleSheet().contains("#653926"),
             "Amino reset leaves nucleotide swatches alone");
        pickColor(dialog,"M",QColor("#315873"),true,"aminoColor.");
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Apply)->click();
        dialog->reject();
    });
    service.reload();
    auto customColors=persisted.customResidueColors;
    customColors[custom_palette_symbols.find('U')]=QColor("#416283");
    customColors[custom_palette_symbols.find('R')]=QColor("#653926");
    need(service.values().palette==ResiduePalette::Custom&&service.values().customResidueColors==customColors&&
         service.values().aminoColors[amino_palette_symbols.find('M')]==QColor("#315873"),
         "Nucleotide, IUPAC and amino acid colors persist across reload");
    settings(*existing,[&](QDialog* dialog){
        auto* swatch=dialog->findChild<QPushButton*>("residueColor.U");
        need(swatch&&swatch->styleSheet().contains("#416283"),"Settings reloads the saved swatches");
        dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::RestoreDefaults)->click();
        need(swatch->styleSheet().contains(default_residue_colors()[custom_palette_symbols.find('U')].name()),
             "Restore Defaults resets the draft swatches");
        dialog->reject();
    });
    need(service.values().customResidueColors==customColors&&service.apply(persisted),"Resetting draft colors preserves saved settings");
    settings(*existing,[&](QDialog* d){if(argc>1){QDir().mkpath(QString::fromLocal8Bit(argv[1]));auto* tabs=d->findChild<QTabWidget*>();for(int i=0;i<tabs->count();++i){tabs->setCurrentIndex(i);QApplication::processEvents();QApplication::sendPostedEvents(nullptr,QEvent::LayoutRequest);QApplication::processEvents();need(d->grab().save(QDir(QString::fromLocal8Bit(argv[1])).filePath("settings-"+QString::number(i)+".png")),"Settings capture");}}d->reject();});
    if(argc>2){QTimer::singleShot(0,[&]{auto* d=dynamic_cast<QDialog*>(QApplication::activeModalWidget());d->findChild<QSpinBox*>("mafftThreads")->setValue(4);d->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();});auto chosen=choose_mafft(existing.get(),{});need(chosen&&chosen->options.threads==4&&service.values().mafftThreads==0,"Per-job MAFFT overrides do not replace global defaults");
        settings(*existing,[&](QDialog* d){QTimer dismissFailure;dismissFailure.setInterval(10);QObject::connect(&dismissFailure,&QTimer::timeout,d,[]{if(auto* progress=dynamic_cast<QDialog*>(QApplication::activeModalWidget()))if(progress->objectName()=="mafftProgress")if(auto* close=progress->findChild<QPushButton*>("mafftCancel");close&&close->text()=="Close")close->click();});dismissFailure.start();d->findChild<QPushButton*>("settingsMafftTest")->click();dismissFailure.stop();need(d->findChild<QPlainTextEdit*>("settingsMafftReport")->toPlainText().startsWith("Small alignment succeeded."),"MAFFT Test performs an alignment");d->reject();});}
    existing->activateWindow();view(*existing)->setFocus();QApplication::processEvents();need(view(*existing)->hasFocus(),"Alignment focused before checkpoint");
    RecoveryCheck::checkpoint(*existing);need(!view(*existing)->isEnabled(),"Checkpoint gates source mutations");wait([&]{return view(*existing)->isEnabled();});need(existing->current_document().state_id()==state&&existing->current_document().rows()[0].symbols.text()==text&&existing->windowTitle().contains("*"),"Checkpoint retains document/dirty state");need(!QDir(RecoveryStore::default_directory()).entryList({"*.kleio"},QDir::Files).empty(),"Checkpoint committed");
    need(view(*existing)->hasFocus()&&!existing->findChild<QDialog*>("recoveryProgress"),"Checkpoint restores focus without a popup");
    auto key=[&](int code,const QString& text={}){auto* receiver=QApplication::focusWidget();need(receiver==view(*existing),"Keyboard still targets alignment");QKeyEvent e(QEvent::KeyPress,code,Qt::NoModifier,text);QApplication::sendEvent(receiver,&e);};
    const auto caret=view(*existing)->caret();need(caret.has_value(),"Caret retained");key(Qt::Key_Right);need(view(*existing)->caret()->second==caret->second+1,"Arrow navigation after checkpoint without a mouse click");
    for(auto mode:{AlignmentView::Mode::Rewrite,AlignmentView::Mode::Insert}){view(*existing)->set_mode(mode);RecoveryCheck::checkpoint(*existing);wait([&]{return view(*existing)->isEnabled();});const auto beforeText=existing->current_document().rows()[0].symbols.text();key(Qt::Key_G,"G");need(existing->current_document().rows()[0].symbols.text()!=beforeText,"Residue input resumes after checkpoint in both editing modes");action(*existing,"&Undo")->trigger();}
    // Restore the checkpoint's text after exercising the keyboard paths.
    RecoveryCheck::checkpoint(*existing);wait([&]{return view(*existing)->isEnabled();});
    fresh.activateWindow();view(fresh)->setFocus();QApplication::processEvents();RecoveryCheck::checkpoint(*existing);wait([&]{return view(*existing)->isEnabled();});need(fresh.isActiveWindow()&&view(fresh)->hasFocus(),"Inactive checkpoint never activates its owner");
    existing.reset();need(RecoveryStore::available().size()==1,"Unclean destruction leaves recoverable checkpoint");
    auto* copied=recover(fresh,true);need(copied->current_document().rows()[0].symbols.text()==text&&copied->windowTitle().contains("*"),"Recovered copy preserves edits and remains unsaved");close_dirty(copied);need(RecoveryStore::available().size()==1,"Open copy keeps old recovery");
    auto* resumed=recover(fresh,false);need(RecoveryStore::available().empty(),"Recover claims original checkpoint without deleting it");RecoveryCheck::checkpoint(*resumed);wait([&]{return view(*resumed)->isEnabled();});need(QDir(RecoveryStore::default_directory()).entryList({"*.kleio"},QDir::Files).size()==1,"New valid checkpoint replaces claimed recovery safely");close_dirty(resumed);need(RecoveryStore::available().empty(),"Confirmed clean close/discard retires recovery");
    fresh.close();QDir(RecoveryStore::default_directory()).removeRecursively();std::cout<<"PASS Settings/recovery workflow: precedence, Apply/Cancel/reset, per-job MAFFT, real test fixture, checkpoint gating, crash copy and safe recovery lifecycle\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}}
