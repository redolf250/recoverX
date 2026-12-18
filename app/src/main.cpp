#include "backend.h"
#include <QCommandLineParser>
#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTimer>

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  QGuiApplication::setApplicationName("RecoverX");
  QGuiApplication::setOrganizationName("RecoverX");
  // Set from C++ (not a QML `icon:` binding on ApplicationWindow): qmlcachegen's AOT compiler
  // rejects that assignment even though inherited Window properties resolve fine at JIT runtime.
  // This propagates to every top-level window's native icon (title bar, taskbar) regardless.
  app.setWindowIcon(QIcon(QStringLiteral(":/qt/qml/RecoverX/assets/recoverx.png")));
  QQuickStyle::setStyle("Basic");  // fully styled in QML (consistent design system, light/dark)

  QCommandLineParser cli;
  cli.addHelpOption();
  QCommandLineOption shot("screenshot", "Render the window to a PNG and exit (UI verification).", "file");
  QCommandLineOption page("page", "Page index to show before the screenshot.", "n", "0");
  QCommandLineOption image("image", "Open a disk image at start-up.", "file");
  QCommandLineOption scan("scan", "Run a scan after opening --image.");
  QCommandLineOption light("light", "Use the light theme for this run.");
  QCommandLineOption selectAll("select-all", "Select all results (screenshot helper).");
  QCommandLineOption stepOpt("step", "Wizard step to show (screenshot helper).", "n", "0");
  QCommandLineOption collapseSidebar("collapse-sidebar", "Start with the sidebar collapsed (screenshot helper).");
  cli.addOptions({shot, page, image, scan, light, selectAll, stepOpt, collapseSidebar});
  cli.process(app);

  // Screenshot / verification runs must never touch the user's real settings or session history.
  QTemporaryDir isolated;
  if (cli.isSet(shot)) {
    if (qEnvironmentVariableIsEmpty("RECOVERX_SETTINGS_FILE")) qputenv("RECOVERX_SETTINGS_FILE", isolated.filePath("settings.ini").toUtf8());
    if (qEnvironmentVariableIsEmpty("RECOVERX_DB")) qputenv("RECOVERX_DB", isolated.filePath("sessions.db").toUtf8());
  }
  Backend backend;
  if (cli.isSet(light)) backend.setTheme("light");
  if (cli.isSet(collapseSidebar)) backend.setSidebarCollapsed(true);
  QQmlApplicationEngine engine;
  engine.rootContext()->setContextProperty("backend", &backend);
  engine.rootContext()->setContextProperty("startPage", cli.value(page).toInt());
  engine.rootContext()->setContextProperty("startStep", cli.value(stepOpt).toInt());
  QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
  engine.loadFromModule("RecoverX", "Main");
  if (engine.rootObjects().isEmpty()) return 1;

  backend.refreshDevices();
  if (cli.isSet(image)) backend.openImage(QUrl::fromLocalFile(cli.value(image)));
  if (cli.isSet(scan)) {
    QObject::connect(&backend, &Backend::scanFinished, &app, [&] { if (cli.isSet(selectAll)) backend.selectVisible(true); });
    backend.startScan({{"lost", false}});
  }
  if (cli.isSet(shot)) {
    auto* win = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
    auto* timer = new QTimer(&app);
    auto ticks = std::make_shared<int>(0);
    QString out = cli.value(shot);
    bool needScan = cli.isSet(scan);
    QObject::connect(timer, &QTimer::timeout, &app, [=, &backend]() {
      ++*ticks;
      bool ready = !needScan || backend.scanDone();
      if ((ready && *ticks > 8) || *ticks > 200) {
        timer->stop();
        win->grabWindow().save(out);
        QCoreApplication::exit(0);
      }
    });
    timer->start(100);
  }
  return app.exec();
}
