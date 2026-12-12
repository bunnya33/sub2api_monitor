#include "ui.h"
#include "platform.h"
#include <QApplication>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QDialog>
#include <QGuiApplication>
#include <QHideEvent>
#include <QJsonDocument>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QShowEvent>
#include <QTextDocument>
#include <QWindow>
#include <windows.h>
namespace UI {
QFont font(int size, bool bold) {
  auto f = qApp->font();
  f.setPixelSize(size);
  f.setWeight(bold ? QFont::DemiBold : QFont::Normal);
  return f;
}
QLabel *text(QString value, int size, QColor color, bool bold) {
  auto w = new QLabel(value);
  w->setFont(font(size, bold));
  auto palette = w->palette();
  palette.setColor(QPalette::WindowText, color);
  w->setPalette(palette);
  w->setTextFormat(Qt::PlainText);
  w->setMinimumWidth(0);
  return w;
}
QPushButton *button(QString label, bool primary, bool flat) {
  auto w = new QPushButton(label);
  w->setCursor(Qt::PointingHandCursor);
  w->setFixedHeight(28);
  w->setProperty("primary", primary);
  w->setProperty("flat", flat);
  w->setFont(font());
  return w;
}
QString stylesheet() {
  return R"(
 QLabel {background:transparent;border:none;}
 QPushButton {background:#f1f5f3;border:1px solid #e0e6e2;border-radius:4px;padding:4px 9px;}
 QPushButton:hover {background:#e5eee9;}
 QPushButton:pressed {background:#d8e5dd;}
 QPushButton:disabled {color:#a0aaa5;background:#f1f5f3;}
 QPushButton[primary=true] {color:white;background:#263d38;border-color:#263d38;}
 QPushButton[primary=true]:hover {background:#34554d;border-color:#34554d;}
 QPushButton[primary=true]:disabled {background:#e0e6e2;color:#506057;border-color:#d2dbd5;}
 QPushButton[flat=true] {background:transparent;border:0;padding:0;}
 QPushButton[flat=true]:hover {background:#f1f5f3;}
 QPushButton[tab=true] {border:0;color:#64716c;background:transparent;}
 QPushButton[tab=true]:checked {color:#26322e;background:#f1f5f3;font-weight:600;}
 QLineEdit,QSpinBox,QComboBox {background:white;border:1px solid #dcdfe6;border-radius:4px;min-height:26px;padding:0 9px;selection-background-color:#409eff;}
 QLineEdit:focus,QSpinBox:focus,QComboBox:focus {border-color:#409eff;}
 QComboBox::drop-down {border:none;width:22px;}
 QComboBox::down-arrow {image:url(:/assets/chevron.svg);width:10px;height:8px;}
 QComboBox QAbstractItemView {background:white;selection-background-color:#f1f5f3;selection-color:#409eff;border:1px solid #e0e6e2;outline:0;padding:4px;}
 QComboBox QAbstractItemView::item {min-height:30px;}
 QScrollArea {background:transparent;border:0;}
 QScrollArea > QWidget > QWidget {background:white;}
 QScrollBar:vertical {background:transparent;width:6px;margin:2px 0;}
 QScrollBar::handle:vertical {background:#d8dfda;border-radius:3px;min-height:24px;}
 QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical {height:0;}
 QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical {background:transparent;}
 QSlider::groove:horizontal {height:6px;background:#e4e7ed;border-radius:3px;}
 QSlider::sub-page:horizontal {background:#409eff;border-radius:3px;}
 QSlider::handle:horizontal {background:white;border:2px solid #409eff;width:12px;height:12px;margin:-5px 0;border-radius:8px;}
 QSlider:disabled::sub-page:horizontal {background:#c0c4cc;}
 QToolTip {background:white;color:#26322e;border:1px solid #e0e6e2;padding:5px;}
 )";
}
void elide(QPainter &p, QRectF r, QString text, QFont f, QColor color,
           Qt::Alignment align = Qt::AlignVCenter | Qt::AlignLeft) {
  p.save();
  p.setClipRect(r);
  p.setFont(f);
  p.setPen(color);
  p.drawText(r, align,
             p.fontMetrics().elidedText(text, Qt::ElideRight, int(r.width())));
  p.restore();
}
void meter(QPainter &p, QRectF r, J quota, J s, QString period, QString reset,
           bool detail) {
  if (r.width() <= 0)
    return;
  p.save();
  p.setRenderHint(QPainter::Antialiasing);
  QPainterPath clip;
  clip.addRoundedRect(r, 3, 3);
  p.setClipPath(clip, Qt::IntersectClip);
  p.fillRect(r, Model::track);
  bool valid = quota["used"].isDouble();
  double used = quota["used"].toDouble(),
         value = valid ? Model::metric(used, s) : 0;
  QColor fill = valid ? Model::color(used, s) : QColor("#aeb8b3"),
         fg = Model::textInk(fill);
  QRectF amount(r.x(), r.y(), r.width() * value / 100, r.height());
  if (valid)
    p.fillRect(amount, fill);
  QString text = valid ? QString::number(qRound(value)) + "%" : "--";
  int fs = detail ? 12 : s["fontSize"].toInt(12);
  if (r.width() <= 52 && !period.isEmpty())
    fs = 9;
  else
    fs = std::max(1, std::min(fs, int(r.width() * .2)));
  auto f = font(fs, !detail && s["fontBold"].toBool());
  auto textRect = r;
  if (r.width() <= 52 && !period.isEmpty())
    textRect.adjust(0, 0, -2, 0);
  auto alignment = Qt::AlignVCenter |
                   (r.width() <= 52 && !period.isEmpty() ? Qt::AlignRight
                                                         : Qt::AlignHCenter);
  auto paint = [&](QColor ink) {
    p.setFont(f);
    if (s["textOutline"].toBool()) {
      QFontMetricsF fm(f);
      auto w = fm.horizontalAdvance(text);
      qreal x = alignment & Qt::AlignRight ? textRect.right() - w
                                           : textRect.center().x() - w / 2,
            y = textRect.center().y() + (fm.ascent() - fm.descent()) / 2;
      QPainterPath glyph;
      glyph.addText(QPointF(x, y), f, text);
      p.setPen(QPen(QColor(qRound(fg.red() * .35), qRound(fg.green() * .35),
                           qRound(fg.blue() * .35)),
                    .5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
      p.setBrush(ink);
      p.drawPath(glyph);
    } else {
      p.setPen(ink);
      p.drawText(textRect, alignment, text);
    }
  };
  paint(Model::luminance(fill) < .18 ? Model::ink : fg);
  if (valid) {
    p.save();
    p.setClipRect(amount, Qt::IntersectClip);
    paint(fg);
    p.restore();
  }
  if (!period.isEmpty()) {
    bool five = period == "five";
    auto f = font(8, true);
    QString tag = five ? "5h" : "7d";
    auto w = QFontMetricsF(f).horizontalAdvance(tag) + 6;
    QRectF tagRect(r.x(), r.y(), w, 11);
    QPainterPath tagPath;
    tagPath.moveTo(tagRect.x() + 3, tagRect.y());
    tagPath.lineTo(tagRect.right(), tagRect.y());
    tagPath.lineTo(tagRect.right(), tagRect.bottom() - 3);
    tagPath.quadTo(tagRect.bottomRight(),
                   QPointF(tagRect.right() - 3, tagRect.bottom()));
    tagPath.lineTo(tagRect.left(), tagRect.bottom());
    tagPath.lineTo(tagRect.left(), tagRect.top() + 3);
    tagPath.quadTo(tagRect.topLeft(),
                   QPointF(tagRect.left() + 3, tagRect.top()));
    p.fillPath(tagPath, five ? QColor("#e0e7ff") : QColor("#d1fae5"));
    p.setFont(f);
    p.setPen(five ? QColor("#4338ca") : QColor("#047857"));
    p.drawText(tagRect, Qt::AlignCenter, tag);
  }
  if (!reset.isNull()) {
    auto f = font(s["countdownFontSize"].toInt(8), true);
    QFontMetricsF fm(f);
    qreal w = std::min(r.width() * .68, fm.horizontalAdvance(reset) + 6),
          h = fm.height() * 1.15;
    QRectF cr(r.right() - w, r.bottom() - h, w, h);
    p.fillRect(cr, QColor("#e2e9e5"));
    elide(p, cr, reset, f, QColor("#42584d"), Qt::AlignCenter);
  }
  p.restore();
}
void concurrency(QPainter &p, QRectF r, J a) {
  p.save();
  bool active = a["currentConcurrency"].toDouble() > 0,
       full = active && a["concurrency"].toDouble() > 0 &&
              a["currentConcurrency"].toDouble() >= a["concurrency"].toDouble();
  QColor bg = full     ? QColor("#fee2e2")
              : active ? QColor("#fef9c3")
                       : QColor("#f3f4f6"),
         fg = full     ? QColor("#b91c1c")
              : active ? QColor("#a16207")
                       : QColor("#4b5563");
  p.setPen(Qt::NoPen);
  p.setBrush(bg);
  p.drawRoundedRect(r, 3, 3);
  auto number = [&](const char *k) {
    return a[k].isDouble() ? QString::number(a[k].toInt()) : QString("--");
  };
  elide(p, r.adjusted(3, 0, -3, 0),
        number("currentConcurrency") + "/" + number("concurrency"),
        font(10, true), fg, Qt::AlignCenter);
  p.restore();
}
void clear(QLayout *layout) {
  while (auto item = layout->takeAt(0)) {
    if (item->widget())
      { item->widget()->hide(); item->widget()->deleteLater(); }
    if (item->layout())
      clear(item->layout());
    delete item;
  }
}
} // namespace UI
Toggle::Toggle(QString label, bool value, QWidget *parent)
    : QAbstractButton(parent), animation(this, "progress") {
  setAccessibleName(label);
  setCheckable(true);
  setFixedSize(40, 20);
  setCursor(Qt::PointingHandCursor);
  setFocusPolicy(Qt::StrongFocus);
  setChecked(value);
  p = value ? 1 : 0;
  animation.setDuration(180);
  animation.setEasingCurve(QEasingCurve::InOutCubic);
  connect(this, &QAbstractButton::toggled, this, [this](bool value) {
    animation.stop();
    animation.setStartValue(p);
    animation.setEndValue(value ? 1 : 0);
    animation.start();
  });
}
void Toggle::sync(bool value) {
  if (isChecked() == value)
    return;
  QSignalBlocker block(this);
  setChecked(value);
  animation.stop();
  p = value ? 1 : 0;
  update();
}
void Toggle::paintEvent(QPaintEvent *) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  if (!isEnabled())
    p.setOpacity(.5);
  QColor off("#dcdfe6"), on = onColor;
  QColor bg(qRound(off.red() + (on.red() - off.red()) * this->p),
            qRound(off.green() + (on.green() - off.green()) * this->p),
            qRound(off.blue() + (on.blue() - off.blue()) * this->p));
  p.setPen(Qt::NoPen);
  p.setBrush(bg);
  p.drawRoundedRect(QRectF(0, 0, 40, 20), 10, 10);
  p.setBrush(Qt::white);
  p.drawEllipse(QRectF(2 + 20 * this->p, 2, 16, 16));
  if (hasFocus()) {
    p.setPen(QPen(Model::blue, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(.5, .5, 39, 19), 10, 10);
  }
}
Meter::Meter(Controller *controller, J a, QString ps, bool d, QWidget *parent)
    : QWidget(parent), account(a), period(ps), detail(d), c(controller) {
  setFixedHeight(d ? 28 : 22);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}
void Meter::paintEvent(QPaintEvent *) {
  QPainter p(this);
  UI::meter(p, rect(), account[period].toObject(), c->s, period,
            detail ? Model::countdown(account[period].toObject()["resetsAt"])
                   : QString(),
            detail);
}
class Header : public QWidget {
public:
  using QWidget::QWidget;
  void paintEvent(QPaintEvent*) override { QPainter p(this); p.setPen(Model::line); p.drawLine(0,height()-1,width(),height()-1); }
  void mousePressEvent(QMouseEvent *e) override {
    if (e->button() == Qt::LeftButton && window()->windowHandle())
      window()->windowHandle()->startSystemMove();
  }
};
Frame::Frame(QString r, bool tool)
    : QWidget(nullptr, Qt::FramelessWindowHint |
                           (tool ? Qt::Tool | Qt::WindowStaysOnTopHint |
                                       Qt::WindowDoesNotAcceptFocus
                                 : Qt::Window)),
      role(r), toolWindow(tool) {
  setAttribute(Qt::WA_TranslucentBackground);
  setAttribute(Qt::WA_ShowWithoutActivating, tool);
  setWindowTitle("Sub2API Radar" +
                 (qEnvironmentVariable("RADAR_TEST_MODE") == "1"
                      ? " · Qt · " + role
                      : ""));
  setWindowIcon(QIcon(":/assets/app.ico"));
  root = new QVBoxLayout(this);
  root->setContentsMargins(1, 1, 1, 1);
  root->setSpacing(0);
  winId();
  Platform::nativeStyle(this, tool);
  idleRelease.setSingleShot(true);
  idleRelease.setInterval(1500);
  connect(&idleRelease, &QTimer::timeout, this, [this] {
    if (isVisible())
      return;
    auto modal = qApp->activeModalWidget();
    if (modal && (modal == this || isAncestorOf(modal))) {
      idleRelease.start();
      return;
    }
    releaseContents();
    // Keep the QWidget and controller callbacks alive, but free its HWND and
    // backing store. show() recreates them before the next paint.
    destroy();
  });
}
bool Frame::event(QEvent *e) {
  bool handled = QWidget::event(e);
  if (e->type() == QEvent::WinIdChange && internalWinId())
    Platform::nativeStyle(this, toolWindow);
  return handled;
}
void Frame::showEvent(QShowEvent *e) {
  idleRelease.stop();
  QWidget::showEvent(e);
}
void Frame::hideEvent(QHideEvent *e) {
  idleRelease.start();
  QWidget::hideEvent(e);
}
void Frame::releaseContents() {}
QWidget *Frame::header(QString title, bool close, int height) {
  auto bar = new Header(this);
  bar->setFixedHeight(height - 1);
  bar->setStyleSheet("Header{border-bottom:1px solid #e0e6e2;}");
  auto layout = new QHBoxLayout(bar);
  layout->setContentsMargins(13, 0, 5, 0);
  layout->setSpacing(0);
  layout->addWidget(UI::text(title, 12, Model::ink, true));
  layout->addStretch();
  if (close) {
    auto x = UI::button("×", false, true);
    x->setFont(UI::font(20));
    x->setFixedSize(27, 27);
    x->setAccessibleName("关闭");
    connect(x, &QPushButton::clicked, this, &QWidget::close);
    layout->addWidget(x);
  }
  root->addWidget(bar);
  return bar;
}
void Frame::paintEvent(QPaintEvent *) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(QPen(QColor("#dce4df"), 1));
  p.setBrush(Qt::white);
  p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 6, 6);
  if (!edge.isEmpty()) {
    QRectF fill = rect();
    if (edge == "left")
      fill.setWidth(6);
    if (edge == "right")
      fill.setLeft(width() - 6);
    if (edge == "top")
      fill.setHeight(6);
    if (edge == "bottom")
      fill.setTop(height() - 6);
    p.fillRect(fill, Qt::white);
  }
}
void Frame::closeEvent(QCloseEvent *e) {
  e->ignore();
  hide();
}
void Frame::enterEvent(QEnterEvent *) { emit hover(role, true); }
void Frame::leaveEvent(QEvent *) { emit hover(role, false); }
bool Frame::nativeEvent(const QByteArray &type, void *message,
                        qintptr *result) {
  auto m = static_cast<MSG *>(message);
  if (role == "settings" && m->message == WM_NCHITTEST) {
    POINT point{short(LOWORD(m->lParam)), short(HIWORD(m->lParam))};
    RECT r{};
    GetWindowRect(m->hwnd, &r);
    int grip = qRound(5 * devicePixelRatioF());
    bool l = point.x < r.left + grip, ri = point.x >= r.right - grip,
         t = point.y < r.top + grip, b = point.y >= r.bottom - grip;
    if (l || ri || t || b) {
      *result = t   ? (l    ? HTTOPLEFT
                       : ri ? HTTOPRIGHT
                            : HTTOP)
                : b ? (l    ? HTBOTTOMLEFT
                       : ri ? HTBOTTOMRIGHT
                            : HTBOTTOM)
                : l ? HTLEFT
                    : HTRIGHT;
      return true;
    }
  }
  if ((role == "floating" || role == "detail" || role == "snap-preview") &&
      m->message == WM_MOUSEACTIVATE) {
    *result = MA_NOACTIVATE;
    return true;
  }
  return QWidget::nativeEvent(type, message, result);
}
Floating::Floating(Controller *controller, bool preview)
    : Frame(preview ? "snap-preview" : "floating", true), c(controller),
      ghost(preview) {
  setCursor(ghost ? Qt::ArrowCursor : Qt::OpenHandCursor);
  if (ghost) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setWindowOpacity(.86);
    auto hwnd = reinterpret_cast<HWND>(winId());
    SetWindowLongPtr(hwnd, GWL_EXSTYLE,
                     GetWindowLongPtr(hwnd, GWL_EXSTYLE) | WS_EX_TRANSPARENT);
  }
  setMouseTracking(true);
  connect(c, &Controller::changed, this, qOverload<>(&QWidget::update));
}
void Floating::paintEvent(QPaintEvent *e) {
  Frame::paintEvent(e);
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  auto s = c->s;
  A list = Model::aggregate(c->state["quotas"].toArray(), s);
  if (list.isEmpty()) {
    UI::elide(p, rect(),
              c->state["connection"].toObject()["status"] == "authenticating"
                  ? "连接中…"
                  : "未登录",
              UI::font(), Model::muted, Qt::AlignCenter);
    return;
  }
  bool dock = !edge.isEmpty() && s["autoCollapse"].toBool(),
       names = Model::names(s), con = s["showConcurrency"].toBool();
  qreal cw = s["concurrencyWidth"].toInt();
  auto labelFont =
      UI::font(std::min(13, s["fontSize"].toInt()), s["fontBold"].toBool());
  if (dock) {
    int index = c->state["rotatingIndex"].toInt() % int(list.size());
    auto a = list[index].toObject();
    auto period = Model::summary(a, s, c->state["rotatingPeriod"].toString());
    bool vertical = edge == "left" || edge == "right";
    qreal x = 7, y = vertical ? 7 : 5, w = std::max(0, width() - 14);
    if (names) {
      UI::elide(
          p, QRectF(x, y, vertical ? w : 28, vertical ? 16 : 22),
          Model::shortName(a, s, index),
          UI::font(std::min(11, s["fontSize"].toInt()), s["fontBold"].toBool()),
          Model::ink,
          vertical ? Qt::AlignCenter : Qt::AlignVCenter | Qt::AlignLeft);
      if (vertical)
        y += 16;
      else {
        x += 32;
        w -= 32;
      }
    }
    qreal meterWidth = vertical ? w : std::max(0., w - (con ? cw + 4 : 0));
    if (!period.isEmpty())
      UI::meter(p, {x, y, meterWidth, 22}, a[period].toObject(), s, period);
    else
      UI::elide(p, {x, y, meterWidth, 22}, "--", UI::font(), Model::muted,
                Qt::AlignCenter);
    if (con)
      UI::concurrency(p,
                      vertical ? QRectF(std::max(7., (width() - cw) / 2),
                                        y + 26, std::min(cw, w), 22)
                               : QRectF(x + meterWidth + 4, y, cw, 22),
                      a);
  } else {
    qreal y = 7;
    for (auto v : list) {
      J a = v.toObject();
      qreal x = 7;
      auto ps = Model::periods(a, s);
      if (names) {
        UI::elide(p, {x, y, qreal(s["nameWidth"].toInt()), 22},
                  Model::alias(a, s), labelFont, Model::ink);
        x += s["nameWidth"].toInt() + 6;
      }
      qreal available =
                width() - 7 - x - (con ? cw + (ps.isEmpty() ? 0 : 6) : 0),
            bar = ps.isEmpty()
                      ? 0
                      : std::max(0.,
                                 (available - (ps.size() - 1) * 6) / ps.size());
      for (int i = 0; i < ps.size(); i++) {
        UI::meter(p, {x, y, bar, 22}, a[ps[i]].toObject(), s, ps[i]);
        x += bar + 6;
      }
      if (con)
        UI::concurrency(p, {ps.isEmpty() ? x : x, y, cw, 22}, a);
      y += 28;
    }
  }
  if (ghost) {
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor("#16a34a"), 1, Qt::DashLine));
    p.drawRoundedRect(QRectF(rect()).adjusted(.5, .5, -.5, -.5), 6, 6);
  }
}
void Floating::mousePressEvent(QMouseEvent *e) {
  if (e->button() == Qt::LeftButton && !ghost) {
    finishDrag("new-press");
    pressed = true;
    grabMouse();
    if (!pressed)
      return;
    setCursor(Qt::ClosedHandCursor);
    emit dragStarted(e->globalPosition().toPoint());
    e->accept();
  }
}
void Floating::mouseMoveEvent(QMouseEvent *e) {
  if (!pressed)
    return;
  if (!(e->buttons() & Qt::LeftButton))
    finishDrag("button-up");
  else
    emit dragMoved(e->globalPosition().toPoint());
  e->accept();
}
void Floating::mouseReleaseEvent(QMouseEvent *e) {
  if (e->button() == Qt::LeftButton && !ghost) {
    if (pressed)
      emit dragMoved(e->globalPosition().toPoint());
    finishDrag("release");
    e->accept();
  }
}
void Floating::finishDrag(QString reason) {
  if (!pressed)
    return;
  // Clear the state before releasing capture: releaseMouse can synchronously
  // deliver WM_CAPTURECHANGED / UngrabMouse back to this widget.
  pressed = false;
  if (QWidget::mouseGrabber() == this)
    releaseMouse();
  setCursor(Qt::OpenHandCursor);
  emit dragFinished(reason);
}
bool Floating::event(QEvent *e) {
  if (e->type() == QEvent::UngrabMouse)
    finishDrag("capture-lost");
  else if (e->type() == QEvent::Hide)
    finishDrag("hidden");
  bool handled = Frame::event(e);
  if (ghost && e->type() == QEvent::WinIdChange && internalWinId()) {
    auto hwnd = reinterpret_cast<HWND>(internalWinId());
    SetWindowLongPtr(hwnd, GWL_EXSTYLE,
                     GetWindowLongPtr(hwnd, GWL_EXSTYLE) | WS_EX_TRANSPARENT);
  }
  return handled;
}
bool Floating::nativeEvent(const QByteArray &type, void *message,
                           qintptr *result) {
  auto m = static_cast<MSG *>(message);
  if (m->message == WM_CANCELMODE)
    finishDrag("cancel-mode");
  else if (m->message == WM_CAPTURECHANGED &&
           reinterpret_cast<HWND>(m->lParam) != m->hwnd)
    finishDrag("capture-lost");
  return Frame::nativeEvent(type, message, result);
}
void Floating::contextMenuEvent(QContextMenuEvent *e) { e->accept(); }
class Concurrency : public QWidget {
public:
  Controller *c;
  J a;
  Concurrency(Controller *c, J a, int h) : c(c), a(a) {
    setFixedSize(c->s["concurrencyWidth"].toInt(), h);
  }
  void paintEvent(QPaintEvent *) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    UI::concurrency(p, rect(), a);
  }
};
namespace {
class SubscriptionBadges : public QWidget {
  J account;
public:
  explicit SubscriptionBadges(J value) : account(value) {
    setFixedHeight(Model::showExpiry(account) ? 37 : 20);
    setToolTip(Model::time(account["subscriptionExpiresAt"]));
    setAccessibleName(Model::platform(account["platform"].toString()) + " " +
                      account["type"].toString() + " " + Model::subscription(account));
  }
  void paintEvent(QPaintEvent *) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QString platform = account["platform"].toString();
    const QString type = account["type"].toString();
    const auto privacy = account["privacyMode"].toString();
    const auto plan = Model::subscription(account);
    const bool oauth = type == "oauth";
    auto badge = [&](int x,int y,QString label,QColor bg,QColor fg,QString icon = {}) {
      p.setFont(UI::font(11));
      const int inset = icon.isEmpty() ? 0 : 15;
      const int w = qMin(156, p.fontMetrics().horizontalAdvance(label) + 12 + inset);
      p.setPen(Qt::NoPen);
      p.setBrush(bg);
      p.drawRoundedRect(QRectF(x,y,w,20),4,4);
      if (!icon.isEmpty()) {
        p.save();
        p.translate(x+6,y+4);
        p.setPen(QPen(fg,1,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        if (icon=="openai") {
          QIcon(":/assets/openai.svg").paint(&p,QRect(0,0,12,12));
        } else if (icon=="key") {
          p.drawEllipse(QRectF(5,1,6,6));
          p.drawPolyline(QPolygonF{{5.5,6},{1,10.5},{3,10.5},{3,9},{4.5,9},{4.5,7.5},{6,7.5}});
        } else {
          p.drawPolygon(QPolygonF{{6,0.8},{10.4,2.5},{10,7},{8.6,9.2},{6,11.1},{3.4,9.2},{2,7},{1.6,2.5}});
          if(icon=="ok") p.drawPolyline(QPolygonF{{4,5.8},{5.4,7.3},{8,4.2}});
          else p.drawText(QRect(0,0,12,11),Qt::AlignCenter,"!");
        }
        p.restore();
      }
      UI::elide(p,QRectF(x+6+inset,y,w-12-inset,20),label,UI::font(11),fg);
      return x+w;
    };
    const bool openai = platform=="openai", claude = platform=="anthropic";
    const QColor bg = openai?"#d1fae5":claude?"#ffedd5":"#dbeafe";
    int x = badge(0,0,Model::platform(platform),bg,openai?"#047857":claude?"#c2410c":"#1d4ed8",openai?"openai":"");
    x=badge(x+2,0,oauth?"OAuth":type,bg,openai?"#059669":claude?"#ea580c":"#2563eb",oauth?"key":"");
    bool pro=plan.startsWith("Pro"), business=plan.startsWith("Business");
    x=badge(x+4,0,plan,pro?"#ede9fe":business?"#e0e7ff":plan=="Plus"?"#e0f2fe":"#f3f4f6",
            pro?"#6d28d9":business?"#4338ca":plan=="Plus"?"#0369a1":"#4b5563");
    if (oauth && (openai || platform=="antigravity")) {
      if (privacy=="training_off" || privacy=="privacy_set")
        badge(x+2,0,"Private","#dcfce7","#16a34a","ok");
      else if(privacy=="training_set_cf_blocked")
        badge(x+2,0,"CF","#fef9c3","#a16207","warn");
      else if(privacy=="training_set_failed" || privacy=="privacy_set_failed")
        badge(x+2,0,"Fail","#fee2e2","#dc2626","warn");
    }
    const auto expiry=Model::date(account["subscriptionExpiresAt"]);
    if (Model::showExpiry(account))
      UI::elide(p,QRectF(1,22,width()-1,15),
        "订阅到期 " + QDateTime::fromMSecsSinceEpoch(expiry).toString("yyyy-MM-dd HH:mm:ss"),UI::font(11),"#6b7280");
  }
};
void addStats(QVBoxLayout *col,const QStringList &values) {
  if (values.isEmpty()) return;
  auto line=new QHBoxLayout;
  line->setSpacing(4);
  for (int i=0;i<values.size();++i) {
    const auto value=values[i];
    auto chip=UI::text(value,10,"#4b5563");
    chip->setStyleSheet("background:#f3f4f6;border-radius:3px;padding:0 5px;");
    chip->setFixedHeight(19);
    chip->setAlignment(Qt::AlignCenter);
    const QString hint=i==0?"请求次数":i==1?"Token 数量":
        value.startsWith("A ")? "账号计费":value.startsWith("U ")?"用户计费":
        "按 7 天已用比例推算：账号费用 ÷ 已用比例";
    chip->setToolTip(hint+" · "+value);
    line->addWidget(chip);
  }
  line->addStretch();
  col->addLayout(line);
  col->addSpacing(4);
}
} // namespace
Detail::Detail(Controller *controller) : Frame("detail", true), c(controller) {
  header("额度明细", false, 35);
  scroll = new QScrollArea;
  scroll->setWidgetResizable(true);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  auto body = new QWidget;
  list = new QVBoxLayout(body);
  list->setContentsMargins(0, 0, 0, 0);
  list->setSpacing(0);
  scroll->setWidget(body);
  root->addWidget(scroll, 1);
  auto footer = new QWidget;
  footer->setFixedHeight(28);
  footer->setStyleSheet("background:#f1f5f3;");
  auto row = new QHBoxLayout(footer);
  row->setContentsMargins(10, 0, 10, 0);
  row->setSpacing(6);
  timestamp = UI::text("", 11, Model::muted);
  status = UI::text("", 11, Model::muted);
  row->addWidget(timestamp, 3);
  row->addWidget(status, 2);
  root->addWidget(footer);
  connect(c, &Controller::changed, this, &Detail::sync);
  connect(&timer, &QTimer::timeout, this, [this] {
    if (isVisible()) {
      const auto meters = findChildren<Meter *>();
      for (auto m : meters)
        m->update();
    }
  });
}
void Detail::showEvent(QShowEvent *e) {
  Frame::showEvent(e);
  sync();
  timer.start(1000);
}
void Detail::hideEvent(QHideEvent *e) {
  timer.stop();
  Frame::hideEvent(e);
}
void Detail::releaseContents() {
  UI::clear(list);
  signature.clear();
}
void Detail::sync() {
  if (!isVisible())
    return;
  auto state = c->state;
  timestamp->setText("采集于 " + Model::time(state["lastRefresh"]));
  auto con = state["connection"].toObject();
  status->setText(con["message"].toString());
  status->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  status->setToolTip(state["error"].toString(con["message"].toString()));
  auto next = QJsonDocument(J{{"quotas", state["quotas"]},
                              {"s", c->s},
                              {"status", con["status"]}})
                  .toJson(QJsonDocument::Compact);
  if (next == signature)
    return;
  signature = next;
  UI::clear(list);
  auto accounts = state["quotas"].toArray();
  if (accounts.isEmpty()) {
    auto empty = UI::text(con["message"].toString(), 12, Model::muted);
    empty->setContentsMargins(12, 16, 12, 16);
    list->addWidget(empty);
  }
  for (auto v : accounts) {
    auto a = v.toObject();
    auto card = new QWidget;
    card->setStyleSheet("background:white;");
    auto col = new QVBoxLayout(card);
    col->setContentsMargins(10, 9, 10, 8);
    col->setSpacing(0);
    auto title = new QHBoxLayout;
    title->setSpacing(5);
    auto label = UI::text(Model::alias(a, c->s), 12, Model::ink, true);
    label->setToolTip(a["name"].toString());
    title->addWidget(label, 1);
    label->setFixedHeight(17);
    title->addWidget(UI::text(a["error"].isString()     ? "缓存"
                              : a["status"] == "active" ? "可用"
                              : a["status"] == "inactive"
                                  ? "停用"
                                  : a["status"].toString(),
                              11, Model::muted));
    col->addLayout(title);
    col->addSpacing(4);
    col->addWidget(new SubscriptionBadges(a));
    col->addSpacing(7);
    const auto periods = Model::periods(a, c->s, true);
    const bool split = periods.size()>1 && (!Model::stats(a,"five").isEmpty() || !Model::stats(a,"seven").isEmpty());
    if (split) {
      addStats(col,Model::stats(a,"five"));
      col->addWidget(new Meter(c,a,"five",true));
      col->addSpacing(6);
    }
    addStats(col,Model::stats(a,"seven"));
    auto progress = new QHBoxLayout;
    progress->setSpacing(8);
    for (auto period : periods)
      if (!split || period!="five")
        progress->addWidget(new Meter(c, a, period, true), 1);
    if (c->s["showConcurrency"].toBool())
      progress->addWidget(new Concurrency(c, a, 28));
    col->addLayout(progress);
    if (c->s["showResetCount"].toBool()) {
      col->addSpacing(6);
      auto row = new QHBoxLayout;
      row->addWidget(UI::text("重置次数", 11, Model::muted));
      row->addStretch();
      row->addWidget(UI::text(Model::creditText(a), 11, Model::ink, true));
      col->addLayout(row);
    }
    if (c->s["showResetExpiry"].toBool() && Model::credits(a) &&
        a["resetCredits"].toObject()["available"].toInt()>0 &&
        Model::date(a["resetCredits"].toObject()["nearestExpiresAt"])) {
      auto row = new QHBoxLayout;
      row->addWidget(UI::text("最近重置卡到期", 11, Model::muted));
      row->addStretch();
      row->addWidget(UI::text(
          Model::time(a["resetCredits"].toObject()["nearestExpiresAt"]), 11,
          Model::muted));
      col->addLayout(row);
    }
    for (auto key : {"error", "resetCreditsError"})
      if (a[key].isString()) {
        auto error = UI::text(a[key].toString(), 11, Model::danger);
        error->setWordWrap(true);
        col->addWidget(error);
      }
    list->addWidget(card);
    auto divider = new QWidget;
    divider->setFixedHeight(1);
    divider->setStyleSheet("background:#e0e6e2;");
    list->addWidget(divider);
  }
  list->addStretch();
}
