#include "ui.h"
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QIntValidator>
#include <QJsonDocument>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QScrollBar>
#include <QSlider>
#include <climits>

namespace {
QWidget *right(QWidget *child) {
  auto box = new QWidget;
  box->setFixedWidth(182);
  auto l = new QHBoxLayout(box);
  l->setContentsMargins(0, 0, 0, 0);
  l->addStretch();
  l->addWidget(child);
  return box;
}
QWidget *divider() {
  auto w = new QWidget;
  w->setFixedHeight(1);
  w->setStyleSheet("background:#e0e6e2;");
  return w;
}
class SV : public QWidget {
public:
  QColor value;
  std::function<void(QColor)> changed;
  SV(QColor c) : value(c) {
    setFixedHeight(130);
    setCursor(Qt::CrossCursor);
  }
  void paintEvent(QPaintEvent *) override {
    QPainter p(this);
    p.fillRect(rect(), QColor::fromHsvF(std::max(0., double(value.hsvHueF())), 1, 1));
    QLinearGradient white(0, 0, width(), 0);
    white.setColorAt(0, Qt::white);
    white.setColorAt(1, Qt::transparent);
    p.fillRect(rect(), white);
    QLinearGradient black(0, 0, 0, height());
    black.setColorAt(0, Qt::transparent);
    black.setColorAt(1, Qt::black);
    p.fillRect(rect(), black);
    p.setPen(QPen(Qt::white, 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(value.hsvSaturationF() * width(),
                          (1 - value.valueF()) * height()),
                  4, 4);
  }
  void pick(QMouseEvent *e) {
    value =
        QColor::fromHsvF(std::max(0., double(value.hsvHueF())),
                         std::clamp(e->position().x() / width(), 0., 1.),
                         1 - std::clamp(e->position().y() / height(), 0., 1.));
    update();
    if (changed)
      changed(value);
  }
  void mousePressEvent(QMouseEvent *e) override {
    if (e->button() == Qt::LeftButton)
      pick(e);
  }
  void mouseMoveEvent(QMouseEvent *e) override {
    if (e->buttons() & Qt::LeftButton)
      pick(e);
  }
};
QString colorPicker(QWidget *anchor, QString initial) {
  QDialog dialog(anchor->window(), Qt::Popup | Qt::FramelessWindowHint);
  dialog.setObjectName("colorPicker");
  dialog.setStyleSheet("QDialog#colorPicker{background:white;border:1px solid "
                       "#e0e6e2;border-radius:4px;}");
  dialog.setFixedWidth(260);
  auto l = new QVBoxLayout(&dialog);
  l->setContentsMargins(12, 12, 12, 12);
  l->setSpacing(10);
  auto sv = new SV(QColor(initial));
  l->addWidget(sv);
  auto hue = new QSlider(Qt::Horizontal);
  hue->setRange(0, 359);
  hue->setValue(std::max(0, QColor(initial).hsvHue()));
  l->addWidget(hue);
  auto hex = new QLineEdit(initial);
  hex->setAccessibleName("颜色值");
  l->addWidget(hex);
  auto chips = new QHBoxLayout;
  for (QString value :
       {"#22c55e", "#f59e0b", "#ef4444", "#409eff", "#83cbaa", "#26322e"}) {
    auto b = UI::button("");
    b->setFixedSize(22, 18);
    b->setStyleSheet("background:" + value + ";border:0;border-radius:3px;");
    QObject::connect(b, &QPushButton::clicked, &dialog, [=] {
      sv->value = QColor(value);
      sv->update();
      hex->setText(value);
      hue->setValue(std::max(0, sv->value.hsvHue()));
    });
    chips->addWidget(b);
  }
  chips->addStretch();
  l->addLayout(chips);
  sv->changed = [=](QColor c) { hex->setText(c.name()); };
  QObject::connect(hue, &QSlider::valueChanged, &dialog, [=](int v) {
    sv->value = QColor::fromHsvF(v / 360., sv->value.hsvSaturationF(),
                                 sv->value.valueF());
    sv->update();
    hex->setText(sv->value.name());
  });
  QObject::connect(hex, &QLineEdit::editingFinished, &dialog, [=] {
    QColor c(hex->text());
    if (c.isValid() && hex->text().size() == 7) {
      sv->value = c;
      sv->update();
      QSignalBlocker block(hue);
      hue->setValue(std::max(0, c.hsvHue()));
    }
  });
  auto buttons = new QHBoxLayout;
  buttons->addStretch();
  auto cancel = UI::button("取消"), ok = UI::button("确定", true);
  buttons->addWidget(cancel);
  buttons->addWidget(ok);
  l->addLayout(buttons);
  QObject::connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
  QObject::connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
  dialog.adjustSize();
  auto point =
      anchor->mapToGlobal(QPoint(anchor->width() - 260, -dialog.height() - 8));
  auto work = anchor->screen()->availableGeometry();
  point.setX(std::clamp(point.x(), work.left() + 8,
                        std::max(work.left() + 8, work.right() - 268)));
  if (point.y() < work.top() + 8)
    point.setY(anchor->mapToGlobal(QPoint(0, anchor->height() + 8)).y());
  dialog.move(point);
  return dialog.exec() == QDialog::Accepted ? sv->value.name() : QString();
}
class Preview : public QWidget {
public:
  Controller *c;
  Preview(Controller *c) : c(c) { setMinimumHeight(42); }
  void paintEvent(QPaintEvent *) override {
    QPainter p(this);
    auto f = UI::font(c->s["fontSize"].toInt(), c->s["fontBold"].toBool());
    p.setFont(f);
    p.setPen(Model::ink);
    p.drawText(QRect(0, 0, 70, height()), Qt::AlignVCenter, "Claude1");
    UI::meter(p, QRectF(76, 10, std::min(100, width() - 80), 22),
              J{{"used", 32}}, c->s, "five");
    if (width() > 240)
      UI::meter(p, QRectF(188, 10, std::min(100, width() - 192), 22),
                J{{"used", 84}}, c->s, "seven");
  }
};
} // namespace
Settings::Settings(Controller *controller) : Frame("settings"), c(controller) {
  resize(520, 568);
  setMinimumSize(470, 420);
  header("设置");
  auto bar = new QWidget;
  bar->setFixedHeight(36);
  auto row = new QHBoxLayout(bar);
  row->setContentsMargins(13, 4, 13, 4);
  row->setSpacing(4);
  QStringList labels{"显示", "刷新", "样式", "连接", "账号"};
  for (int i = 0; i < labels.size(); i++) {
    auto b = UI::button(labels[i]);
    b->setProperty("tab", true);
    b->setCheckable(true);
    b->setFixedHeight(28);
    row->addWidget(b, 1);
    tabs.append(b);
    QObject::connect(b, &QPushButton::clicked, this, [this, i] { setTab(i); });
  }
  root->addWidget(bar);
  root->addWidget(divider());
  scroll = new QScrollArea;
  scroll->setWidgetResizable(true);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  auto body = new QWidget;
  pane = new QVBoxLayout(body);
  pane->setContentsMargins(13, 9, 13, 12);
  pane->setSpacing(0);
  scroll->setWidget(body);
  root->addWidget(scroll, 1);
  root->addWidget(divider());
  auto footer = new QWidget;
  footer->setFixedHeight(28);
  auto f = new QHBoxLayout(footer);
  f->setContentsMargins(12, 0, 12, 0);
  foot = UI::text("", 11, Model::muted);
  selected = UI::text("", 11, Model::muted);
  f->addWidget(foot, 1);
  f->addWidget(selected);
  root->addWidget(footer);
  auto con = c->state["connection"].toObject();
  server = con["server"].toString();
  username = con["username"].toString();
  QObject::connect(c, &Controller::changed, this, &Settings::sync);
  build();
}
void Settings::row(QString label, QWidget *control, bool subdued) {
  auto w = new QWidget;
  w->setMinimumHeight(34);
  auto l = new QHBoxLayout(w);
  l->setContentsMargins(0, 2, 0, 2);
  l->setSpacing(10);
  l->addWidget(UI::text(label, 12, subdued ? Model::muted : Model::ink), 1);
  l->addWidget(control);
  pane->addWidget(w);
}
void Settings::note(QString value) {
  auto label = UI::text(value, 11, Model::muted);
  label->setWordWrap(true);
  label->setContentsMargins(0, 4, 0, 6);
  pane->addWidget(label);
}
void Settings::group(QString label, bool separator) {
  if (separator) {
    pane->addSpacing(10);
    pane->addWidget(divider());
  }
  auto t = UI::text(label, 12, Model::ink, true);
  t->setContentsMargins(0, 10, 0, 6);
  pane->addWidget(t);
}
void Settings::patch(QString key, QJsonValue v) {
  c->command("settings", {{"patch", J{{key, v}}}}, [this](Result r) {
    message = r.error;
    sync();
  });
}
void Settings::toggle(QString key, QString label) {
  auto w = new Toggle(label, c->s[key].toBool());
  w->setObjectName(key);
  controls[key] = w;
  QObject::connect(w, &QAbstractButton::clicked, this,
                   [this, key](bool on) { patch(key, on); });
  bindings.append([this, key, w] { w->sync(c->s[key].toBool()); });
  row(label, right(w));
}
void Settings::number(QString key, QString label, QString unit) {
  auto value = new QLineEdit;
  value->setObjectName(key);
  value->setAccessibleName(label);
  value->setAlignment(Qt::AlignRight);
  value->setFixedSize(90, 28);
  value->setValidator(new QIntValidator(1, INT_MAX, value));
  value->setText(QString::number(c->s[key].toInt()));
  controls[key] = value;
  auto w = new QWidget;
  w->setFixedWidth(182);
  auto l = new QHBoxLayout(w);
  l->setContentsMargins(0, 0, 0, 0);
  l->setSpacing(8);
  l->addStretch();
  l->addWidget(value);
  auto u = UI::text(unit, 12, Model::muted);
  u->setFixedWidth(28);
  l->addWidget(u);
  QObject::connect(value, &QLineEdit::editingFinished, this,
                   [this, key, value] {
                     if (value->hasAcceptableInput())
                       patch(key, value->text().toInt());
                     else
                       value->setText(QString::number(c->s[key].toInt()));
                   });
  bindings.append([this, key, value] {
    if (!value->hasFocus())
      value->setText(QString::number(c->s[key].toInt()));
  });
  row(label, w);
}
void Settings::choice(QString key, QString label, QStringList values,
                      QStringList labels) {
  auto combo = new QComboBox;
  combo->setObjectName(key);
  combo->setAccessibleName(label);
  combo->setFixedSize(182, 28);
  combo->addItems(labels);
  combo->setCurrentIndex(values.indexOf(c->s[key].toString()));
  controls[key] = combo;
  QObject::connect(
      combo, qOverload<int>(&QComboBox::activated), this,
      [this, key, values](int index) { patch(key, values.value(index)); });
  bindings.append([this, key, combo, values] {
    QSignalBlocker block(combo);
    combo->setCurrentIndex(values.indexOf(c->s[key].toString()));
  });
  row(label, combo);
}
void Settings::setTab(int value) {
  value = std::clamp(value, 0, 4);
  if (tab == value)
    return;
  tab = value;
  message.clear();
  if (loaded)
    build();
}
void Settings::build() {
  loaded = true;
  rebuilding = true;
  bindings.clear();
  controls.clear();
  UI::clear(pane);
  for (int i = 0; i < tabs.size(); i++)
    tabs[i]->setChecked(tab == i);
  if (tab == 0)
    display();
  else if (tab == 1)
    refreshPage();
  else if (tab == 2)
    style();
  else if (tab == 3)
    connectPage();
  else
    accounts();
  pane->addStretch();
  accountSignature = pageSignature();
  rebuilding = false;
  sync();
  scroll->verticalScrollBar()->setValue(0);
}
QByteArray Settings::pageSignature() const {
  if (tab == 3)
    return QJsonDocument(c->state["connection"].toObject()).toJson(QJsonDocument::Compact);
  if (tab != 4)
    return {};
  A rows;
  for (auto item : c->state["available"].toArray()) {
    const auto a = item.toObject();
    rows.append(A{a["id"], a["name"], a["platform"], a["planType"],
                  a["resetCredits"], a["resetCreditsError"]});
  }
  return QJsonDocument(rows).toJson(QJsonDocument::Compact);
}
void Settings::sync() {
  if (rebuilding || !loaded || !isVisible())
    return;
  auto con = c->state["connection"].toObject();
  if (pageSignature() != accountSignature) {
    auto input = qobject_cast<QLineEdit *>(focusWidget());
    const bool editing = tab == 4 && input && input->objectName().startsWith("alias");
    const QString editingName = editing ? input->objectName() : QString();
    const QString draft = editing ? input->text() : QString();
    const int cursor = editing ? input->cursorPosition() : 0;
    int old = scroll->verticalScrollBar()->value();
    build();
    if (editing && controls.contains(editingName)) {
      auto restored = static_cast<QLineEdit *>(controls.value(editingName));
      restored->setText(draft);
      restored->setCursorPosition(cursor);
      restored->setFocus();
    }
    scroll->verticalScrollBar()->setValue(old);
    return;
  }
  for (auto &f : bindings)
    f();
  selected->setText(
      QString("已选 %1 个账号").arg(c->state["quotas"].toArray().size()));
  foot->setText(message.isEmpty() ? con["status"] == "demo"
                                        ? "演示数据"
                                        : con["message"].toString()
                                  : message);
  foot->setToolTip(foot->text());
  if (tab == 2)
    for (auto child : scroll->findChildren<QWidget *>())
      child->update();
}
void Settings::run(QString action, J args) {
  c->command(action, args, [this, action](Result r) {
    message = r.error;
    if (action == "login" || action == "logout") {
      password.clear();
      if (isVisible())
        build();
    } else
      sync();
  });
}
void Settings::display() {
  toggle("aggregateAccounts", "合并账号额度");
  choice("metric", "百分比含义", {"used", "remaining"}, {"已用", "剩余"});
  for (auto pair : QList<QPair<QString, QString>>{
           {"showIndividualNames", "分开时显示账号名称"},
           {"showAggregateName", "合并时显示账号名称"},
           {"showFive", "显示 5 小时额度"},
           {"showSeven", "显示 7 天额度"},
           {"showResetCount", "显示重置次数"},
           {"showResetExpiry", "显示最近重置卡到期"},
           {"showConcurrency", "显示并发数量"},
           {"autoCollapse", "贴边自动收起"}})
    toggle(pair.first, pair.second);
  choice("summary", "贴边切换", {"five", "seven", "rotate"},
         {"仅 5h", "仅 7d", "5h / 7d 轮播"});
  toggle("fadeInactive", "失焦时半透明");
  auto wrap = new QWidget;
  wrap->setFixedWidth(182);
  auto l = new QHBoxLayout(wrap);
  l->setContentsMargins(0, 0, 0, 0);
  l->setSpacing(8);
  auto slider = new QSlider(Qt::Horizontal);
  slider->setObjectName("inactiveOpacity");
  slider->setAccessibleName("失焦不透明度");
  slider->setRange(20, 100);
  slider->setValue(c->s["inactiveOpacity"].toInt());
  controls["inactiveOpacity"] = slider;
  auto label = UI::text("", 11, Model::muted);
  label->setFixedWidth(35);
  label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  l->addWidget(slider, 1);
  l->addWidget(label);
  QObject::connect(slider, &QSlider::valueChanged, this, [label](int v) {
    label->setText(QString::number(v) + "%");
  });
  QObject::connect(slider, &QSlider::sliderReleased, this, [this, slider] {
    patch("inactiveOpacity", slider->value());
  });
  QObject::connect(slider, &QSlider::valueChanged, this, [this, slider](int v) {
    if (!slider->isSliderDown())
      patch("inactiveOpacity", v);
  });
  bindings.append([this, slider, label] {
    slider->setEnabled(c->s["fadeInactive"].toBool());
    if (!slider->isSliderDown()) {
      QSignalBlocker b(slider);
      slider->setValue(c->s["inactiveOpacity"].toInt());
    }
    label->setText(QString::number(slider->value()) + "%");
  });
  row("失焦不透明度", wrap);
}
void Settings::refreshPage() {
  toggle("autoStart", "开机自启动");
  note("额度由 Radar Server 定时采集，连接后自动同步。");
  number("rotateSeconds", "账号轮播间隔", "秒");
  number("updateCheckMinutes", "版本检查间隔", "分钟");
  note("启动时检查一次，之后按此间隔检查新版本。");
  auto last = UI::text("", 12, Model::muted),
       interval = UI::text("", 12, Model::muted);
  bindings.append([this, last, interval] {
    last->setText(Model::time(c->state["lastRefresh"]));
    auto seconds = c->state["intervalSeconds"].toInt();
    interval->setText(seconds ? QString::number(seconds) + " 秒" : "--");
  });
  row("服务端采集间隔", interval, true);
  row("最近采集", last, true);
}
void Settings::style() {
  group("尺寸");
  for (auto pair :
       QList<QPair<QString, QString>>{{"barWidth", "进度条宽度"},
                                      {"nameWidth", "名称宽度"},
                                      {"topWidth", "顶部 / 底部宽度"},
                                      {"sideWidth", "两侧贴边宽度"},
                                      {"concurrencyWidth", "并发卡片宽度"},
                                      {"countdownFontSize", "重置倒计时字号"}})
    number(pair.first, pair.second);
  group("进度状态色");
  bool remaining = c->s["metric"] == "remaining";
  QStringList labels =
      remaining ? QStringList{"正常 >50%", "注意 21%–50%", "接近耗尽 ≤20%"}
                : QStringList{"正常 <75%", "注意 75%–89%", "接近耗尽 ≥90%"};
  QStringList keys{"normalColor", "warningColor", "criticalColor"};
  for (int i = 0; i < 3; i++) {
    auto wrap = new QWidget;
    wrap->setFixedHeight(46);
    auto l = new QHBoxLayout(wrap);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(8);
    auto label = UI::text(labels[i], 11);
    label->setFixedWidth(116);
    l->addWidget(label);
    auto chip = UI::button("");
    chip->setObjectName(keys[i]);
    chip->setAccessibleName(labels[i] + "颜色");
    chip->setFixedSize(30, 28);
    auto key = keys[i];
    QObject::connect(chip, &QPushButton::clicked, this, [this, chip, key] {
      auto color = colorPicker(chip, c->s[key].toString());
      if (!color.isEmpty())
        patch(key, color);
    });
    l->addWidget(chip);
    auto hex = UI::text("", 11);
    hex->setFixedWidth(78);
    l->addWidget(hex);
    J a{{"five", J{{"used", remaining ? QList<int>{25, 65, 85}[i]
                                      : QList<int>{50, 80, 95}[i]}}}};
    auto preview = new Meter(c, a, "five");
    l->addWidget(preview, 1);
    bindings.append([this, chip, hex, key] {
      chip->setStyleSheet("background:" + c->s[key].toString() +
                          ";border:3px solid white;outline:1px solid "
                          "#e0e6e2;border-radius:4px;");
      hex->setText(c->s[key].toString());
    });
    pane->addWidget(wrap);
  }
  group("文字", true);
  number("fontSize", "界面字号");
  toggle("fontBold", "文字加粗");
  toggle("textOutline", "进度条文字描边");
  auto buttons = new QWidget;
  auto l = new QHBoxLayout(buttons);
  l->setContentsMargins(0, 0, 0, 0);
  l->setSpacing(4);
  auto import = UI::button("↥  导入"), remove = UI::button("删除");
  l->addWidget(import);
  l->addWidget(remove);
  QObject::connect(import, &QPushButton::clicked, this,
                   [this] { run("fontImport"); });
  QObject::connect(remove, &QPushButton::clicked, this,
                   [this] { run("fontRemove"); });
  bindings.append([this, remove] {
    remove->setEnabled(!c->s["fontName"].toString().isEmpty());
  });
  row("自定义 TTF 字体", buttons);
  auto name = UI::text("", 11, Model::muted);
  name->setAlignment(Qt::AlignRight);
  bindings.append([this, name] {
    name->setText(c->s["fontName"].toString().isEmpty()
                      ? "Segoe UI / 系统字体"
                      : c->s["fontName"].toString());
  });
  pane->addWidget(name);
  pane->addSpacing(12);
  pane->addWidget(divider());
  pane->addWidget(new Preview(c));
}
void Settings::connectPage() {
  auto status =
      UI::text(c->state["connection"].toObject()["message"].toString(), 11,
               QColor("#187552"));
  status->setMinimumHeight(22);
  pane->addWidget(status);
  auto field = [this](QString label, QString value, QString key,
                      bool secret = false) {
    auto box = new QWidget;
    auto l = new QVBoxLayout(box);
    l->setContentsMargins(0, 0, 0, 8);
    l->setSpacing(4);
    l->addWidget(UI::text(label, 11, Model::muted));
    auto input = new QLineEdit(value);
    input->setObjectName(key);
    input->setAccessibleName(label);
    input->setEchoMode(secret ? QLineEdit::Password : QLineEdit::Normal);
    input->setFixedHeight(28);
    if (key == "server")
      input->setPlaceholderText("https://radar.example.com");
    QObject::connect(input, &QLineEdit::textChanged, this,
                     [this, key](QString v) {
                       if (key == "server")
                         server = v;
                       else if (key == "username")
                         username = v;
                       else
                         password = v;
                     });
    controls[key] = input;
    l->addWidget(input);
    return box;
  };
  note("使用 Radar Server 分配的只读账号登录。");
  pane->addWidget(field("Radar Server 地址", server, "server"));
  auto fields = new QHBoxLayout;
  fields->setSpacing(10);
  fields->addWidget(field("查看账号", username, "username"), 1);
  fields->addWidget(field("密码", password, "password", true), 1);
  pane->addLayout(fields);
  auto statusValue = c->state["connection"].toObject()["status"].toString();
  toggle("rememberSession", "记住登录");
  auto buttons = new QWidget;
  auto l = new QHBoxLayout(buttons);
  l->setContentsMargins(0, 0, 0, 0);
  l->setSpacing(8);
  auto logout = UI::button("退出登录"),
       login = UI::button("登录", true);
  logout->setEnabled(statusValue != "disconnected");
  login->setEnabled(statusValue != "authenticating");
  login->setObjectName("login");
  QObject::connect(logout, &QPushButton::clicked, this,
                   [this] { run("logout"); });
  QObject::connect(login, &QPushButton::clicked, this, [this] {
    run("login", {{"server", server}, {"username", username}, {"password", password}});
  });
  l->addWidget(logout);
  l->addWidget(login);
  pane->addSpacing(12);
  row("", buttons);
  toggle("demo", "演示数据");
}
void Settings::accounts() {
  auto list = c->state["available"].toArray();
  if (list.isEmpty()) {
    note("登录后可选择上游账号并设置别名");
    return;
  }
  for (auto v : list) {
    auto a = v.toObject();
    int id = a["id"].toInt();
    auto card = new QWidget;
    auto l = new QVBoxLayout(card);
    l->setContentsMargins(0, 9, 0, 10);
    l->setSpacing(5);
    auto head = new QHBoxLayout;
    head->setSpacing(8);
    auto toggle = new Toggle("选择" + a["name"].toString(),
                             c->s["selectedIds"].toArray().contains(id));
    toggle->setObjectName("account" + QString::number(id));
    QObject::connect(toggle, &QAbstractButton::clicked, this,
                     [this, id](bool on) {
                       auto ids = c->s["selectedIds"].toArray();
                       if (on && !ids.contains(id))
                         ids.append(id);
                       else if (!on) {
                         for (int i = ids.size() - 1; i >= 0; i--)
                           if (ids[i] == id)
                             ids.removeAt(i);
                       }
                       patch("selectedIds", ids);
                     });
    bindings.append([this, toggle, id] {
      toggle->sync(c->s["selectedIds"].toArray().contains(id));
    });
    head->addWidget(toggle);
    head->addWidget(UI::text(a["name"].toString(), 12, Model::ink, true), 1);
    head->addWidget(UI::text(Model::platform(a["platform"].toString()) + " · " +
                                 Model::subscription(a),
                             11, Model::muted));
    l->addLayout(head);
    auto aliasRow = new QHBoxLayout;
    aliasRow->addWidget(UI::text("别名", 11, Model::muted));
    auto alias = new QLineEdit(
        c->s["aliases"].toObject()[QString::number(id)].toString());
    alias->setAccessibleName(a["name"].toString() + "别名");
    alias->setObjectName("alias" + QString::number(id));
    controls[alias->objectName()] = alias;
    alias->setFixedHeight(28);
    alias->setMaxLength(40);
    alias->setPlaceholderText("在浮球中显示的名称");
    QObject::connect(alias, &QLineEdit::editingFinished, this,
                     [this, id, alias] {
                       auto aliases = c->s["aliases"].toObject();
                       aliases[QString::number(id)] = alias->text();
                       patch("aliases", aliases);
                     });
    aliasRow->addWidget(alias, 1);
    l->addLayout(aliasRow);
    auto resetRow = new QHBoxLayout;
    resetRow->addWidget(UI::text("重置次数", 11, Model::muted));
    resetRow->addWidget(UI::text(Model::creditText(a), 11, Model::ink, true));
    resetRow->addStretch();
    l->addLayout(resetRow);
    if (Model::credits(a) &&
        a["resetCredits"].toObject()["available"].toInt() > 0 &&
        Model::date(a["resetCredits"].toObject()["nearestExpiresAt"]))
      l->addWidget(UI::text(
          "最近重置卡到期 " +
              Model::time(a["resetCredits"].toObject()["nearestExpiresAt"]),
          11, Model::muted));
    if (a["resetCreditsError"].isString()) {
      auto error =
          UI::text(a["resetCreditsError"].toString(), 11, Model::danger);
      error->setWordWrap(true);
      l->addWidget(error);
    }
    pane->addWidget(card);
    pane->addWidget(divider());
  }
}
void Settings::showEvent(QShowEvent *e) {
  Frame::showEvent(e);
  if (!loaded)
    build();
  sync();
}
void Settings::releaseContents() {
  bindings.clear();
  controls.clear();
  UI::clear(pane);
  accountSignature.clear();
  loaded = false;
}
