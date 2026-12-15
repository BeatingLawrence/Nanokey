#include <QApplication>
#include <QCommandLineParser>
#include <QFontDatabase>
#include <QIcon>
#include <QStyleFactory>
#include <QThread>

#include "mainwindow.h"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    app.setWindowIcon(QIcon(QStringLiteral(":/brand/keyboard.png")));
#ifdef Q_OS_MACOS
    app.setFont(QFont(QStringLiteral("Avenir Next"), 10));
#else
    app.setFont(QFontDatabase::systemFont(QFontDatabase::GeneralFont));
#endif
    QCoreApplication::setApplicationName(QStringLiteral("NanoKey Control"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.9.0"));
    QCoreApplication::setOrganizationName(QStringLiteral("NanoKey"));
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({QStringLiteral("screenshot"), QStringLiteral("Save an offline UI preview and exit."),
                      QStringLiteral("path")});
    parser.process(app);
    MainWindow window;
    window.show();
    if (parser.isSet(QStringLiteral("screenshot")))
    {
        window.setConnection(DeviceWorker::Searching,
                             QStringLiteral("Connect your NanoKey with a USB cable."));
        QTimer::singleShot(150, &app,
                           [&]
                           {
                               const bool ok = window.grab().save(parser.value(QStringLiteral("screenshot")));
                               app.exit(ok ? 0 : 1);
                           });
        return app.exec();
    }
    qRegisterMetaType<DeviceInfo>();
    qRegisterMetaType<nk_color_t>();
    qRegisterMetaType<KeyColorMap>();
    qRegisterMetaType<MacroSet>();
    QThread thread;
    auto *worker = new DeviceWorker(makeHidBackend());
    worker->moveToThread(&thread);
    QObject::connect(&thread, &QThread::started, worker, &DeviceWorker::start);
    QObject::connect(&thread, &QThread::finished, worker, &QObject::deleteLater);
    QObject::connect(worker, &DeviceWorker::stateChanged, &window, &MainWindow::setConnection);
    QObject::connect(worker, &DeviceWorker::recognized, &window, &MainWindow::setDevice);
    QObject::connect(worker, &DeviceWorker::settingsChanged, &window, &MainWindow::setSettings);
    QObject::connect(worker, &DeviceWorker::keyboardModeChanged, &window, &MainWindow::setKeyboardMode);
    QObject::connect(worker, &DeviceWorker::waveDelayRestored, &window, &MainWindow::setWaveDelay);
    QObject::connect(worker, &DeviceWorker::staticIntervalRestored, &window, &MainWindow::setStaticInterval);
    QObject::connect(worker, &DeviceWorker::speedsRestored, &window, &MainWindow::setSpeeds);
    QObject::connect(worker, &DeviceWorker::colorsChanged, &window, &MainWindow::setColors);
    QObject::connect(worker, &DeviceWorker::operationFailed, &window, &MainWindow::showError);
    QObject::connect(worker, &DeviceWorker::saveFinished, &window, &MainWindow::saved);
    QObject::connect(worker, &DeviceWorker::dfuFinished, &window, &MainWindow::dfuFinished);
    QObject::connect(&window, &MainWindow::resetColorsRequested, worker, &DeviceWorker::resetColors);
    QObject::connect(&window, &MainWindow::dfuRequested, worker, &DeviceWorker::enterDfu);
    QObject::connect(&window, &MainWindow::waveDelayRequested, worker, &DeviceWorker::setWaveDelay);
    QObject::connect(&window, &MainWindow::staticIntervalRequested, worker, &DeviceWorker::setStaticInterval);
    QObject::connect(&window, &MainWindow::speedRequested, worker, &DeviceWorker::setSpeed);
    QObject::connect(&window, &MainWindow::brightnessRequested, worker, &DeviceWorker::setBrightness);
    QObject::connect(&window, &MainWindow::macrosRequested, worker, &DeviceWorker::setMacros);
    QObject::connect(&window, &MainWindow::saveRequested, worker, &DeviceWorker::saveSettings);
    QObject::connect(&window, &MainWindow::keyColorsRequested, worker, &DeviceWorker::setKeyColors);
    thread.start();
    const int result = app.exec();
    QMetaObject::invokeMethod(worker, &DeviceWorker::stop, Qt::BlockingQueuedConnection);
    thread.quit();
    thread.wait();
    return result;
}
