#include "desktop.h"
#include "platform.h"
#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QPixmapCache>
#include <windows.h>
int main(int argc, char **argv) {
  Platform::configureApplication();
  QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
      Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
  QApplication app(argc, argv);
  app.setApplicationName("Sub2API Radar Qt");
  app.setOrganizationName("Sub2API Radar");
  app.setApplicationVersion(Model::version);
  app.setStyle(QStyleFactory::create("Fusion"));
  QPixmapCache::setCacheLimit(1024);
  auto palette = app.palette();
  palette.setColor(QPalette::WindowText, Model::ink);
  palette.setColor(QPalette::Text, Model::ink);
  palette.setColor(QPalette::Highlight, Model::blue);
  palette.setColor(QPalette::HighlightedText, Qt::white);
  app.setPalette(palette);
  QFont f;
  f.setFamilies({"Segoe UI", "Microsoft YaHei"});
  f.setPixelSize(12);
  app.setFont(f);
  bool test = qEnvironmentVariable("RADAR_TEST_MODE") == "1" &&
              !qEnvironmentVariableIsEmpty("RADAR_DATA_DIR");
  QString directory =
      test ? qEnvironmentVariable("RADAR_DATA_DIR")
           : qEnvironmentVariable("APPDATA") + "/sub2api-radar-qt";
  auto args = app.arguments();
  if (args.contains("--quit")) {
    if (!test) {
      if (auto hwnd =
              FindWindowW(L"Sub2APIRadarQtTray", L"Sub2API Radar Qt Main"))
        PostMessageW(hwnd, WM_APP + 43, 0, 0);
    }
    return 0;
  }
  QString mutexName =
      "Local\\Sub2APIRadarQt" +
      (test ? QString::fromLatin1(
                  QCryptographicHash::hash(directory.toUtf8(),
                                           QCryptographicHash::Sha256)
                      .toHex())
            : QString());
  auto name = mutexName.toStdWString();
  HANDLE mutex = CreateMutexW(nullptr, FALSE, name.c_str());
  if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
    if (!test) {
      if (auto hwnd =
              FindWindowW(L"Sub2APIRadarQtTray", L"Sub2API Radar Qt Main"))
        PostMessageW(hwnd, WM_APP + 44, 0, 0);
    }
    CloseHandle(mutex);
    return 0;
  }
  int result = 0;
  {
    Controller controller(directory, test);
    Desktop desktop(&controller);
    controller.start();
    desktop.sync();
    result = app.exec();
    controller.save();
  }
  if (mutex)
    CloseHandle(mutex);
  return result;
}
