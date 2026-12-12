#include "controller.h"
#include "platform.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QVersionNumber>
#include <windows.h>
namespace {
void finish(Done done, Result result = {}) {
  if (done)
    done(result);
}
bool write(const QString &path, QByteArray data) {
  QSaveFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(data) == data.size() &&
         file.commit();
}
J read(const QString &path) {
  QFile f(path);
  return f.open(QIODevice::ReadOnly)
             ? QJsonDocument::fromJson(f.readAll()).object()
             : J{};
}
} // namespace
Controller::Controller(QString path, bool test, QObject *parent)
    : QObject(parent), directory(path), testMode(test), updates(this) {
  QDir().mkpath(directory);
}
void Controller::start() {
  J config = read(directory + "/settings.json");
  if (config.isEmpty() && !testMode) {
    for (auto name : {"sub2api-radar", "sub2api-quota-monitor",
                      "Sub2API Quota Monitor", "sub2api-radar-flutter"}) {
      QString path = qEnvironmentVariable("APPDATA") + "/" + name;
      if (!QFile::exists(path + "/settings.json"))
        continue;
      config = read(path + "/settings.json");
      QFile::copy(path + "/custom.ttf", directory + "/custom.ttf");
      break;
    }
  }
  J raw = config["settings"].toObject();
  if (config["layoutVersion"] != 3 && raw["topWidth"] == 178)
    raw["topWidth"] = 160;
  if (config["paletteVersion"] != 2) {
    for (const auto &pair : QMap<QString, QString>{{"normalColor", "#83cbaa"},
                                                   {"warningColor", "#ffa600"},
                                                   {"criticalColor", "#ed9c98"}}
                                .asKeyValueRange())
      if (raw[pair.first] == pair.second)
        raw[pair.first] = Model::defaults()[pair.first];
  }
  s = Model::settings(raw);
  state = {
      {"settings", s},
      {"connection",
       J{{"status", s["demo"].toBool() ? "demo" : "disconnected"},
         {"server", config["radarServer"]},
         {"username", config["viewer"]},
         {"message", s["demo"].toBool() ? "演示数据" : "未登录"}}},
      {"available", A{}},
      {"quotas", A{}},
      {"busy", false},
      {"lastRefresh", QJsonValue()},
      {"intervalSeconds", QJsonValue()},
      {"edge", config["position"].toObject()["edge"]},
      {"position", config["position"]},
      {"rotatingIndex", 0},
      {"rotatingPeriod", "five"},
      {"visible", true},
      {"update", J{{"status", "idle"}, {"checking", false}, {"progress", 0}}},
      {"fontPath", directory + "/custom.ttf"}};
  if (s["demo"].toBool())
    demo();
  publish();
  connect(&timer, &QTimer::timeout, this, &Controller::tick);
  timer.start(500);
  if (!testMode) {
    auto startupError = Platform::autoStart(s["autoStart"].toBool(), false);
    if (!startupError.isEmpty())
      state["error"] = startupError;
    checkUpdates(false);
    if (!s["demo"].toBool()) {
      QFile f(directory + "/viewer.dpapi");
      if (!s["rememberSession"].toBool() || !f.open(QIODevice::ReadOnly)) {
        emit showWindow("settings");
        return;
      }
      QString error;
      auto saved =
          QJsonDocument::fromJson(Platform::unprotect(f.readAll(), &error))
              .object();
      const auto url = Model::normalizeServer(saved["server"].toString());
      if (url.isEmpty() || !error.isEmpty() || saved["token"].toString().isEmpty() ||
          saved["username"].toString().isEmpty()) {
        emit showWindow("settings");
        return;
      }
      ++epoch;
      needsSelection = config["awaitingInitialSelection"].toBool();
      api = new Api(url, this);
      api->username = saved["username"].toString();
      api->token = saved["token"].toString();
      state["connection"] = J{{"status", "authenticating"},
                              {"server", url}, {"username", api->username},
                              {"message", "正在恢复查看会话"}};
      state["busy"] = true;
      publish();
      follow();
    }
  }
}
void Controller::save() {
  auto c = state["connection"].toObject();
  if (!write(directory + "/settings.json",
             QJsonDocument(J{{"settings", s},
                             {"radarServer", c["server"]},
                             {"viewer", c["username"]},
                             {"awaitingInitialSelection", needsSelection},
                             {"position", state["position"]},
                             {"layoutVersion", 3},
                             {"paletteVersion", 2}})
                 .toJson(QJsonDocument::Compact)))
    state["error"] = "设置保存失败";
}
void Controller::publish() {
  state["settings"] = s;
  state["collapsed"] =
      !state["edge"].toString().isEmpty() && s["autoCollapse"].toBool();
  auto size = Model::floatingSize(state["quotas"].toArray(), s,
                                  state["edge"].toString()),
       expanded = Model::floatingSize(state["quotas"].toArray(), s);
  state["floatingSize"] = J{{"width", size.width()}, {"height", size.height()}};
  state["expandedSize"] =
      J{{"width", expanded.width()}, {"height", expanded.height()}};
  state["detailHeight"] = Model::detailHeight(state["quotas"].toArray(), s);
  emit changed();
}
void Controller::demo() {
  auto list = Model::demo();
  state["available"] = list;
  A selected;
  for (auto a : list)
    if (s["selectedIds"].toArray().contains(a.toObject()["id"]))
      selected.append(a);
  state["quotas"] = selected;
  auto c = state["connection"].toObject();
  c["status"] = "demo";
  c["message"] = "演示数据";
  state["connection"] = c;
  state["lastRefresh"] = double(Model::now());
  state["error"] = QJsonValue();
}
void Controller::tick() {
  auto at = Model::now();
  if (!testMode && at >= nextUpdate)
    checkUpdates(false);
  if (!state["edge"].toString().isEmpty() && s["autoCollapse"].toBool() &&
      !hovered && at >= nextRotation) {
    int count = std::max(
            1, int(Model::aggregate(state["quotas"].toArray(), s).size())),
        index = (state["rotatingIndex"].toInt() + 1) % count;
    state["rotatingIndex"] = index;
    if (!index)
      state["rotatingPeriod"] =
          state["rotatingPeriod"] == "five" ? "seven" : "five";
    nextRotation = at + s["rotateSeconds"].toInt() * 1000;
    publish();
  }
}
void Controller::position(J p) {
  state["position"] = p;
  state["edge"] = p["edge"];
  nextRotation = Model::now() + s["rotateSeconds"].toInt() * 1000;
  save();
  publish();
}
void Controller::setHovered(bool inside) {
  hovered = inside;
  nextRotation = Model::now() + s["rotateSeconds"].toInt() * 1000;
}
void Controller::persist() {
  const auto path = directory + "/viewer.dpapi";
  if (!api || !s["rememberSession"].toBool() || api->token.isEmpty()) {
    QFile::remove(path);
    return;
  }
  J saved{{"server",api->server},{"username",api->username},{"token",api->token}};
  QString error;
  auto encrypted = Platform::protect(
      QJsonDocument(saved).toJson(QJsonDocument::Compact), &error);
  if (!error.isEmpty() || !write(path, encrypted))
    state["error"] = "无法加密保存查看会话";
}
void Controller::logout() {
  ++epoch;
  if (api) {
    api->disconnectViewer(true);
    api = nullptr;
  }
  revision.clear();
  reconnectMs = 1000;
  needsSelection = false;
  state["busy"] = false;
  s["demo"] = false;
  persist();
  auto c = state["connection"].toObject();
  c["status"] = "disconnected";
  c["message"] = "未登录";
  state["connection"] = c;
  state["available"] = A{};
  state["quotas"] = A{};
  state["lastRefresh"] = QJsonValue();
  state["intervalSeconds"] = QJsonValue();
  state["error"] = QJsonValue();
  save();
  publish();
}
void Controller::failed(Result r) {
  ++epoch;
  if (api) {
    api->disconnectViewer(false);
    api = nullptr;
  }
  persist();
  state["busy"] = false;
  state["error"] = r.error;
  state["available"] = A{};
  state["quotas"] = A{};
  state["lastRefresh"] = QJsonValue();
  state["intervalSeconds"] = QJsonValue();
  auto c = state["connection"].toObject();
  c["status"] = "error";
  c["message"] = r.error;
  state["connection"] = c;
  publish();
}
void Controller::login(J input, Done done) {
  auto server = Model::normalizeServer(input["server"].toString()),
       user = input["username"].toString().trimmed(),
       password = input["password"].toString();
  if (server.isEmpty()) {
    finish(done, Result::fail("请输入 Radar Server 的 HTTPS 地址，本机可使用 HTTP"));
    return;
  }
  if (user.isEmpty() || password.isEmpty()) {
    finish(done, Result::fail("请填写查看账号和密码"));
    return;
  }
  const auto previous = state["connection"].toObject();
  const bool same = previous["server"] == server && previous["username"] == user;
  logout();
  if (!same) {
    s["selectedIds"] = A{};
    s["aliases"] = J{};
  }
  needsSelection = !same || s["selectedIds"].toArray().isEmpty();
  state["connection"] = J{{"status","authenticating"},{"server",server},
                          {"username",user},{"message","正在登录 Radar Server"}};
  state["busy"] = true;
  api = new Api(server, this);
  save();
  publish();
  api->login(user, password, [this, generation=epoch, done](Result r) {
    if (generation != epoch) {
      finish(done, Result::fail("会话已切换"));
      return;
    }
    if (!r.ok()) {
      failed(r);
      finish(done, r);
      return;
    }
    persist();
    follow(done);
  });
}
void Controller::selectQuotas() {
  A output;
  for (auto a : state["available"].toArray())
    if (s["selectedIds"].toArray().contains(a.toObject()["id"]))
      output.append(a);
  state["quotas"] = output;
}
void Controller::follow(Done done) {
  // One outstanding read per session. Only the server's scheduler contacts sub2api.
  api->snapshot(revision, [this, generation=epoch, done](Result r) {
    if (generation != epoch)
      return;
    state["busy"] = false;
    auto con = state["connection"].toObject();
    auto data = r.value.toObject();
    int delay = 0;
    if (!r.ok()) {
      if (r.sessionError() || r.status == 404) {
        failed(r);
        finish(done, r);
        emit showWindow("settings");
        return;
      }
      con["status"] = "reconnecting";
      con["message"] = "连接中断，正在重连";
      state["error"] = r.error;
      delay = reconnectMs;
      reconnectMs = std::min(30000, reconnectMs * 2);
      revision.clear();
    } else if (!data["unchanged"].toBool()) {
      reconnectMs = 1000;
      revision = data["revision"].toString();
      con["status"] = "connected";
      const A list = data["accounts"].toArray();
      state["available"] = list;
      state["intervalSeconds"] = data["intervalSeconds"];
      const bool ready = data["updatedAt"].toDouble() > 0;
      state["lastRefresh"] = ready ? data["updatedAt"] : QJsonValue();
      bool partial = false;
      for (auto item : list) {
        auto a = item.toObject();
        partial |= a["error"].isString() || a["resetCreditsError"].isString();
      }
      const QString status = !ready && !list.isEmpty() ? "采集失败" :
          !ready ? "等待服务端采集" :
          data["stale"].toBool() ? "采集失败 · 缓存" :
          partial ? "部分数据未更新" : list.isEmpty() ? "暂无授权账号" : "只读 · 已同步";
      con["message"] = status;
      state["error"] = data["stale"].toBool() || partial ? QJsonValue(status) : QJsonValue();
      if (needsSelection && !list.isEmpty()) {
        A ids;
        for (auto item : list) {
          ids.append(item.toObject()["id"]);
          if (ids.size() >= 100)
            break;
        }
        s["selectedIds"] = ids;
        needsSelection = false;
        state["connection"] = con;
        save();
      }
      selectQuotas();
    }
    if (!data["unchanged"].toBool()) {
      state["connection"] = con;
      publish();
    }
    finish(done, r.ok() ? Result{} : r);
    QTimer::singleShot(delay, this, [this, generation] {
      if (generation == epoch && api)
        follow();
    });
  });
}
void Controller::patch(J patch, Done done) {
  bool oldDemo = s["demo"].toBool();
  J next = s;
  for (auto i = patch.begin(); i != patch.end(); ++i)
    next[i.key()] = i.value();
  next = Model::settings(next);
  if (oldDemo != next["demo"].toBool()) {
    logout();
    s = next;
    if (s["demo"].toBool()) {
      s["selectedIds"] = A{1, 2};
      demo();
    }
  } else
    s = next;
  if (patch.contains("autoStart")) {
    auto e = Platform::autoStart(s["autoStart"].toBool(), testMode);
    if (!e.isEmpty()) {
      finish(done, Result::fail(e));
      return;
    }
  }
  if (patch.contains("rememberSession"))
    persist();
  if (patch.contains("selectedIds")) {
    needsSelection = false;
    selectQuotas();
  }
  if (patch.contains("updateCheckMinutes"))
    nextUpdate = Model::now() + qint64(s["updateCheckMinutes"].toInt()) * 60000;
  save();
  publish();
  finish(done);
}
void Controller::command(QString action, J args, Done done) {
  if (action == "settings") {
    patch(args["patch"].toObject(), done);
    return;
  }
  if (action == "login") {
    login(args, done);
    return;
  }
  if (action == "logout")
    logout();
  else if (action == "refresh") {
    // The isolated UI harness can refresh demo data without starting a network request.
    if (s["demo"].toBool()) {
      demo();
      publish();
    }
  } else if (action == "visibility") {
    state["visible"] = !state["visible"].toBool();
    publish();
  } else if (action == "fontImport") {
    auto path = QFileDialog::getOpenFileName(nullptr, "导入 TTF 字体", {},
                                             "TrueType 字体 (*.ttf)");
    if (path.isEmpty()) {
      finish(done, Result::fail("已取消导入"));
      return;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 20 * 1024 * 1024 ||
        !path.endsWith(".ttf", Qt::CaseInsensitive)) {
      finish(done, Result::fail("请选择有效的 TTF 字体（不超过 20 MB）"));
      return;
    }
    auto bytes = f.readAll();
    int fid = QFontDatabase::addApplicationFontFromData(bytes);
    if (fid < 0) {
      finish(done, Result::fail("无法读取该 TTF 字体"));
      return;
    }
    QFontDatabase::removeApplicationFont(fid);
    if (!write(directory + "/custom.ttf", bytes)) {
      finish(done, Result::fail("字体保存失败"));
      return;
    }
    s["fontName"] = QFileInfo(path).fileName();
    state["fontRevision"] = double(Model::now());
    save();
    publish();
  } else if (action == "fontRemove") {
    QFile::remove(directory + "/custom.ttf");
    s["fontName"] = "";
    state["fontRevision"] = double(Model::now());
    save();
    publish();
  } else if (action == "checkUpdates") {
    checkUpdates(true, done);
    return;
  } else if (action == "update") {
    updateAction(done);
    return;
  } else if (action == "quit") {
    save();
    emit quitRequested();
  }
  finish(done);
}
void Controller::checkUpdates(bool manual, Done done) {
  auto u = state["update"].toObject();
  if (u["checking"].toBool() ||
      QStringList{"downloading", "downloaded"}.contains(
          u["status"].toString())) {
    finish(done);
    return;
  }
  u["checking"] = true;
  u["error"] = QJsonValue();
  state["update"] = u;
  nextUpdate = Model::now() + qint64(s["updateCheckMinutes"].toInt()) * 60000;
  publish();
  QNetworkRequest req{QUrl(
      QString(Model::homepage)
          .replace("https://github.com/", "https://api.github.com/repos/") +
      "/releases/latest")};
  req.setRawHeader("User-Agent", "Sub2API-Radar-Qt/" + Model::version.toUtf8());
  req.setTransferTimeout(20000);
  auto reply = updates.get(req);
  QTimer::singleShot(20000, reply, [reply] {
    if (!reply->isFinished())
      reply->abort();
  });
  connect(reply, &QNetworkReply::finished, this, [this, reply, manual, done] {
    auto u = state["update"].toObject();
    u["checking"] = false;
    Result result;
    auto data = reply->readAll();
    auto release = QJsonDocument::fromJson(data).object();
    QString version = release["tag_name"].toString();
    version.remove(QRegularExpression("^v"));
    if (reply->error() != QNetworkReply::NoError ||
        !QRegularExpression("^\\d+\\.\\d+\\.\\d+$").match(version).hasMatch())
      result = Result::fail(
          QString("检查更新失败 (%1)")
              .arg(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute)
                       .toInt()));
    else {
      J asset;
      for (auto v : release["assets"].toArray()) {
        auto a = v.toObject();
        if (a["name"] == "Sub2API-Radar-Qt-Setup-" + version + ".exe")
          asset = a;
      }
      if (!asset.isEmpty() &&
          Model::compareVersion(version, Model::version) > 0 &&
          QRegularExpression("^sha256:[0-9a-f]{64}$")
              .match(asset["digest"].toString())
              .hasMatch() &&
          asset["size"].toDouble() > 0 &&
          asset["size"].toDouble() < 536870912) {
        updateAsset = asset;
        u["status"] = "available";
        u["version"] = version;
      } else {
        u["status"] = "idle";
        u["version"] = QJsonValue();
        if (manual)
          emit notice("检查更新", "当前没有可安装的 Qt 新版本");
      }
    }
    if (!result.ok()) {
      u["error"] = result.error;
      if (manual)
        emit notice("检查更新", result.error);
    }
    state["update"] = u;
    reply->deleteLater();
    publish();
    finish(done, result);
  });
}
void Controller::updateAction(Done done) {
  auto u = state["update"].toObject();
  auto status = u["status"].toString(), version = u["version"].toString();
  if (status == "idle") {
    checkUpdates(true, done);
    return;
  }
  if (status == "downloading") {
    finish(done);
    return;
  }
  bool install = status == "downloaded";
  if (!Platform::message(
          nullptr, Model::name + " · 更新",
          QString(install ? "重启并安装 v%1？" : "下载更新到 v%1？")
              .arg(version),
          true, install ? "重启安装" : "下载更新",
          install ? "应用将退出，安装完成后重新启动。"
                  : "确认后下载更新，下载完成后由你选择重启安装。")) {
    finish(done);
    return;
  }
  if (install) {
    auto expected =
        QDir(directory + "/updates")
            .absoluteFilePath("Sub2API-Radar-Qt-Setup-" + version + ".exe");
    if (testMode ||
        QFileInfo(downloadPath).canonicalFilePath() !=
            QFileInfo(expected).canonicalFilePath() ||
        !QFileInfo::exists(downloadPath)) {
      finish(done, Result::fail("安装包路径无效"));
      return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(downloadPath))) {
      finish(done, Result::fail("无法启动更新安装程序"));
      return;
    }
    save();
    emit quitRequested();
    finish(done);
  } else
    downloadUpdate(done);
}
void Controller::downloadUpdate(Done done) {
  QUrl url(updateAsset["browser_download_url"].toString());
  if (url.scheme() != "https" || url.host() != "github.com") {
    finish(done, Result::fail("更新地址无效"));
    return;
  }
  auto u = state["update"].toObject();
  u["status"] = "downloading";
  u["progress"] = 0;
  u["error"] = QJsonValue();
  state["update"] = u;
  publish();
  QDir().mkpath(directory + "/updates");
  downloadPath = directory + "/updates/" + updateAsset["name"].toString();
  auto sink = std::make_shared<QSaveFile>(downloadPath);
  if (!sink->open(QIODevice::WriteOnly)) {
    u["status"] = "available";
    u["error"] = "无法保存安装包";
    state["update"] = u;
    publish();
    finish(done, Result::fail("无法保存安装包"));
    return;
  }
  auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
  auto count = std::make_shared<qint64>(0);
  qint64 expected = qint64(updateAsset["size"].toDouble());
  QNetworkRequest req(url);
  req.setTransferTimeout(30000);
  auto reply = updates.get(req);
  auto consume = [reply, sink, hash, count, expected] {
    auto b = reply->readAll();
    *count += b.size();
    if (*count > expected || sink->write(b) != b.size()) {
      reply->setProperty("invalid", true);
      reply->abort();
      return;
    }
    hash->addData(b);
  };
  connect(reply, &QNetworkReply::readyRead, this, consume);
  connect(reply, &QNetworkReply::downloadProgress, this,
          [this](qint64 received, qint64 total) {
            auto u = state["update"].toObject();
            int progress =
                total > 0 ? int(std::min<qint64>(100, received * 100 / total))
                          : 0;
            if (u["progress"] != progress) {
              u["progress"] = progress;
              state["update"] = u;
              publish();
            }
          });
  connect(
      reply, &QNetworkReply::finished, this,
      [this, reply, sink, hash, count, expected, consume, done] {
        consume();
        bool ok = reply->error() == QNetworkReply::NoError &&
                  !reply->property("invalid").toBool() && *count == expected &&
                  "sha256:" + QString::fromLatin1(hash->result().toHex()) ==
                      updateAsset["digest"].toString();
        if (ok)
          ok = sink->commit();
        else
          sink->cancelWriting();
        auto u = state["update"].toObject();
        u["status"] = ok ? "downloaded" : "available";
        u["progress"] = ok ? 100 : 0;
        u["error"] = ok ? QJsonValue() : QJsonValue("下载或校验失败，请重试");
        state["update"] = u;
        reply->deleteLater();
        publish();
        finish(done, ok ? Result{} : Result::fail("下载或校验失败，请重试"));
      });
}
