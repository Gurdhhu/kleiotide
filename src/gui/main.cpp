#include "gui/main_window.hpp"
#include "gui/dependency_manager.hpp"
#include "gui/open_requests.hpp"
#include "core/version.hpp"

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QMessageBox>
#include <QTimer>
#include <string_view>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
void present_window(kleiotide::MainWindow& window) {
    if (window.isMinimized()) window.showNormal();
    else window.show();
    window.raise();
    window.activateWindow();
#ifdef Q_OS_WIN
    SetForegroundWindow(reinterpret_cast<HWND>(window.winId()));
#endif
}
}


int main(int argc, char** argv) {
#ifdef Q_OS_WIN
    if (argc==4 && std::string_view(argv[1])=="--manage-dependency") {
        QCoreApplication app(argc,argv);
        return kleiotide::run_dependency_helper(app.arguments()[2],app.arguments()[3]);
    }
#endif
    // Qt dialogs and menus take the palette of their session window.
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication::setAttribute(Qt::AA_DontUseNativeMenuBar);
    QApplication app(argc, argv);
    // Keep widget metrics stable and use a style that honors each session’s palette.
    QApplication::setStyle("Fusion");
    kleiotide::OpenRequests requests;
    app.installEventFilter(&requests);
    QCoreApplication::setApplicationName("Kleiotide");
    QCoreApplication::setApplicationVersion(QString::fromLatin1(kleiotide::version));
    QStringList files;
    for (const auto& argument : app.arguments().mid(1))
        files.append(QFileInfo(argument).absoluteFilePath());
    const auto identity = QCoreApplication::applicationFilePath() + "\n" + QDir::homePath();
    const auto key = "kleiotide-" + QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
    if (!requests.listen(key)) {
        app.processEvents();
        files.append(requests.take_pending());
        if (kleiotide::OpenRequests::forward(key, files)) return 0;
        if (!requests.listen(key)) {
            QMessageBox::critical(nullptr, "Could not start Kleiotide", "Could not initialize local file-opening communication.");
            return 1;
        }
    }
    const auto newWindow = [] {
        auto* window = new kleiotide::MainWindow;
        window->setAttribute(Qt::WA_DeleteOnClose);
        window->show();
        return window;
    };
    bool startup = true;
    QPointer<kleiotide::MainWindow> blank;
    requests.activate = [&] { present_window(*newWindow()); };
    requests.opened = [&](const QStringList& paths) {
        auto open = [&](const QStringList& group) {
            auto* window = blank && blank->is_empty_start_window() ? blank.data() : newWindow();
            blank.clear();
            startup = false;
            present_window(*window);
            window->open_paths(group);
        };
        QStringList reads;
        for (const auto& path : paths) {
            if (QFileInfo(path).suffix().compare("kleio", Qt::CaseInsensitive) == 0) {
                if (!reads.isEmpty()) { open(reads); reads.clear(); }
                open({path});
            } else reads.append(path);
        }
        if (!reads.isEmpty()) open(reads);
    };
    if (!files.isEmpty()) requests.queue(files);
    QTimer::singleShot(0, &requests, [&] {
        if (!startup || requests.has_pending()) return;
        startup = false;
        auto* window = newWindow();
        present_window(*window);
#ifdef Q_OS_MACOS
        // Finder may send its first document after the initial window appears.
        blank = window;
#endif
        window->offer_recovery(true);
    });
    return app.exec();
}
