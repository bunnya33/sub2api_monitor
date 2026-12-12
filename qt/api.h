#pragma once
#include "model.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <functional>
struct Result {
  QJsonValue value;
  QString error;
  int status = 0;
  bool ok() const { return error.isEmpty(); }
  bool sessionError() const { return status == 401 || status == 403; }
  static Result fail(QString error, int status = 0) {
    Result r;
    r.error = error;
    r.status = status;
    return r;
  }
};
using Done = std::function<void(Result)>;
class Api : public QObject {
  Q_OBJECT
public:
  explicit Api(QString server, QObject *parent = nullptr);
  QString server, username, token;
  void login(QString user, QString password, Done done);
  void snapshot(QString revision, Done done);
  void disconnectViewer(bool revoke);
private:
  QNetworkAccessManager network;
  QSet<QNetworkReply *> pending;
  void raw(QString path, QString method, QJsonValue body, QString bearer,
           Done done, int timeout = 20000);
};
