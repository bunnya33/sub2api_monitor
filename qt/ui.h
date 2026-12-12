#pragma once
#include "controller.h"
#include <QAbstractButton>
#include <QLabel>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
class QPainter;
namespace UI {
QFont font(int pixels = 12, bool bold = false);
QLabel *text(QString value, int pixels = 12, QColor color = Model::ink,
             bool bold = false);
QPushButton *button(QString label, bool primary = false, bool flat = false);
QString stylesheet();
void meter(QPainter &painter, QRectF rect, J quota, J s, QString period = {},
           QString countdown = {}, bool detail = false);
void concurrency(QPainter &painter, QRectF rect, J account);
void clear(QLayout *layout);
} // namespace UI
class Toggle : public QAbstractButton {
  Q_OBJECT
  Q_PROPERTY(qreal progress READ progress WRITE setProgress)
public:
  Toggle(QString label, bool value, QWidget *parent = nullptr);
  qreal progress() const { return p; }
  void setProgress(qreal value) {
    p = value;
    update();
  }
  void sync(bool value);
  QColor onColor = Model::blue;

protected:
  void paintEvent(QPaintEvent *) override;

private:
  qreal p = 0;
  QPropertyAnimation animation;
};
class Meter : public QWidget {
  Q_OBJECT
public:
  Meter(Controller *c, J account, QString period, bool detail = false,
        QWidget *parent = nullptr);
  J account;
  QString period;
  bool detail;
  Controller *c;
  void paintEvent(QPaintEvent *) override;
};
class Frame : public QWidget {
  Q_OBJECT
public:
  Frame(QString role, bool tool = false);
  QString role, edge;
  QVBoxLayout *root;
  QWidget *header(QString title, bool close = true, int height = 38);
  void paintEvent(QPaintEvent *) override;
  void closeEvent(QCloseEvent *) override;
  bool nativeEvent(const QByteArray &, void *, qintptr *) override;
signals:
  void hover(QString role, bool inside);

protected:
  bool event(QEvent *) override;
  void showEvent(QShowEvent *) override;
  void hideEvent(QHideEvent *) override;
  virtual void releaseContents();
  void enterEvent(QEnterEvent *) override;
  void leaveEvent(QEvent *) override;

private:
  QTimer idleRelease;
  bool toolWindow;
};
class Floating : public Frame {
  Q_OBJECT
public:
  Floating(Controller *c, bool ghost = false);
  Controller *c;
  bool ghost;
  void paintEvent(QPaintEvent *) override;
  void finishDrag(QString reason);

protected:
  bool event(QEvent *) override;
  bool nativeEvent(const QByteArray &, void *, qintptr *) override;
  void mousePressEvent(QMouseEvent *) override;
  void mouseMoveEvent(QMouseEvent *) override;
  void mouseReleaseEvent(QMouseEvent *) override;
  void contextMenuEvent(QContextMenuEvent *) override;
signals:
  void dragStarted(QPoint globalPosition);
  void dragMoved(QPoint globalPosition);
  void dragFinished(QString reason);

private:
  bool pressed = false;
};
class Detail : public Frame {
  Q_OBJECT
public:
  Detail(Controller *c);
  void sync();
  Controller *c;

protected:
  void showEvent(QShowEvent *) override;
  void hideEvent(QHideEvent *) override;
  void releaseContents() override;

private:
  QScrollArea *scroll;
  QVBoxLayout *list;
  QLabel *timestamp, *status;
  QByteArray signature;
  QTimer timer;
};
class Settings : public Frame {
  Q_OBJECT
public:
  Settings(Controller *c);
  void setTab(int value);
  int tab = 0;
  Controller *c;
  void sync();

private:
  QScrollArea *scroll;
  QVBoxLayout *pane;
  QList<QPushButton *> tabs;
  QLabel *foot, *selected;
  QList<std::function<void()>> bindings;
  QMap<QString, QWidget *> controls;
  QByteArray accountSignature;
  QByteArray pageSignature() const;
  QString message, server, username, password;
  bool rebuilding = false, loaded = true;
  void build();
  void run(QString action, J args = {});
  void patch(QString key, QJsonValue value);
  void row(QString label, QWidget *control, bool subdued = false);
  void toggle(QString key, QString label);
  void number(QString key, QString label, QString unit = "px");
  void choice(QString key, QString label, QStringList values,
              QStringList labels);
  void note(QString value);
  void group(QString label, bool separator = false);
  void display();
  void refreshPage();
  void style();
  void connectPage();
  void accounts();
  void showEvent(QShowEvent *) override;
  void releaseContents() override;
};
