#include <QApplication>
#include <QTimer>
#include "mainwindow.h"

int main(int argc, char* argv[]) {
    QApplication a(argc, argv);
    MainWindow w;
    w.show();

    // Optional self-capture hook for headless visual verification:
    //   PL_SCREENSHOT=/path/to/out.png ./PerformanceLab -platform offscreen
    if (qEnvironmentVariableIsSet("PL_SCREENSHOT")) {
        const QString path = qEnvironmentVariable("PL_SCREENSHOT");
        if (qEnvironmentVariableIsSet("PL_PAGE"))
            w.navigateTo(static_cast<PageId>(qEnvironmentVariable("PL_PAGE").toInt()));
        QTimer::singleShot(900, [&w, path]() {
            w.grab().save(path);
            QApplication::quit();
        });
    }

    return QApplication::exec();
}
