#include "api.h"
#include <QJsonDocument>
#include <QUrlQuery>
#include <QTimer>
#include <memory>
Api::Api(QString url, QObject *parent)
    : QObject(parent), server(Model::normalizeServer(url)), network(this) {}
void Api::disconnectViewer(bool revoke) {
  const auto copies = pending;
  for (auto r : copies) {
    r->disconnect(this);
    r->abort();
    r->deleteLater();
  }
  pending.clear();
  if (revoke && !token.isEmpty())
    raw("/viewer/logout", "POST", {}, token, [this](Result) { deleteLater(); }, 5000);
  else
    deleteLater();
  token.clear();
}
void Api::raw(QString path, QString method, QJsonValue body, QString bearer,
              Done done, int timeout) {
  QNetworkRequest req{QUrl(server + "/api/v1" + path)};
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                   QNetworkRequest::ManualRedirectPolicy);
  req.setTransferTimeout(timeout);
  req.setRawHeader("Accept", "application/json");
  if (!bearer.isEmpty())
    req.setRawHeader("Authorization", ("Bearer " + bearer).toUtf8());
  QByteArray bytes;
  if (!body.isNull() && !body.isUndefined()) {
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    bytes = QJsonDocument(body.toObject()).toJson(QJsonDocument::Compact);
  }
  auto reply = network.sendCustomRequest(req, method.toUtf8(), bytes);
  pending.insert(reply);
  auto data = std::make_shared<QByteArray>();
  auto timer = new QTimer(reply);
  timer->setSingleShot(true);
  connect(timer, &QTimer::timeout, reply, [reply] {
    reply->setProperty("timedOut", true);
    reply->abort();
  });
  timer->start(timeout);
  connect(reply, &QNetworkReply::readyRead, this, [reply, data] {
    data->append(reply->readAll());
    if (data->size() > 4 * 1024 * 1024) {
      reply->setProperty("tooLarge", true);
      reply->abort();
    }
  });
  connect(
      reply, &QNetworkReply::finished, this, [this, reply, data, done, timer] {
        timer->stop();
        pending.remove(reply);
        data->append(reply->readAll());
        Result result;
        result.status =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QJsonParseError parse;
        auto doc = QJsonDocument::fromJson(*data, &parse);
        auto env = doc.object();
        if (reply->property("tooLarge").toBool())
          result.error = "服务器响应过大";
        else if (reply->property("timedOut").toBool())
          result.error = "请求超时，请检查服务器或网络";
        else if (!result.status)
          result.error = "无法连接服务器，请检查地址、网络或证书";
        else if (result.status < 200 || result.status >= 300) {
          result.error =
              env["message"]
                  .toString(QString("请求失败 (%1)").arg(result.status))
                  .left(300);
        } else if (parse.error != QJsonParseError::NoError || !doc.isObject())
          result.error = "服务器没有返回 JSON，请检查服务器地址";
        else
          result.value = env;
        reply->deleteLater();
        done(result);
      });
}
void Api::login(QString user, QString password, Done done) {
  username = user;
  raw("/viewer/login", "POST", J{{"username", user}, {"password", password}}, {},
      [this, done](Result r) {
        if (r.ok()) {
          auto payload = r.value.toObject();
          if (payload["role"] != "viewer" || payload["token"].toString().isEmpty())
            r = Result::fail("请检查 Radar Server 地址，未收到有效的查看会话");
          else {
            token = payload["token"].toString();
            r.value = QJsonValue();
          }
        }
        done(r);
      });
}
void Api::snapshot(QString revision, Done done) {
  QString path = "/viewer/snapshot";
  if (!revision.isEmpty()) {
    QUrlQuery query;
    query.addQueryItem("after", revision);
    path += "?" + query.toString(QUrl::FullyEncoded);
  }
  raw(path, "GET", {}, token, [done, revision](Result r) {
    if (r.ok()) {
      auto data = r.value.toObject();
      if (data["unchanged"].toBool()) {
        if (revision.isEmpty())
          r = Result::fail("未收到初始快照");
      } else if (data["revision"].toString().isEmpty() ||
                 !data["accounts"].isArray() || !data["updatedAt"].isDouble() ||
                 !data["intervalSeconds"].isDouble()) {
        r = Result::fail("Radar Server 快照格式无效");
      } else {
        A list;
        for (auto v : data["accounts"].toArray()) {
          auto raw = v.toObject();
          if (raw["id"].toInt() <= 0 || !raw["name"].isString()) {
            done(Result::fail("账号快照格式无效"));
            return;
          }
          list.append(Model::account(raw));
        }
        data["accounts"] = list;
        r.value = data;
      }
    }
    done(r);
  }, 35000);
}
