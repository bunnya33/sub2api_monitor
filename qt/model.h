#pragma once
#include <QColor>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QSize>
using J = QJsonObject;
using A = QJsonArray;
namespace Model {
inline const QString version = "0.6.0", name = "Sub2API Radar",
                     homepage = "https://github.com/bunnya33/sub2api-radar";
inline const QColor ink("#26322e"), muted("#64716c"), line("#e0e6e2"),
    hover("#f1f5f3"), track("#edf1ef"), danger("#b4473e"), blue("#409eff");
qint64 now();
qint64 date(QJsonValue value);
QString time(QJsonValue value);
J defaults();
J settings(const J &input);
bool five(const J &account);
bool credits(const J &account);
bool names(const J &s);
QStringList periods(const J &account, const J &s, bool all = false);
QString summary(const J &account, const J &s, const QString &rotating);
QString alias(const J &account, const J &s);
QString shortName(const J &account, const J &s, int index);
QString platform(const QString &value);
QString subscription(const J &account);
bool showExpiry(const J &account);
QStringList stats(const J &account, const QString &period);
QString creditText(const J &account);
QString countdown(QJsonValue reset, qint64 at = 0);
double metric(double used, const J &s);
QString severity(double used, const J &s);
QColor color(double used, const J &s);
QColor textInk(QColor background);
double luminance(QColor color);
A aggregate(const A &accounts, const J &s);
QSize floatingSize(const A &accounts, const J &s, QString edge = {});
int detailHeight(const A &accounts, const J &s);
A demo(qint64 at = 0);
J window(QJsonValue raw, qint64 at = 0);
J account(const J &raw);
QString normalizeServer(QString input);
int compareVersion(QString a, QString b);
} // namespace Model
