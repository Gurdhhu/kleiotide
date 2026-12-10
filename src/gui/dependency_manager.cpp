#include "gui/dependency_manager.hpp"
#include "gui/tool_discovery.hpp"
#include "gui/app_settings.hpp"

#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QProcess>
#include <QProcessEnvironment>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>
#include <memory>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <string>
#endif

namespace kleiotide {
namespace {
#ifndef Q_OS_WIN
QString query(const QString& program,const QStringList& arguments) {
    QProcess process;
    process.start(program,arguments,QIODevice::ReadOnly);
    if (!process.waitForFinished(1400) || process.exitCode()!=0) return {};
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}

QSettings ownership_settings() {
    return QSettings(QSettings::defaultFormat(),QSettings::UserScope,"Kleiotide","Kleiotide");
}
#endif

class DependencyDialog final : public QDialog {
public:
    DependencyDialog(QWidget* parent,bool mafft) : QDialog(parent),mafft_(mafft),
        title_(mafft?"MAFFT":"BLAST+"),binary_(mafft?"mafft":"blastn") {
        setWindowTitle("Manage "+title_);
        setObjectName("dependencyManager");
        resize(480,220);
        auto* layout=new QVBoxLayout(this);
        status_=new QLabel(this);
        status_->setWordWrap(true);status_->setTextFormat(Qt::PlainText);
        status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(status_);
        message_=new QLabel(this);
        message_->setTextFormat(Qt::PlainText);message_->setWordWrap(true);
        layout->addWidget(message_);
        progress_=new QProgressBar(this);progress_->setRange(0,0);progress_->hide();layout->addWidget(progress_);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Close,this);layout->addWidget(buttons);
        install_=buttons->addButton("Install",QDialogButtonBox::ActionRole);
        repair_=buttons->addButton("Reinstall",QDialogButtonBox::ActionRole);
        update_=buttons->addButton("Update",QDialogButtonBox::ActionRole);
        remove_=buttons->addButton("Remove",QDialogButtonBox::ActionRole);
        connect(buttons,&QDialogButtonBox::rejected,this,&DependencyDialog::reject);
        for (auto [button,operation]:{std::pair{install_,"install"},std::pair{repair_,"reinstall"},
                                     std::pair{update_,"update"},std::pair{remove_,"remove"}})
            connect(button,&QPushButton::clicked,this,[this,operation]{run(operation);});
        refresh();
    }
    void reject() override { if (!working_) QDialog::reject(); }
private:
    void refresh() {
        const auto launcher=find_local_tool(binary_);
        bool canManage=false,owned=false,installed=false,canUpdate=false;
        QString provider;
#ifdef Q_OS_WIN
        QSettings machine("HKEY_LOCAL_MACHINE\\SOFTWARE\\Kleiotide\\Tools",QSettings::Registry64Format);
        const auto directory=machine.value(mafft_?"OwnedMAFFT":"OwnedBLAST").toString();
        owned=!directory.isEmpty();
        installed=owned;
        canManage=true;
        canUpdate=owned;
        provider=mafft_?"Windows setup supplies verified MAFFT 7.526.":"Windows setup supplies verified NCBI BLAST+ 2.17.0.";
        update_->setToolTip("Check whether this Kleiotide release supplies a newer verified package.");
#elif defined(Q_OS_LINUX)
        package_=mafft_?"mafft":"ncbi-blast+";
        canManage=QFileInfo("/usr/bin/pkexec").isExecutable() && QFileInfo("/usr/bin/apt-get").isExecutable() &&
            QFileInfo("/usr/bin/dpkg").isExecutable() && QFileInfo("/usr/bin/dpkg-query").isExecutable();
        installed=query("/usr/bin/dpkg-query",{"-W","-f=${db:Status-Status}",package_})=="installed";
        owned=installed && owned_package("apt");
        canUpdate=installed;
        provider=canManage?"Debian packages are managed through APT and PolicyKit.":
            "Automatic management on Linux needs APT and PolicyKit. Use your system package manager.";
#elif defined(Q_OS_MACOS)
        package_=mafft_?"mafft":"blast";
        const QStringList candidates{"/opt/homebrew/bin/brew","/usr/local/bin/brew"};
        for (const auto& path:candidates) if (QFileInfo(path).isExecutable()) {brew_=path;break;}
        canManage=!brew_.isEmpty();
        installed=canManage && !query(brew_,{"list","--versions",package_}).isEmpty();
        owned=installed && owned_package("brew");
        canUpdate=installed;
        provider=canManage?"Tools are managed with your existing Homebrew installation.":"Install Homebrew to manage tools here.";
#endif
        status_->setText(provider+"\n"+(launcher.isEmpty()?QString("No executable found."):
            QString("Executable: %1").arg(QDir::toNativeSeparators(launcher)))+
            (owned?"\nInstalled by Kleiotide.":""));
        install_->setEnabled(!working_ && canManage && !installed);
        repair_->setEnabled(!working_ && canManage && owned);
        update_->setEnabled(!working_ && canManage && owned && canUpdate);
        remove_->setEnabled(!working_ && canManage && owned);
        remove_->setToolTip("Remove only a copy that Kleiotide installed.");
        if (!owned && (installed || !launcher.isEmpty())) status_->setText(status_->text()+"\nThis installation is managed elsewhere.");
    }
#if defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    QString package_receipt() const {
#ifdef Q_OS_LINUX
        const auto version=query("/usr/bin/dpkg-query",{"-W","-f=${Version}",package_});
        const QFileInfo metadata("/var/lib/dpkg/info/"+package_+".list");
#else
        const auto version=query(brew_,{"list","--versions",package_});
        const auto prefix=query(brew_,{"--prefix",package_});
        const QFileInfo metadata(QDir(prefix).filePath("INSTALL_RECEIPT.json"));
#endif
        return version.isEmpty() || !metadata.isFile()?QString{}:
            version+"|"+QString::number(metadata.lastModified().toMSecsSinceEpoch());
    }
    bool owned_package(const QString& manager) const {
        const auto receipt=package_receipt();
        return !receipt.isEmpty() && ownership_settings().value("managedDependencies/"+manager+"/"+package_).toString()==receipt;
    }
#endif
    QString managed_directory(bool removing) const {
#ifdef Q_OS_WIN
        QSettings machine("HKEY_LOCAL_MACHINE\\SOFTWARE\\Kleiotide\\Tools",QSettings::Registry64Format);
        const auto key=removing?(mafft_?"OwnedMAFFT":"OwnedBLAST"):(mafft_?"MafftDirectory":"BlastDirectory");
        return machine.value(key).toString();
#elif defined(Q_OS_LINUX)
        Q_UNUSED(removing);
        return "/usr/bin";
#elif defined(Q_OS_MACOS)
        Q_UNUSED(removing);
        const auto prefix=query(brew_,{"--prefix",package_});
        return prefix.isEmpty()?QString{}:QDir(prefix).filePath("bin");
#else
        Q_UNUSED(removing);
        return {};
#endif
    }
    void finish(bool success,const QString& details) {
        working_=false;progress_->hide();
        message_->setText(success?"Operation completed.":details.left(500));
        if (success) {
            auto& preferences=AppSettings::instance();
            auto updated=preferences.values();
            const auto directory=removing_?QString{}:managed_directory(false);
            const auto update=[&](const QString& name,QString AppPreferences::*field) {
                auto& setting=updated.*field;
                if (removing_) {
                    if (previouslyManaged_.contains(setting)) setting=find_local_tool(name);
                } else if (const auto installed=find_tool_in_directory(name,directory);!installed.isEmpty()) {
                    setting=installed;
                }
            };
            if (mafft_) update("mafft",&AppPreferences::mafftLauncher);
            else for (const auto& [binary,field]:{
                std::pair{"blastn",&AppPreferences::blastnLauncher},std::pair{"blastp",&AppPreferences::blastpLauncher},
                std::pair{"blastx",&AppPreferences::blastxLauncher},std::pair{"tblastn",&AppPreferences::tblastnLauncher},
                std::pair{"tblastx",&AppPreferences::tblastxLauncher},std::pair{"makeblastdb",&AppPreferences::makeblastdbLauncher}})
                update(binary,field);
            QString error;
            if (!preferences.apply(updated,&error)) message_->setText(error);
        }
        refresh();
    }
    void run(QString operation) {
        if (working_) return;
#ifdef Q_OS_WIN
        // Previous Windows setups and this release use the same verified versions.
        if (operation=="update") {
            message_->setText("This Kleiotide release supplies the same version. Use Reinstall to repair it.");
            return;
        }
#endif
        if ((operation=="remove" || operation=="reinstall") && QMessageBox::question(this,title_,
            operation=="remove"?QString("Remove the copy of %1 installed by Kleiotide? Other Kleiotide installations may use it too.").arg(title_):
                QString("Reinstall %1? Close other applications using it before continuing.").arg(title_),
            QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes) return;
        removing_=operation=="remove";
        previouslyManaged_.clear();
        const auto ownedDirectory=removing_?managed_directory(true):QString{};
        const auto& settings=AppSettings::instance().values();
        const auto remember=[&](const QString& name,const QString& configured) {
            const auto detected=find_tool_in_directory(name,ownedDirectory);
            const auto path=QFileInfo(configured).canonicalFilePath();
            if (!detected.isEmpty() && !path.isEmpty() && path==QFileInfo(detected).canonicalFilePath())
                previouslyManaged_.append(configured);
        };
        if (mafft_) remember("mafft",settings.mafftLauncher);
        else {
            remember("blastn",settings.blastnLauncher);remember("blastp",settings.blastpLauncher);
            remember("blastx",settings.blastxLauncher);remember("tblastn",settings.tblastnLauncher);
            remember("tblastx",settings.tblastxLauncher);remember("makeblastdb",settings.makeblastdbLauncher);
        }
        working_=true;progress_->show();
        message_->setText("Waiting for the tool manager to finish…");
        refresh();
#ifdef Q_OS_WIN
        const auto executable=QDir::toNativeSeparators(QCoreApplication::applicationFilePath()).toStdWString();
        const auto parameters=(QString("--manage-dependency ")+operation+(mafft_?" MAFFT":" BLAST")).toStdWString();
        wchar_t system[MAX_PATH]{};
        if (!GetSystemDirectoryW(system,MAX_PATH)) { finish(false,"Could not locate the Windows system directory.");return; }
        SHELLEXECUTEINFOW request{};
        request.cbSize=static_cast<DWORD>(sizeof(request));request.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC;
        request.lpVerb=L"runas";request.lpFile=executable.c_str();request.lpParameters=parameters.c_str();
        request.lpDirectory=system;request.nShow=SW_HIDE;
        if (!ShellExecuteExW(&request) || !request.hProcess) {
            finish(false,"Windows did not start the tool manager. Check the administrator prompt.");
            return;
        }
        auto handle=std::shared_ptr<void>(request.hProcess,[](void* h){CloseHandle(h);});
        auto* timer=new QTimer(this);
        connect(timer,&QTimer::timeout,this,[this,timer,handle]{
            const auto state=WaitForSingleObject(handle.get(),0);
            if (state==WAIT_TIMEOUT) return;
            timer->stop();timer->deleteLater();
            DWORD result=1;
            const auto success=state==WAIT_OBJECT_0 && GetExitCodeProcess(handle.get(),&result) && result==0;
            finish(success,"Tool management did not finish. Check the message from Windows setup.");
        });
        timer->start(200);
#elif defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
        QString program;
        QStringList arguments;
#ifdef Q_OS_LINUX
        const QString manager="apt";
        program="/usr/bin/pkexec";
        if (operation=="remove") arguments={"/usr/bin/dpkg","--remove",package_};
        else {
            arguments={"/usr/bin/apt-get","--yes","--no-remove","--no-install-recommends"};
            if (operation=="reinstall") arguments<<"--reinstall";
            if (operation=="update") arguments<<"--only-upgrade";
            arguments<<"install"<<package_;
        }
#else
        const QString manager="brew";
        program=brew_;
        if (operation=="remove") operation="uninstall";
        if (operation=="update") operation="upgrade";
        arguments={operation,package_};
#endif
        const bool updatingOwned=owned_package(manager);
        const QString key="managedDependencies/"+manager+"/"+package_;
        auto* process=new QProcess(this);
        process->setProcessChannelMode(QProcess::MergedChannels);
        auto output=std::make_shared<QByteArray>();
        connect(process,&QProcess::readyRead,this,[process,output] {
            *output+=process->readAll();
            if (output->size()>4096) *output=output->right(4096);
        });
        connect(process,&QProcess::errorOccurred,this,[this,process](QProcess::ProcessError error) {
            if (error!=QProcess::FailedToStart) return;
            finish(false,process->errorString());process->deleteLater();
        });
        connect(process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,
            [this,process,output,key,operation,updatingOwned](int code,QProcess::ExitStatus status) {
                *output+=process->readAll();
                const bool success=code==0 && status==QProcess::NormalExit;
                if (success) {
                    auto settings=ownership_settings();
                    if (operation=="remove" || operation=="uninstall") settings.remove(key);
                    else if (operation=="install" || updatingOwned) {
                        const auto receipt=package_receipt();
                        if (!receipt.isEmpty()) settings.setValue(key,receipt);
                    }
                }
                finish(success,QString::fromUtf8(output->right(500)).trimmed().prepend("Package manager: "));
                process->deleteLater();
            });
        process->start(program,arguments);
#else
        finish(false,"Use this system’s package manager.");
#endif
    }

    bool mafft_;
    QString title_,binary_;
    QString package_,brew_;
    QStringList previouslyManaged_;
    QLabel *status_,*message_;
    QPushButton *install_,*repair_,*update_,*remove_;
    QProgressBar* progress_;
    bool working_=false,removing_=false;
};
}

void manage_dependency(QWidget* parent,bool mafft) {
    DependencyDialog dialog(parent,mafft);
    dialog.exec();
}

#ifdef Q_OS_WIN
int run_dependency_helper(const QString& operation,const QString& tool) {
    if ((tool!="MAFFT" && tool!="BLAST") ||
        (operation!="install" && operation!="reinstall" && operation!="remove")) return 1;
    const auto read=[](const QString& name) {
        QFile file(":/dependency/"+name);
        return file.open(QIODevice::ReadOnly)?file.readAll():QByteArray{};
    };
    auto files=read("Mafft-Files.ps1");
    const auto manifest=read("mafft-7.526-files.txt");
    auto install=read("Install-Dependency.ps1");
    auto remove=read("Remove-Dependency.ps1");
    const auto failed=[](const QString& detail) {
        MessageBoxW(nullptr,reinterpret_cast<LPCWSTR>(detail.utf16()),L"Kleiotide dependency manager",MB_OK|MB_ICONERROR);
        return 1;
    };
    if (files.isEmpty() || manifest.isEmpty() || install.isEmpty() || remove.isEmpty())
        return failed("The bundled tool scripts are missing.");
    const QByteArray manifestPath="(Get-Content -LiteralPath (Join-Path $PSScriptRoot 'mafft-7.526-files.txt'))";
    const QByteArray manifestList="([Text.Encoding]::UTF8.GetString([Convert]::FromBase64String('"+
        manifest.trimmed().toBase64()+"')) -split '\\r?\\n')";
    files.replace(manifestPath,manifestList);
    const QByteArray sourceLine=". (Join-Path $PSScriptRoot 'Mafft-Files.ps1')";
    install.replace(sourceLine,"");
    remove.replace(sourceLine,"");
    QByteArray script="$ErrorActionPreference='Stop'\ntry {\n";
    script+=files+"\n$remove = {\n"+remove+"\n}\n$install = {\n"+install+
        "\n}\n$programFiles = [Environment]::GetFolderPath('ProgramFiles')\n";
    script+=(operation=="remove"?"& $remove":"& $install");
    script+=" -Tool "+tool.toLatin1()+" -ProgramFiles64 $programFiles";
    if (operation=="install") script+=" -PreferSupplied";
    if (operation=="reinstall") script+=" -ReplaceOwned $remove";
    script+="\nexit 0\n} catch { [Console]::Error.WriteLine($_.Exception.Message); exit 1 }\n";
    wchar_t system[MAX_PATH]{};
    if (!GetSystemDirectoryW(system,MAX_PATH)) return failed("Could not locate Windows PowerShell.");
    QProcess process;
    process.setWorkingDirectory(QString::fromWCharArray(system));
    const auto powershell=QDir(process.workingDirectory()).filePath("WindowsPowerShell/v1.0");
    auto environment=QProcessEnvironment::systemEnvironment();
    environment.insert("PSModulePath",QDir::toNativeSeparators(QDir(powershell).filePath("Modules")));
    environment.insert("PATH",QDir::toNativeSeparators(process.workingDirectory())+";"+QDir::toNativeSeparators(powershell));
    process.setProcessEnvironment(environment);
    process.setProgram(QDir(powershell).filePath("powershell.exe"));
    process.setArguments({"-NoLogo","-NoProfile","-NonInteractive","-Command",
        "[ScriptBlock]::Create([Console]::In.ReadToEnd()).Invoke()"});
    process.start();
    if (!process.waitForStarted()) return failed(process.errorString());
    process.write(script);process.closeWriteChannel();
    if (!process.waitForFinished(-1) || process.exitCode()!=0 || process.exitStatus()!=QProcess::NormalExit) {
        const auto detail=QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        return failed(detail.isEmpty()?QString("Windows PowerShell did not complete the operation."):detail.right(1200));
    }
    return 0;
}
#endif
}
