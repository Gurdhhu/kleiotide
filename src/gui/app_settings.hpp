#pragma once
#include "core/translation_types.hpp"
#include "gui/residue_style.hpp"
#include <QFont>
#include <QObject>
#include <optional>
namespace kleiotide {
struct AppPreferences {
    QFont font;
    ResiduePalette palette=ResiduePalette::Classic;
    CustomResidueColors customResidueColors=default_residue_colors();
    AminoResidueColors aminoColors=default_amino_colors();
    ResidueDisplay display=ResidueDisplay::Letters;
    bool darkMode=false;
    bool identityDots=false,viewOnly=false,insert=false,overviewVisible=true,traceVisible=true;
    int rightClick=0,fastaImport=0;
    int wheelRows=3,wheelColumns=6;
    unsigned code=1;
    std::optional<GeneticCode> customCode;
    int bulkMiB=2048,undoMiB=64,overviewMiB=16,scanDelayMs=150;
    QString mafftLauncher;
    int mafftThreads=0;
    QString blastEmail,blastnLauncher,blastpLauncher,blastxLauncher,tblastnLauncher,tblastxLauncher,makeblastdbLauncher;
    int localBlastThreads=1,localBlastMinutes=60,localBlastHits=10;double localBlastExpect=.05,localBlastIdentity=0,localBlastCoverage=0;bool localBlastNmask=true,localBlastPmask=false;
    QString blastNucleotideDatabase="core_nt",blastProteinDatabase="nr",blastNucleotideTask="megablast",blastProteinTask="blastp";
    int blastMaxHits=10,blastWaitMinutes=120;
    double blastExpect=.05,blastIdentity=0,blastCoverage=0;
    bool blastExclude=false,blastNucleotideMask=true,blastProteinMask=false,blastUseToolkit=false;
    bool recoveryEnabled=true;
    int recoverySeconds=120,recoveryQuotaMiB=1024;
    static AppPreferences defaults();
    TranslationSettings translation()const;
    QString error()const;
    bool operator==(const AppPreferences&)const=default;
};
// All persisted defaults use one validated, versioned QSettings value. Session
// overrides are never written here implicitly by editing or per-job dialogs.
class AppSettings final:public QObject {
    Q_OBJECT
public:
    explicit AppSettings(QObject* parent=nullptr);
    static AppSettings& instance();
    const AppPreferences& values()const{return values_;}
    bool apply(const AppPreferences&,QString* error=nullptr);
    void remember_if_empty(QString AppPreferences::*field, const QString& value);
    void reload();
    static std::size_t bytes(int mib);
signals:
    void changed();
private:
    AppPreferences values_;
};
}
