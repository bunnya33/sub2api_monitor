#include "desktop.h"
#include "platform.h"
#include <QApplication>
#include <QLineEdit>
#include <QMouseEvent>
#include <QFontDatabase>
#include <QTextLayout>
#include <QScreen>
#include <QSlider>
#include <QStyleFactory>
#include <QStyleOptionSlider>
#include <QTemporaryDir>
#include <QtTest>
class UiTests : public QObject {
  Q_OBJECT
  static void pointer(Floating *floating, QEvent::Type type, QPoint global,
                      Qt::MouseButton button, Qt::MouseButtons buttons) {
    QMouseEvent event(type, QPointF(global - floating->pos()), QPointF(global),
                      button, buttons, Qt::NoModifier);
    QApplication::sendEvent(floating, &event);
  }
private slots:
  void testReplySurvivesReaderLock() {
    QTemporaryDir dir;
    Controller controller(dir.path(), true);
    Desktop desktop(&controller);
    controller.start();
    const auto path = dir.path() + "/response.json";
    { QFile file(path); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("{}"); }
    const auto nativePath = QDir::toNativeSeparators(path).toStdWString();
    auto handle = CreateFileW(nativePath.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, 0, nullptr);
    QVERIFY(handle != INVALID_HANDLE_VALUE);
    { QFile file(dir.path() + "/request.json"); QVERIFY(file.open(QIODevice::WriteOnly));
      file.write(R"({"id":"reader-lock","action":"snapshot"})"); }
    QTest::qWait(240);
    CloseHandle(handle);
    auto acknowledged = [&] {
      QFile file(path);
      return file.open(QIODevice::ReadOnly) &&
             QJsonDocument::fromJson(file.readAll()).object()["id"] == "reader-lock";
    };
    QTRY_VERIFY_WITH_TIMEOUT(acknowledged(), 2500);
  }
  void customTtfAndChineseFallback() {
    const QString source = qEnvironmentVariable("WINDIR") + "/Fonts/arial.ttf";
    if (!QFile::exists(source))
      QSKIP("Arial TTF fixture is unavailable on this machine");
    QTemporaryDir dir;
    QVERIFY(QFile::copy(source, dir.path() + "/custom.ttf"));
    const auto original = qApp->font();
    {
      Controller controller(dir.path(), true);
      Desktop desktop(&controller);
      controller.start();
      controller.s["fontName"] = "arial.ttf";
      controller.state["fontRevision"] = 1;
      controller.publish();
      QCOMPARE(qApp->font().families().first(), QString("Arial"));
      QTextLayout layout(QStringLiteral("账号额度 5h 7d 32%"), qApp->font());
      layout.beginLayout();
      auto line = layout.createLine();
      line.setLineWidth(500);
      layout.endLayout();
      QVERIFY(line.naturalTextWidth() > 50);
      const auto runs = layout.glyphRuns();
      QVERIFY(!runs.isEmpty());
      for (const auto &run : runs) {
        QVERIFY(run.rawFont().isValid());
        for (auto glyph : run.glyphIndexes())
          QVERIFY(glyph != 0);
      }
      desktop.show("settings");
      QVERIFY(!desktop.window("settings")->grab().isNull());
    }
    qApp->setFont(original);
  }
  void hiddenWindowsReleaseAndRestore() {
    QTemporaryDir dir;
    Controller controller(dir.path(), true);
    Desktop desktop(&controller);
    controller.start();
    desktop.show("settings");
    auto settings = static_cast<Settings *>(desktop.window("settings"));
    settings->setTab(2);
    auto count = settings->findChildren<QWidget *>().size();
    desktop.show("detail");
    auto detail = desktop.window("detail");
    QVERIFY(!detail->findChildren<Meter *>().isEmpty());
    desktop.show("snap-preview");
    auto preview = desktop.window("snap-preview");
    desktop.hide("snap-preview");
    desktop.hide("detail");
    desktop.hide("settings");
    QTRY_VERIFY_WITH_TIMEOUT(!settings->internalWinId(), 3500);
    QTRY_VERIFY_WITH_TIMEOUT(!detail->internalWinId(), 3500);
    QTRY_VERIFY_WITH_TIMEOUT(!preview->internalWinId(), 3500);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QVERIFY(settings->findChildren<QWidget *>().size() < count / 2);
    QVERIFY(detail->findChildren<Meter *>().isEmpty());
    for (int i = 0; i < 5; i++) {
      controller.command("refresh");
      desktop.inspect();
    }
    QVERIFY(!settings->internalWinId());
    QVERIFY(!detail->internalWinId());
    desktop.show("settings");
    QCOMPARE(settings->tab, 2);
    QVERIFY(settings->findChild<QLineEdit *>("barWidth"));
    desktop.show("detail");
    QVERIFY(!detail->findChildren<Meter *>().isEmpty());
    QVERIFY(Platform::inspect(detail)["topmost"].toBool());
    desktop.show("snap-preview");
    QVERIFY(GetWindowLongPtr(reinterpret_cast<HWND>(preview->internalWinId()),
                             GWL_EXSTYLE) & WS_EX_TRANSPARENT);
    settings->setTab(3);
    auto server = settings->findChild<QLineEdit *>("server");
    QVERIFY(server);
    server->setText("https://example.invalid");
    desktop.hide("settings");
    QTRY_VERIFY_WITH_TIMEOUT(!settings->internalWinId(), 3500);
    desktop.show("settings");
    QCOMPARE(settings->tab, 3);
    QCOMPARE(settings->findChild<QLineEdit *>("server")->text(),
             QString("https://example.invalid"));
  }
  void floatingDragFollowsMouseEvents() {
    QTemporaryDir dir;
    Controller controller(dir.path(), true);
    Desktop desktop(&controller);
    controller.start();
    desktop.sync();
    controller.position({{"x", 300}, {"y", 240}, {"edge", QJsonValue()}});
    auto floating = static_cast<Floating *>(desktop.window("floating"));
    const QPoint origin = floating->pos(), local(15, 12),
                 start = origin + local, delta(80, 55);
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(local), QPointF(start),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(floating, &press);
    QTest::qWait(45);
    QMouseEvent move(QEvent::MouseMove, QPointF(local + delta),
                     QPointF(start + delta), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier);
    QApplication::sendEvent(floating, &move);
    const auto moved = floating->pos();
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(local),
                        QPointF(start + delta), Qt::LeftButton, Qt::NoButton,
                        Qt::NoModifier);
    QApplication::sendEvent(floating, &release);
    QCOMPARE(moved, origin + delta);
    QCOMPARE(floating->cursor().shape(), Qt::OpenHandCursor);
    QVERIFY(QWidget::mouseGrabber() != floating);
  }
  void floatingDragCanBeInterrupted_data() {
    QTest::addColumn<QString>("cause");
    for (auto cause : {"capture-lost", "native-capture", "cancel-mode",
                       "hidden", "button-up"})
      QTest::newRow(cause) << QString(cause);
  }
  void floatingDragCanBeInterrupted() {
    QFETCH(QString, cause);
    QTemporaryDir dir;
    Controller controller(dir.path(), true);
    Desktop desktop(&controller);
    controller.start();
    desktop.sync();
    controller.position({{"x", 300}, {"y", 240}, {"edge", QJsonValue()}});
    auto f = static_cast<Floating *>(desktop.window("floating"));
    QSignalSpy ended(f, &Floating::dragFinished);
    auto start = f->pos() + QPoint(12, 10);
    pointer(f, QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    QVERIFY(desktop.inspect()["dragging"].toBool());
    if (cause == "capture-lost") {
      QEvent event(QEvent::UngrabMouse);
      QApplication::sendEvent(f, &event);
    } else if (cause == "native-capture")
      SendMessageW(reinterpret_cast<HWND>(f->winId()), WM_CAPTURECHANGED, 0, 0);
    else if (cause == "cancel-mode")
      SendMessageW(reinterpret_cast<HWND>(f->winId()), WM_CANCELMODE, 0, 0);
    else if (cause == "hidden")
      f->hide();
    else
      pointer(f, QEvent::MouseMove, start, Qt::NoButton, Qt::NoButton);
    QVERIFY(!desktop.inspect()["dragging"].toBool());
    QCOMPARE(f->cursor().shape(), Qt::OpenHandCursor);
    QVERIFY(QWidget::mouseGrabber() != f);
    QCOMPARE(ended.count(), 1);
    pointer(f, QEvent::MouseButtonRelease, start, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(ended.count(), 1);
    desktop.show("floating");
    const auto origin = f->pos();
    start = origin + QPoint(12, 10);
    const QPoint delta(50, 25);
    pointer(f, QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    pointer(f, QEvent::MouseMove, start + delta, Qt::NoButton, Qt::LeftButton);
    pointer(f, QEvent::MouseButtonRelease, start + delta, Qt::LeftButton,
            Qt::NoButton);
    QCOMPARE(f->pos(), origin + delta);
    QCOMPARE(ended.count(), 2);
    QVERIFY(!desktop.inspect()["dragging"].toBool());
  }
  void floatingDragDocking_data() {
    QTest::addColumn<QString>("edge");
    for (auto edge : {"left", "right", "top", "bottom"})
      QTest::newRow(edge) << QString(edge);
  }
  void floatingDragDocking() {
    QFETCH(QString, edge);
    QTemporaryDir dir;
    Controller controller(dir.path(), true);
    Desktop desktop(&controller);
    controller.start();
    desktop.sync();
    controller.position({{"x", 300}, {"y", 240}, {"edge", QJsonValue()}});
    auto f = static_cast<Floating *>(desktop.window("floating"));
    auto work = f->screen()->availableGeometry();
    const auto expanded = f->size();
    const QPoint local(12, 10), start = f->pos() + local;
    QPoint destination = work.topLeft() + QPoint(180, 180);
    if (edge == "left")
      destination.setX(work.left() + 5);
    else if (edge == "right")
      destination.setX(work.right() - f->width() - 4);
    else if (edge == "top")
      destination.setY(work.top() + 5);
    else
      destination.setY(work.bottom() - f->height() - 4);
    pointer(f, QEvent::MouseButtonPress, start, Qt::LeftButton, Qt::LeftButton);
    for (int i = 0; i < 4; i++) {
      pointer(f, QEvent::MouseMove, destination + local, Qt::NoButton,
              Qt::LeftButton);
      QCOMPARE(f->size(), expanded);
      QCOMPARE(f->pos(), destination);
    }
    auto preview = desktop.window("snap-preview");
    QVERIFY(preview->isVisible());
    QCOMPARE(preview->edge, edge);
    pointer(f, QEvent::MouseButtonRelease, destination + local, Qt::LeftButton,
            Qt::NoButton);
    QCOMPARE(controller.state["edge"].toString(), edge);
    QVERIFY(!preview->isVisible());
    QCOMPARE(f->size(),
             Model::floatingSize(controller.state["quotas"].toArray(),
                                 controller.s, edge));
    auto origin = f->pos();
    auto unDock = origin + local;
    pointer(f, QEvent::MouseButtonPress, unDock, Qt::LeftButton,
            Qt::LeftButton);
    QCOMPARE(f->size(), expanded);
    destination = work.topLeft() + QPoint(220, 220);
    pointer(f, QEvent::MouseMove, destination + local, Qt::NoButton,
            Qt::LeftButton);
    pointer(f, QEvent::MouseButtonRelease, destination + local, Qt::LeftButton,
            Qt::NoButton);
    QVERIFY(controller.state["edge"].toString().isEmpty());
    QCOMPARE(f->pos(), destination);
    QCOMPARE(f->size(), expanded);
  }
  void initTestCase() {
    qApp->setStyle(QStyleFactory::create("Fusion"));
    qApp->setStyleSheet(UI::stylesheet());
    QFont f;
    f.setFamilies({"Segoe UI", "Microsoft YaHei"});
    f.setPixelSize(12);
    qApp->setFont(f);
  }
  void settingsBindings() {
    QTemporaryDir dir;
    Controller controller(dir.path(), true);
    controller.start();
    Settings settings(&controller);
    settings.show();
    QTest::qWait(50);
    auto toggle = settings.findChild<Toggle *>("showConcurrency");
    QVERIFY(toggle);
    QTest::mouseClick(toggle, Qt::LeftButton);
    QVERIFY(controller.s["showConcurrency"].toBool());
    settings.setTab(2);
    auto width = settings.findChild<QLineEdit *>("barWidth");
    QVERIFY(width);
    width->setText("1");
    QMetaObject::invokeMethod(width, "editingFinished", Qt::DirectConnection);
    QCOMPARE(controller.s["barWidth"].toInt(), 1);
    controller.command("settings",
                       {{"patch", J{{"fontSize", 20}, {"fontBold", true}}}});
    QCOMPARE(qApp->font().pixelSize(), 12);
    for (auto label : settings.findChildren<QLabel *>())
      QVERIFY(label->font().pixelSize() <= 12);
    settings.close();
    QVERIFY(!settings.isVisible());
    settings.show();
    QCOMPARE(settings.tab, 2);
    settings.setTab(4);
    auto alias = settings.findChild<QLineEdit *>("alias1");
    QVERIFY(alias);
    alias->setText("个人账户");
    QMetaObject::invokeMethod(alias, "editingFinished", Qt::DirectConnection);
    QCOMPARE(controller.s["aliases"].toObject()["1"].toString(),
             QString("个人账户"));
  }
  void sliderKeepsDragging() {
    QTemporaryDir dir;
    Controller controller(dir.path(), true);
    controller.start();
    controller.command("settings", {{"patch", J{{"fadeInactive", true}}}});
    Settings settings(&controller);
    settings.resize(520, 650);
    settings.show();
    QTest::qWait(50);
    auto slider = settings.findChild<QSlider *>("inactiveOpacity");
    QVERIFY(slider);
    QVERIFY(slider->isEnabled());
    QStyleOptionSlider option;
    option.initFrom(slider);
    option.orientation = Qt::Horizontal;
    option.minimum = 20;
    option.maximum = 100;
    option.sliderPosition = slider->value();
    option.sliderValue = slider->value();
    auto handle = slider->style()->subControlRect(
        QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, slider);
    QTest::mousePress(slider, Qt::LeftButton, Qt::NoModifier, handle.center());
    QVERIFY(slider->isSliderDown());
    QTest::mouseMove(slider, QPoint(slider->width() - 10, handle.center().y()),
                     30);
    QCOMPARE(settings.findChild<QSlider *>("inactiveOpacity"), slider);
    QVERIFY(slider->isSliderDown());
    QTest::mouseRelease(slider, Qt::LeftButton, Qt::NoModifier,
                        QPoint(slider->width() - 10, handle.center().y()));
    QVERIFY(!slider->isSliderDown());
    QCOMPARE(controller.s["inactiveOpacity"].toInt(), slider->value());
    QVERIFY(slider->value() > 65);
  }
};
int main(int argc, char **argv) {
  Platform::configureApplication();
  QApplication app(argc, argv);
  UiTests tests;
  return QTest::qExec(&tests, argc, argv);
}
#include "gui_tests.moc"
