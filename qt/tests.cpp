#include "model.h"
#include "platform.h"
#include <QtTest>
class RadarTests : public QObject {
  Q_OBJECT
private slots:
  void thresholds() {
    auto s = Model::defaults();
    QCOMPARE(Model::severity(74, s), QString("normal"));
    QCOMPARE(Model::severity(75, s), QString("warning"));
    QCOMPARE(Model::severity(90, s), QString("critical"));
    s["metric"] = "remaining";
    QCOMPARE(Model::severity(49, s), QString("normal"));
    QCOMPARE(Model::severity(50, s), QString("warning"));
    QCOMPARE(Model::severity(80, s), QString("critical"));
  }
  void subscriptions() {
    for (QString p : {"plus", "team", "business", "standard", "team_standard",
                      "self_serve_business"})
      QVERIFY(Model::five({{"planType", p}}));
    for (QString p :
         {"pro_5x", "pro_20x", "5x_pro", "max_20x", "enterprise", "pro"})
      QVERIFY(!Model::five({{"planType", p}}));
    auto s = Model::defaults();
    s["summary"] = "five";
    QCOMPARE(Model::summary({{"planType", "pro_5x"}}, s, "five"),
             QString("seven"));
  }
  void aggregation() {
    auto s = Model::defaults();
    s["aggregateAccounts"] = true;
    A list;
    for (int i = 0; i < 4; i++)
      list.append(J{{"id", i + 1},
                    {"planType", i < 2 ? "team" : "plus"},
                    {"status", "active"},
                    {"five", J{{"used", i ? 0 : 4}}},
                    {"seven", J{{"used", i ? 0 : 4}}},
                    {"currentConcurrency", i ? 0 : 1},
                    {"concurrency", 10}});
    auto a = Model::aggregate(list, s).first().toObject();
    QCOMPARE(a["five"].toObject()["used"].toDouble(), 1.);
    QCOMPARE(a["seven"].toObject()["used"].toDouble(), 1.);
    QCOMPARE(a["concurrency"].toInt(), 40);
    auto x = list[3].toObject();
    x["seven"] = QJsonValue();
    list[3] = x;
    QVERIFY(Model::aggregate(list, s).first().toObject()["seven"].isNull());
  }
  void countdown() {
    qint64 at = 1000000000;
    auto f = [=](qint64 sec) {
      return Model::countdown(double(at + sec * 1000), at);
    };
    QCOMPARE(f(5 * 86400 + 20 * 3600), QString("5d20h"));
    QCOMPARE(f(3600), QString("1h"));
    QCOMPARE(f(4 * 3600 + 3 * 60), QString("4h3m"));
    QCOMPARE(f(185), QString("3m"));
    QCOMPARE(f(60), QString("1m"));
    QCOMPARE(f(59), QString("59s"));
    QCOMPARE(f(0), QString("0s"));
  }
  void dimensions() {
    auto s = Model::defaults();
    QCOMPARE(Model::floatingSize(Model::demo(), s), QSize(224, 64));
    s["barWidth"] = 1;
    s["nameWidth"] = 1;
    s["sideWidth"] = 1;
    auto v = Model::settings(s);
    QCOMPARE(v["barWidth"].toInt(), 1);
    QCOMPARE(Model::floatingSize(Model::demo(), v, "left").width(), 1);
    s["showFive"] = false;
    s["showSeven"] = false;
    QVERIFY(Model::periods(Model::demo().first().toObject(), s).isEmpty());
  }
  void colors() {
    for (QColor c : {QColor("#22c55e"), QColor("#f59e0b"), QColor("#ef4444"),
                     QColor("#050505"), QColor("#ffffff")}) {
      double a = Model::luminance(c), b = Model::luminance(Model::textInk(c));
      QVERIFY((std::max(a, b) + .05) / (std::min(a, b) + .05) >= 4.45);
    }
  }
  void vault() {
    QByteArray clear = "fixture-only-refresh-token";
    QString error;
    auto encrypted = Platform::protect(clear, &error);
    QVERIFY(error.isEmpty());
    QVERIFY(!encrypted.contains(clear));
    QCOMPARE(Platform::unprotect(encrypted, &error), clear);
  }
  void mapping() {
    for (const QString &p : {"pro", "chatgpt_pro", "pro_20x", "Pro 200"}) {
      J a{{"platform","openai"},{"planType",p}};
      QCOMPARE(Model::subscription(a),QString("Pro 200"));
      QVERIFY(!Model::five(a));
    }
    for (const QString &p : {"prolite","pro_lite","pro_5x","Pro 100"}) {
      J a{{"platform","openai"},{"planType",p}};
      QCOMPARE(Model::subscription(a),QString("Pro 100"));
      QVERIFY(!Model::five(a));
    }
    QCOMPARE(Model::subscription({{"platform","anthropic"},{"planType","pro"}}),QString("Pro"));
    QVERIFY(Model::normalizeServer("http://radar.example.org").isEmpty());
    QCOMPARE(Model::normalizeServer("https://radar.example.org/api/v1/"),QString("https://radar.example.org"));
    J stats{{"requests",234},{"tokens",16500000},{"cost",18.6006},{"user_cost",18.60}};
    J window{{"utilization",1},{"window_stats",stats}};
    auto a=Model::account({{"id",1},{"name","seat"},{"platform","openai"},{"type","oauth"},
      {"plan_type","team_standard"},{"privacy_mode","training_off"},
      {"subscription_expires_at","2026-12-01T00:00:00Z"},{"five_hour",window},{"seven_day",window}});
    QVERIFY(Model::five(a));
    QVERIFY(Model::date(a["subscriptionExpiresAt"])>0);
    QCOMPARE(a["privacyMode"].toString(),QString("training_off"));
    QCOMPARE(Model::stats(a,"seven"),QStringList({"234 req","16.5M","A $18.60","U $18.60","预计总费用 $1860.06"}));
    QCOMPARE(Model::stats(a,"five").size(),4);
    a["platform"]="anthropic";
    QCOMPARE(Model::stats(a,"seven").size(),4);
    a["platform"]="openai";
    stats.remove("user_cost");
    a["seven"]=J{{"used",0},{"stats",stats}};
    QCOMPARE(Model::stats(a,"seven").size(),3);
    a["seven"]=J{{"used",5},{"stats",J{{"tokens",0},{"requests",0}}}};
    QVERIFY(Model::stats(a,"seven").isEmpty());
  }
};
QTEST_MAIN(RadarTests)
#include "tests.moc"
