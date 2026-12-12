#include <windows.h>

#pragma once
#include "ui.h"
#include <QAbstractNativeEventFilter>
#include <QFile>
#include <QMap>
#include <shellapi.h>
class Desktop : public QObject, public QAbstractNativeEventFilter {
  Q_OBJECT
public:
  Desktop(Controller *c);
  ~Desktop();
  Controller *c;
  Frame *window(QString role);
  void show(QString role);
  void hide(QString role);
  void sync();
  J inspect();
  bool nativeEventFilter(const QByteArray &, void *, qintptr *) override;

private:
  QMap<QString, Frame *> windows;
  HWND host = nullptr;
  NOTIFYICONDATAW tray{};
  HICON icon = nullptr, badge = nullptr;
  QList<HWINEVENTHOOK> hooks;
  QTimer hoverOpen, hoverClose, repairTimer, harness;
  bool dragging = false, menu = false, repairing = false, shuttingDown = false;
  QPoint offset;
  QString candidate, lastRequest, fontKey;
  int fontId = -1;
  A menuItems;
  QStringList events;
  UINT taskbarCreated = 0;
  static Desktop *instance;
  static LRESULT CALLBACK hostProc(HWND, UINT, WPARAM, LPARAM);
  static void CALLBACK winEvent(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD,
                                DWORD);
  void popup();
  void hover(QString role, bool inside);
  void startDrag(QPoint point);
  void moveDrag(QPoint point);
  void finishDrag(QString reason);
  void applyFont();
  void placeDetail();
  void repair(QString reason = {});
  void log(QString kind, J data = {});
  void testRequest();
  void testNative(J args, Done done);
  void reply(QString id, Result result, int attempt = 0);
};
