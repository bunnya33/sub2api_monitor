#include "model.h"
#include <QRegularExpression>
#include <QHostAddress>
#include <QUrl>
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace Model {
qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }
qint64 date(QJsonValue v) {
  if (v.isDouble())
    return qint64(v.toDouble());
  if (!v.isString())
    return 0;
  auto d = QDateTime::fromString(v.toString(), Qt::ISODateWithMs);
  if (!d.isValid())
    d = QDateTime::fromString(v.toString(), Qt::ISODate);
  return d.isValid() ? d.toMSecsSinceEpoch() : 0;
}
QString time(QJsonValue v) {
  auto n = date(v);
  return n ? QDateTime::fromMSecsSinceEpoch(n).toString("yyyy/M/d HH:mm:ss")
           : "--";
}
J defaults() {
  return {{"metric", "used"},
          {"showFive", true},
          {"showSeven", true},
          {"aggregateAccounts", false},
          {"showAggregateName", false},
          {"showIndividualNames", true},
          {"showResetCount", true},
          {"showResetExpiry", true},
          {"showConcurrency", false},
          {"autoCollapse", true},
          {"summary", "rotate"},
          {"barWidth", 68},
          {"nameWidth", 62},
          {"topWidth", 160},
          {"sideWidth", 64},
          {"concurrencyWidth", 36},
          {"autoStart", true},
          {"rotateSeconds", 4},
          {"updateCheckMinutes", 10},
          {"fadeInactive", true},
          {"inactiveOpacity", 65},
          {"normalColor", "#22c55e"},
          {"warningColor", "#f59e0b"},
          {"criticalColor", "#ef4444"},
          {"textOutline", false},
          {"fontSize", 12},
          {"countdownFontSize", 8},
          {"fontBold", false},
          {"fontName", ""},
          {"rememberSession", true},
          {"selectedIds", A{1, 2}},
          {"aliases", J{}},
          {"demo", true}};
}
J settings(const J &raw) {
  J s = defaults();
  for (auto i = s.begin(); i != s.end(); ++i) {
    auto v = raw.value(i.key());
    QJsonValue d = i.value();
    if (v.type() != d.type())
      continue;
    if (d.isDouble()) {
      double n = v.toDouble();
      if (!std::isfinite(n) || n <= 0 || n != floor(n) || n > 2147483647)
        continue;
    }
    if (d.isArray() || d.isObject())
      continue;
    i.value() = v;
  }
  const QMap<QString, QPair<int, int>> ranges{
      {"fontSize", {10, 20}},
      {"rotateSeconds", {2, 60}},
      {"updateCheckMinutes", {1, 10080}},
      {"inactiveOpacity", {20, 100}}};
  for (auto i = ranges.begin(); i != ranges.end(); ++i)
    s[i.key()] =
        std::clamp(s[i.key()].toInt(), i.value().first, i.value().second);
  for (auto key : {"normalColor", "warningColor", "criticalColor"})
    if (!QRegularExpression("^#[0-9a-fA-F]{6}$")
             .match(s[key].toString())
             .hasMatch())
      s[key] = defaults()[key];
  if (!QStringList{"used", "remaining"}.contains(s["metric"].toString()))
    s["metric"] = "used";
  if (!QStringList{"five", "seven", "rotate"}.contains(s["summary"].toString()))
    s["summary"] = "rotate";
  if (raw["selectedIds"].isArray()) {
    A ids;
    for (auto v : raw["selectedIds"].toArray())
      if (v.isDouble() && v.toInt() > 0 && !ids.contains(v) && ids.size() < 100)
        ids.append(v);
    s["selectedIds"] = ids;
  }
  J aliases;
  const J input = raw["aliases"].toObject();
  for (auto i = input.begin(); i != input.end(); ++i)
    if (i.value().isString())
      aliases[i.key()] = i.value().toString().left(40);
  s["aliases"] = aliases;
  return s;
}
bool five(const J &a) {
  QString p = a["planType"].toString().toLower().remove(
      QRegularExpression("[^a-z0-9]"));
  return !QRegularExpression("^(?:(?:chatgpt)?pro(?:lite|100|200|\\d+x)?|\\d+xpro|(?:"
                             "claude)?max(?:\\d+x)?)$")
              .match(p)
              .hasMatch() &&
         !QStringList{"selfservebusinessprolite", "enterprise", "ultra", "free"}
              .contains(p);
}
bool credits(const J &a) {
  return a["platform"] == "openai" && a["type"] == "oauth";
}
bool names(const J &s) {
  return s[s["aggregateAccounts"].toBool() ? "showAggregateName"
                                           : "showIndividualNames"]
      .toBool();
}
QStringList periods(const J &a, const J &s, bool all) {
  QStringList ps;
  if ((all || s["showFive"].toBool()) && five(a))
    ps << "five";
  if (all || s["showSeven"].toBool())
    ps << "seven";
  return ps;
}
QString summary(const J &a, const J &s, const QString &rotating) {
  auto ps = periods(a, s);
  auto p = s["summary"] == "rotate" ? rotating : s["summary"].toString();
  return ps.isEmpty() ? QString() : ps.contains(p) ? p : ps.first();
}
QString alias(const J &a, const J &s) {
  auto value = s["aliases"]
                   .toObject()[QString::number(a["id"].toInt())]
                   .toString()
                   .trimmed();
  return value.isEmpty() ? a["name"].toString() : value;
}
QString shortName(const J &a, const J &s, int index) {
  if (a.contains("members"))
    return "合计";
  if (alias(a, s) != a["name"].toString() || a["name"].toString().size() <= 3)
    return alias(a, s);
  return (a["platform"] == "anthropic" ? "C"
          : a["platform"] == "openai"  ? "O"
                                       : "A") +
         QString::number(index + 1);
}
QString platform(const QString &p) {
  return p == "anthropic" ? "Claude" : p == "openai" ? "OpenAI" : p;
}
QString subscription(const J &a) {
  auto p = a["planType"].toString().trimmed();
  const auto key = p.toLower().remove(QRegularExpression("[\\s_-]+"));
  if (a["platform"] == "openai") {
    static const QMap<QString, QString> plans{
      {"pro", "Pro 200"}, {"chatgptpro", "Pro 200"}, {"pro200", "Pro 200"},
      {"chatgptpro200","Pro 200"}, {"pro20x","Pro 200"}, {"20xpro","Pro 200"},
      {"chatgptpro20x","Pro 200"}, {"prolite", "Pro 100"}, {"chatgptprolite", "Pro 100"},
      {"pro100","Pro 100"}, {"chatgptpro100","Pro 100"}, {"pro5x","Pro 100"},
      {"5xpro","Pro 100"}, {"chatgptpro5x","Pro 100"},
      {"team", "Business Standard"}, {"teamstandard", "Business Standard"},
      {"selfservebusinessprolite", "Business Premium"}};
    if (plans.contains(key))
      return plans.value(key);
  }
  if (p.isEmpty())
    return "--";
  p = p.trimmed().toLower().replace('_', ' ');
  QRegularExpression re(
      "\\b(plus|pro|max|free|team|business|enterprise|ultra)\\b");
  auto it = re.globalMatch(p);
  while (it.hasNext()) {
    auto m = it.next();
    p[m.capturedStart()] = p[m.capturedStart()].toUpper();
  }
  return p;
}
QString creditText(const J &a) {
  auto c = a["resetCredits"].toObject();
  return !credits(a) || (!c.isEmpty() && c["available"].toInt() == 0)
             ? "无重置卡"
         : c.isEmpty() ? "--"
                       : QString::number(c["available"].toInt()) + " 次";
}
QString countdown(QJsonValue reset, qint64 at) {
  auto d = date(reset);
  if (!d)
    return "--";
  auto ms = std::max<qint64>(0, d - (at ? at : now())),
       seconds = (ms + 999) / 1000;
  if (ms < 60000)
    return QString::number(std::min<qint64>(59, seconds)) + "s";
  if (seconds >= 86400) {
    auto h = seconds % 86400 / 3600;
    return QString::number(seconds / 86400) + "d" +
           (h ? QString::number(h) + "h" : "");
  }
  if (seconds >= 3600) {
    auto m = seconds % 3600 / 60;
    return QString::number(seconds / 3600) + "h" +
           (m ? QString::number(m) + "m" : "");
  }
  return QString::number(seconds / 60) + "m";
}
double metric(double used, const J &s) {
  return std::clamp(s["metric"] == "remaining" ? 100 - used : used, 0., 100.);
}
QString severity(double used, const J &s) {
  return s["metric"] == "remaining" ? (metric(used, s) <= 20   ? "critical"
                                       : metric(used, s) <= 50 ? "warning"
                                                               : "normal")
                                    : (used >= 90   ? "critical"
                                       : used >= 75 ? "warning"
                                                    : "normal");
}
QColor color(double used, const J &s) {
  return QColor(s[severity(used, s) + "Color"].toString());
}
double luminance(QColor c) {
  auto f = [](double x) {
    return x <= .04045 ? x / 12.92 : pow((x + .055) / 1.055, 2.4);
  };
  return .2126 * f(c.redF()) + .7152 * f(c.greenF()) + .0722 * f(c.blueF());
}
QColor textInk(QColor c) {
  double bg = luminance(c), low = 0, high = 1;
  bool dark = bg >= .18;
  auto tone = [=](double p) {
    auto ch = [=](int x) { return qRound(dark ? x * p : x + (255 - x) * p); };
    return QColor(ch(c.red()), ch(c.green()), ch(c.blue()));
  };
  for (int i = 0; i < 12; i++) {
    double mid = (low + high) / 2, fg = luminance(tone(mid));
    if (((dark ? (bg + .05) / (fg + .05) : (fg + .05) / (bg + .05)) >= 4.5) ==
        dark)
      low = mid;
    else
      high = mid;
  }
  return tone(dark ? low : high);
}
A aggregate(const A &list, const J &s) {
  if (!s["aggregateAccounts"].toBool() || list.isEmpty())
    return list;
  A eligible;
  bool active = true;
  for (auto v : list) {
    if (five(v.toObject()))
      eligible.append(v);
    if (v.toObject()["status"] != "active")
      active = false;
  }
  auto mean = [](const A &items, const QString &key) -> QJsonValue {
    if (items.isEmpty())
      return {};
    double sum = 0;
    for (auto v : items) {
      auto w = v.toObject()[key].toObject();
      if (!w["used"].isDouble())
        return {};
      sum += w["used"].toDouble();
    }
    return J{{"used", sum / items.size()}, {"resetsAt", QJsonValue()}};
  };
  auto total = [&](const QString &key) -> QJsonValue {
    double n = 0;
    for (auto v : list) {
      auto x = v.toObject()[key];
      if (!x.isDouble())
        return {};
      n += x.toDouble();
    }
    return n;
  };
  return A{J{{"id", -1},
             {"name", QString("合计·%1").arg(list.size())},
             {"platform", "aggregate"},
             {"type", "aggregate"},
             {"status", active ? "active" : "mixed"},
             {"planType", (eligible.isEmpty() ? list.first() : eligible.first())
                              .toObject()["planType"]},
             {"five", mean(eligible, "five")},
             {"seven", mean(list, "seven")},
             {"members", list},
             {"currentConcurrency", total("currentConcurrency")},
             {"concurrency", total("concurrency")}}};
}
QSize floatingSize(const A &accounts, const J &s, QString edge) {
  if (!edge.isEmpty() && s["autoCollapse"].toBool()) {
    if (edge == "top" || edge == "bottom")
      return {s["topWidth"].toInt(), 32};
    return {s["sideWidth"].toInt(),
            14 + (names(s) ? 16 : 0) + 22 +
                (s["showConcurrency"].toBool() ? 26 : 0)};
  }
  auto list = aggregate(accounts, s);
  int n = 0;
  for (auto a : list)
    n = std::max(n, int(periods(a.toObject(), s).size()));
  qint64 w =
      14 + (names(s) ? qint64(s["nameWidth"].toInt()) + 6 : 0) +
      qint64(s["barWidth"].toInt()) * n + std::max(0, n - 1) * 6 +
      (s["showConcurrency"].toBool() ? qint64(s["concurrencyWidth"].toInt()) + 6
                                     : 0);
  return {int(std::min<qint64>(16777215, w)),
          14 + std::max(1, int(list.size())) * 22 +
              std::max(0, int(list.size()) - 1) * 6};
}
bool showExpiry(const J &a) {
  return date(a["subscriptionExpiresAt"]) > 0 && subscription(a) != "Free";
}
QStringList stats(const J &a, const QString &period) {
  const auto w = a[period].toObject();
  const auto values = w["stats"].toObject();
  const auto requests = values["requests"].toInteger();
  const auto tokens = values["tokens"].toInteger();
  if (requests <= 0 && tokens <= 0)
    return {};
  auto compact = [](qint64 n, bool billions) {
    if (billions && n >= 1000000000)
      return QString::number(n/1e9, 'f', 1) + "B";
    if (n >= 1000000)
      return QString::number(n/1e6, 'f', 1) + "M";
    if (n >= 1000)
      return QString::number(n/1e3, 'f', 1) + "K";
    return QString::number(n);
  };
  QStringList labels{compact(requests,false) + " req",compact(tokens,true)};
  const double cost = values["cost"].toDouble(), used = w["used"].toDouble();
  if (values["cost"].isDouble())
    labels << "A $" + QString::number(cost, 'f', 2);
  if (values["user_cost"].isDouble())
    labels << "U $" + QString::number(values["user_cost"].toDouble(), 'f', 2);
  if (period=="seven" && credits(a) && cost>0 && used>0 && std::isfinite(cost*100/used))
    labels << "预计总费用 $" + QString::number(cost*100/used, 'f', 2);
  return labels;
}
int detailHeight(const A &accounts, const J &s) {
  int height = 64;
  if (accounts.isEmpty())
    return height + 68;
  for (auto v : accounts) {
    auto a = v.toObject();
    height += 17 + 17 + 4 + (showExpiry(a) ? 37 : 20) + 7 + 1;
    bool hasStats = false;
    for (const auto &period : periods(a,s,true)) {
      if (!stats(a,period).isEmpty()) {
        height += 23;
        hasStats = true;
      }
    }
    height += 28;
    if (hasStats && five(a))
      height += 34;
    if (s["showResetCount"].toBool())
      height += 21;
    if (s["showResetExpiry"].toBool() && credits(a) &&
        a["resetCredits"].toObject()["available"].toInt()>0 &&
        date(a["resetCredits"].toObject()["nearestExpiresAt"]))
      height += 15;
    for (auto key : {"error","resetCreditsError"})
      if (a[key].isString())
        height += 16;
  }
  return height;
}
A demo(qint64 at) {
  if (!at)
    at = now();
  return A{
      J{{"id", 1},
        {"name", "示例 C1"},
        {"platform", "anthropic"},
        {"type", "oauth"},
        {"status", "active"},
        {"planType", "plus"},
        {"subscriptionExpiresAt", double(at + 1209600000)},
        {"concurrency", 10},
        {"currentConcurrency", 1},
        {"five", J{{"used", 32}, {"resetsAt", double(at + 8280000)}}},
        {"seven", J{{"used", 58}, {"resetsAt", double(at + 280800000)}}},
        {"resetCredits", QJsonValue()}},
      J{{"id", 2},
        {"name", "示例 O2"},
        {"platform", "openai"},
        {"type", "oauth"},
        {"status", "active"},
        {"planType", "pro"},
        {"privacyMode", "training_off"},
        {"subscriptionExpiresAt", double(at + 1814400000)},
        {"concurrency", 5},
        {"currentConcurrency", 2},
        {"five", J{{"used", 19}, {"resetsAt", double(at + 14700000)}}},
        {"seven", J{{"used", 1}, {"resetsAt", double(at + 129600000)},
                      {"stats",J{{"requests",234},{"tokens",16500000},
                                 {"cost",18.6006},{"user_cost",18.60}}}}},
        {"resetCredits",
         J{{"available", 2}, {"nearestExpiresAt", double(at + 259200000)}}}}};
}
J window(QJsonValue raw, qint64 at) {
  auto v = raw.toObject();
  if (!v["utilization"].isDouble() ||
      !std::isfinite(v["utilization"].toDouble()) ||
      v["utilization"].toDouble() < 0)
    return {};
  auto reset = date(v["resets_at"]);
  if (!reset && v["remaining_seconds"].isDouble())
    reset = (at ? at : now()) +
            qint64(std::max(0., v["remaining_seconds"].toDouble()) * 1000);
  J out{{"used",v["utilization"]},{"resetsAt",reset ? QJsonValue(double(reset)) : QJsonValue()}};
  if (v["window_stats"].isObject())
    out["stats"] = v["window_stats"];
  return out;
}
J account(const J &a) {
  const auto w5 = window(a["five_hour"]), w7 = window(a["seven_day"]);
  return {{"id", a["id"]}, {"name",a["name"]}, {"platform",a["platform"]},
          {"type",a["type"]}, {"status",a["status"]}, {"planType",a["plan_type"]},
          {"privacyMode",a["privacy_mode"]}, {"subscriptionExpiresAt",a["subscription_expires_at"]},
          {"concurrency",a["concurrency"]}, {"currentConcurrency",a["current_concurrency"]},
          {"resetCredits",a["resetCredits"]}, {"error",a["error"]},
          {"resetCreditsError",a["resetCreditsError"]},
          {"five",w5.isEmpty()?QJsonValue():QJsonValue(w5)},
          {"seven",w7.isEmpty()?QJsonValue():QJsonValue(w7)}};
}
QString normalizeServer(QString value) {
  QUrl u(value.trimmed());
  if (!u.isValid() || !QStringList{"http", "https"}.contains(u.scheme()) ||
      u.host().isEmpty() || !u.userInfo().isEmpty() || u.hasQuery() ||
      u.hasFragment() || (u.scheme()=="http" && u.host()!="localhost" &&
                           !QHostAddress(u.host()).isLoopback()))
    return {};
  u.setPath(u.path()
                .remove(QRegularExpression("/+$"))
                .remove(QRegularExpression("/api/v1$")));
  return u.toString(QUrl::RemoveQuery | QUrl::RemoveFragment)
      .remove(QRegularExpression("/$"));
}
int compareVersion(QString a, QString b) {
  auto aa = a.split('.'), bb = b.split('.');
  if (aa.size() != 3 || bb.size() != 3)
    return 0;
  for (int i = 0; i < 3; i++) {
    int d = aa[i].toInt() - bb[i].toInt();
    if (d)
      return d;
  }
  return 0;
}
} // namespace Model
