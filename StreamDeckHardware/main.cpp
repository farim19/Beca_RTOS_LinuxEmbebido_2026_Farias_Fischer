#include "mainwindow.h"
#include <QApplication>
#include <csignal>

int main(int argc, char *argv[]) {
    MainWindow::initSignalHandlers();
    std::signal(SIGINT, MainWindow::cleanExit);
    std::signal(SIGTERM, MainWindow::cleanExit);
#ifndef Q_OS_WIN
    std::signal(SIGPIPE, SIG_IGN); // Evita que un corte de lectura USB mate el proceso
    std::signal(SIGHUP, SIG_IGN);  // Evita que se cierre si WSL suspende la consola SSH
#endif

    int ret = 0;
    {
        QApplication a(argc, argv);
        MainWindow w;
        w.show();
        ret = a.exec();
    }

    MainWindow::clearFramebufferAndRestoreConsole();
    MainWindow::cleanupSignalHandlers();
    return ret;
}
