#pragma once
#include "api.h"
#include <QDir>
#include <QPointer>
#include <QTimer>
class Controller : public QObject {
  Q_OBJECT
public:
  Controller(QString directory, bool test, QObject *parent = nullptr);
  J state, s;
  QString directory;
  bool testMode, hovered = false;
  void start();
  void command(QString action, J args = {}, Done done = {});
  void publish();
  void position(J position);
  void setHovered(bool inside);
  void save();
signals:
  void changed();
  void showWindow(QString surface);
  void notice(QString title, QString message);
  void quitRequested();

private:
  QPointer<Api> api;
  int epoch = 0;
  QString revision;
  bool needsSelection = false;
  int reconnectMs = 1000;
  QTimer timer;
  qint64 nextRotation = 0, nextUpdate = 0;
  QString downloadPath;
  J updateAsset;
  QNetworkAccessManager updates;
  void demo();
  void tick();
  void patch(J patch, Done done);
  void login(J input, Done done);
  void follow(Done done = {});
  void selectQuotas();
  void logout();
  void persist();
  void failed(Result result);
  void checkUpdates(bool manual, Done done = {});
  void updateAction(Done done);
  void downloadUpdate(Done done);
};
