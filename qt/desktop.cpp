#include "desktop.h"
#include "platform.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QFileInfo>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QLineEdit>
#include <QPainter>
#include <QSaveFile>
#include <QScreen>
#include <QSlider>
#include <QWindow>
#include <algorithm>
#include <climits>
#include <cmath>
#include <dwmapi.h>
namespace {
constexpr UINT trayMessage = WM_APP + 42, quitMessage = WM_APP + 43,
               activateMessage = WM_APP + 44;
class AboutMark : public QWidget {
public:
  AboutMark() { setFixedHeight(34); }
  void paintEvent(QPaintEvent *) override {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(QColor("#34554d"), 1.5));
    painter.drawEllipse(QPointF(width() / 2., height() / 2.), 12, 12);
    painter.setFont(UI::font(19));
    painter.drawText(rect(), Qt::AlignCenter, "i");
  }
};
QScreen *cursorScreen() {
  POINT p{};
  GetCursorPos(&p);
  MONITORINFOEXW mi{};
  mi.cbSize = sizeof(mi);
  GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi);
  for (auto s : QGuiApplication::screens())
    if (s->name() == QString::fromWCharArray(mi.szDevice))
      return s;
  return QGuiApplication::primaryScreen();
}
QPoint cursor() {
  auto s = cursorScreen();
  POINT p{};
  GetCursorPos(&p);
  MONITORINFO mi{sizeof(mi)};
  GetMonitorInfoW(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi);
  return s->geometry().topLeft() +
         QPoint(qRound((p.x - mi.rcMonitor.left) / s->devicePixelRatio()),
                qRound((p.y - mi.rcMonitor.top) / s->devicePixelRatio()));
}
QScreen *screen(QRect r) {
  auto s = QGuiApplication::screenAt(r.center());
  return s ? s : QGuiApplication::primaryScreen();
}
QRect fit(QRect r, QRect work, QString edge = {}) {
  r.setSize(r.size().boundedTo(work.size()).expandedTo(QSize(1, 1)));
  r.moveLeft(std::clamp(r.x(), work.left(),
                        std::max(work.left(), work.right() - r.width() + 1)));
  r.moveTop(std::clamp(r.y(), work.top(),
                       std::max(work.top(), work.bottom() - r.height() + 1)));
  if (edge == "left")
    r.moveLeft(work.left());
  if (edge == "right")
    r.moveRight(work.right());
  if (edge == "top")
    r.moveTop(work.top());
  if (edge == "bottom")
    r.moveBottom(work.bottom());
  return r;
}
QString snap(QRect r, QRect work) {
  QList<QPair<int, QString>> ds{{abs(r.left() - work.left()), "left"},
                                {abs(r.right() - work.right()), "right"},
                                {abs(r.top() - work.top()), "top"},
                                {abs(r.bottom() - work.bottom()), "bottom"}};
  auto best = std::min_element(
      ds.begin(), ds.end(), [](auto a, auto b) { return a.first < b.first; });
  return best->first <= 20 ? best->second : QString();
}
HICON makeIcon(bool red) {
  HICON base = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),
                                             MAKEINTRESOURCEW(101), IMAGE_ICON,
                                             32, 32, LR_DEFAULTCOLOR));
  if (!red)
    return base;
  BITMAPINFO info{};
  info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
  info.bmiHeader.biWidth = 32;
  info.bmiHeader.biHeight = -32;
  info.bmiHeader.biPlanes = 1;
  info.bmiHeader.biBitCount = 32;
  info.bmiHeader.biCompression = BI_RGB;
  void *pixels = nullptr;
  HDC dc = CreateCompatibleDC(nullptr);
  auto bitmap =
      CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
  auto old = SelectObject(dc, bitmap);
  memset(pixels, 0, 32 * 32 * 4);
  DrawIconEx(dc, 0, 0, base, 32, 32, 0, nullptr, DI_NORMAL);
  auto values = static_cast<DWORD *>(pixels);
  for (int y = 0; y < 14; y++)
    for (int x = 18; x < 32; x++) {
      double d = pow(x - 25., 2) + pow(y - 7., 2);
      if (d <= 36)
        values[y * 32 + x] = d > 20 ? 0xffffffff : 0xffef4444;
    }
  auto mask = CreateBitmap(32, 32, 1, 1, nullptr);
  ICONINFO ii{};
  ii.fIcon = true;
  ii.hbmColor = bitmap;
  ii.hbmMask = mask;
  auto result = CreateIconIndirect(&ii);
  SelectObject(dc, old);
  DeleteObject(bitmap);
  DeleteObject(mask);
  DeleteDC(dc);
  DestroyIcon(base);
  return result;
}
void firstPaint(Frame *w) {
  w->ensurePolished();
  if (w->layout())
    w->layout()->activate();
  // A layered Qt window remains transparent until its first backing-store
  // flush; an extra full-size offscreen render only duplicates that buffer.
  w->show();
}
} // namespace
Desktop *Desktop::instance = nullptr;
Desktop::Desktop(Controller *controller) : c(controller) {
  instance = this;
  qApp->installNativeEventFilter(this);
  qApp->setQuitOnLastWindowClosed(false);
  qApp->setStyleSheet(UI::stylesheet());
  WNDCLASSW wc{};
  wc.lpfnWndProc = hostProc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.lpszClassName = L"Sub2APIRadarQtTray";
  RegisterClassW(&wc);
  host = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName,
                         L"Sub2API Radar Qt Main", WS_POPUP, 0, 0, 0, 0,
                         nullptr, nullptr, wc.hInstance, nullptr);
  taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
  icon = makeIcon(false);
  badge = makeIcon(true);
  tray.cbSize = sizeof(tray);
  tray.hWnd = host;
  tray.uID = 1;
  tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
  tray.uCallbackMessage = trayMessage;
  tray.hIcon = icon;
  wcscpy_s(tray.szTip, L"Sub2API Radar · Qt");
  Shell_NotifyIconW(NIM_ADD, &tray);
  tray.uVersion = NOTIFYICON_VERSION_4;
  Shell_NotifyIconW(NIM_SETVERSION, &tray);
  hoverOpen.setSingleShot(true);
  hoverOpen.setInterval(220);
  hoverClose.setSingleShot(true);
  hoverClose.setInterval(300);
  repairTimer.setSingleShot(true);
  repairTimer.setInterval(25);
  QObject::connect(&hoverOpen, &QTimer::timeout, this, [this] {
    if (!menu && !dragging && window("floating")->isVisible() &&
        window("floating")->geometry().contains(cursor()))
      show("detail");
  });
  QObject::connect(&hoverClose, &QTimer::timeout, this, [this] {
    auto point = cursor();
    bool inside = window("floating")->isVisible() &&
                  window("floating")->geometry().contains(point);
    if (windows.contains("detail"))
      inside = inside || (windows["detail"]->isVisible() &&
                          windows["detail"]->geometry().contains(point));
    if (!inside && !dragging) {
      hide("detail");
      c->setHovered(false);
      sync();
    }
  });
  QObject::connect(&repairTimer, &QTimer::timeout, this, [this] { repair(); });
  QObject::connect(c, &Controller::changed, this, &Desktop::sync);
  QObject::connect(c, &Controller::showWindow, this, &Desktop::show);
  QObject::connect(c, &Controller::notice, this,
                   [this](QString title, QString text) {
                     Platform::message(windows.value("settings"), title, text);
                   });
  QObject::connect(c, &Controller::quitRequested, this, [this] {
    shuttingDown = true;
    EndMenu();
    qApp->quit();
  });
  for (auto range : QList<QPair<DWORD, DWORD>>{
           {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
           {EVENT_SYSTEM_MINIMIZEEND, EVENT_SYSTEM_MINIMIZEEND},
           {EVENT_SYSTEM_DESKTOPSWITCH, EVENT_SYSTEM_DESKTOPSWITCH},
           {EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW},
           {EVENT_OBJECT_REORDER, EVENT_OBJECT_REORDER},
           {EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE}}) {
    auto hook = SetWinEventHook(range.first, range.second, nullptr, winEvent, 0,
                                0, WINEVENT_OUTOFCONTEXT);
    if (hook)
      hooks.append(hook);
  }
  window("floating");
  if (c->testMode) {
    QObject::connect(&harness, &QTimer::timeout, this, &Desktop::testRequest);
    harness.start(100);
  }
  for (auto s : QGuiApplication::screens())
    QObject::connect(s, &QScreen::availableGeometryChanged, this,
                     [this] { sync(); });
  QObject::connect(qApp, &QGuiApplication::screenAdded, this,
                   [this](QScreen *s) {
                     QObject::connect(s, &QScreen::availableGeometryChanged,
                                      this, [this] { sync(); });
                     sync();
                   });
}
Desktop::~Desktop() {
  if (auto f = qobject_cast<Floating *>(windows.value("floating")))
    f->finishDrag("shutdown");
  shuttingDown = true;
  instance = nullptr;
  for (auto hook : hooks)
    UnhookWinEvent(hook);
  Shell_NotifyIconW(NIM_DELETE, &tray);
  qApp->removeNativeEventFilter(this);
  for (auto w : windows)
    delete w;
  if (host)
    DestroyWindow(host);
  if (icon)
    DestroyIcon(icon);
  if (badge)
    DestroyIcon(badge);
  if (fontId >= 0)
    QFontDatabase::removeApplicationFont(fontId);
}
Frame *Desktop::window(QString role) {
  if (windows.contains(role))
    return windows[role];
  Frame *w = nullptr;
  if (role == "floating" || role == "snap-preview") {
    auto f = new Floating(c, role == "snap-preview");
    w = f;
    if (role == "floating") {
      QObject::connect(f, &Floating::dragStarted, this, &Desktop::startDrag);
      QObject::connect(f, &Floating::dragMoved, this, &Desktop::moveDrag);
      QObject::connect(f, &Floating::dragFinished, this, &Desktop::finishDrag);
    }
  } else if (role == "detail")
    w = new Detail(c);
  else if (role == "settings")
    w = new Settings(c);
  else if (role == "about") {
    w = new Frame(role);
    w->setFixedSize(350, 236);
    w->header("关于 Sub2API Radar");
    auto content = new QWidget;
    auto l = new QVBoxLayout(content);
    l->setContentsMargins(12, 14, 12, 14);
    l->setSpacing(7);
    l->addStretch();
    auto label = [l](QString text, int size, QColor color, bool bold = false) {
      auto w = UI::text(text, size, color, bold);
      w->setAlignment(Qt::AlignCenter);
      l->addWidget(w);
    };
    // Draw this small mark directly instead of loading a symbol/color font.
    l->addWidget(new AboutMark);
    label(Model::name, 15, Model::ink, true);
    label("v" + Model::version, 12, Model::muted);
    l->addSpacing(4);
    label("Sub2API 账号额度监测工具", 12, Model::muted);
    auto link = UI::button("项目主页", false, true);
    QObject::connect(link, &QPushButton::clicked, this,
                     [] { QDesktopServices::openUrl(QUrl(Model::homepage)); });
    l->addWidget(link, 0, Qt::AlignCenter);
    l->addStretch();
    w->root->addWidget(content, 1);
  } else
    return nullptr;
  windows[role] = w;
  QObject::connect(w, &Frame::hover, this, &Desktop::hover);
  return w;
}
void Desktop::applyFont() {
  auto revision = c->state["fontRevision"].toDouble();
  QString key = c->s["fontName"].toString() + QString::number(revision);
  if (key == fontKey)
    return;
  fontKey = key;
  if (fontId >= 0)
    QFontDatabase::removeApplicationFont(fontId);
  fontId = -1;
  QFont f;
  f.setFamilies({"Segoe UI", "Microsoft YaHei"});
  if (!c->s["fontName"].toString().isEmpty()) {
    fontId = QFontDatabase::addApplicationFont(c->directory + "/custom.ttf");
    auto families = QFontDatabase::applicationFontFamilies(fontId);
    if (!families.isEmpty())
      f.setFamilies({families.first(), "Microsoft YaHei", "Segoe UI"});
  }
  f.setPixelSize(12);
  qApp->setFont(f);
  for (auto w : windows) {
    for (auto child : w->findChildren<QWidget *>()) {
      auto font = child->font();
      font.setFamilies(f.families());
      child->setFont(font);
    }
    w->update();
  }
}
void Desktop::sync() {
  if (shuttingDown)
    return;
  applyFont();
  auto f = window("floating");
  if (!dragging) {
    f->edge = c->state["edge"].toString();
    auto size =
        Model::floatingSize(c->state["quotas"].toArray(), c->s, f->edge);
    auto p = c->state["position"].toObject();
    auto origin =
        p["x"].isDouble() && p["y"].isDouble()
            ? QPoint(p["x"].toInt(), p["y"].toInt())
            : QGuiApplication::primaryScreen()->availableGeometry().center() -
                  QPoint(size.width() / 2, size.height() / 2);
    auto geometry = fit(QRect(origin, size),
                        screen(QRect(origin, size))->availableGeometry(),
                        c->s["autoCollapse"].toBool() ? f->edge : QString());
    f->setGeometry(geometry);
    if (c->state["visible"].toBool()) {
      if (!f->isVisible())
        firstPaint(f);
    } else {
      f->hide();
      hide("detail");
    }
    f->update();
  }
  bool active = c->hovered || dragging || menu;
  double opacity = c->s["fadeInactive"].toBool() && !active
                       ? c->s["inactiveOpacity"].toInt() / 100.
                       : 1.;
  if (f->windowOpacity() != opacity)
    f->setWindowOpacity(opacity);
  if (windows.contains("detail") && windows["detail"]->isVisible())
    placeDetail();
  auto update = c->state["update"].toObject()["status"].toString();
  auto current =
      QStringList{"available", "downloading", "downloaded"}.contains(update)
          ? badge
          : icon;
  if (tray.hIcon != current) {
    tray.hIcon = current;
    Shell_NotifyIconW(NIM_MODIFY, &tray);
  }
  repairTimer.start();
}
void Desktop::show(QString role) {
  if (role == "floating") {
    if (!c->state["visible"].toBool())
      c->command("visibility");
    else
      sync();
    return;
  }
  auto w = window(role);
  if (!w)
    return;
  if (role == "detail") {
    if (menu || dragging || !window("floating")->isVisible())
      return;
    placeDetail();
  } else if (role == "settings" || role == "about") {
    if (!w->isVisible()) {
      if (role == "settings" && !c->testMode &&
          !c->s["demo"].toBool() &&
          QStringList{"disconnected", "error"}.contains(
              c->state["connection"].toObject()["status"].toString()))
        static_cast<Settings *>(w)->setTab(3);
      auto work = cursorScreen()->availableGeometry();
      w->move(work.center() - QPoint(w->width() / 2, w->height() / 2));
    }
  } else if (role == "snap-preview") {
    auto f = window("floating");
    w->edge = c->state["edge"].toString().isEmpty()
                  ? "left"
                  : c->state["edge"].toString();
    auto size =
        Model::floatingSize(c->state["quotas"].toArray(), c->s, w->edge);
    w->setGeometry(
        fit(QRect(f->pos(), size), f->screen()->availableGeometry(), w->edge));
  }
  firstPaint(w);
  if (role == "settings" || role == "about") {
    w->raise();
    w->activateWindow();
  }
  if (role == "detail")
    Platform::repair(w);
  log("show", {{"surface", role}});
}
void Desktop::hide(QString role) {
  if (windows.contains(role))
    windows[role]->hide();
}
void Desktop::placeDetail() {
  auto d = window("detail"), f = window("floating");
  auto work = f->screen()->availableGeometry().adjusted(8, 8, -8, -8);
  QSize size(352,
             std::min(Model::detailHeight(c->state["quotas"].toArray(), c->s),
                      work.height()));
  size = size.boundedTo(work.size());
  QRect anchor = f->geometry();
  QList<QRect> options{
      QRect(QPoint(anchor.left(), anchor.bottom() + 7), size),
      QRect(QPoint(anchor.left(), anchor.top() - size.height() - 6), size),
      QRect(QPoint(anchor.right() + 7, anchor.top()), size),
      QRect(QPoint(anchor.left() - size.width() - 6, anchor.top()), size)};
  int score = INT_MAX;
  QRect best;
  for (auto option : options) {
    auto r = fit(option, work);
    QRect overlap = r.intersected(anchor.adjusted(-2, -2, 2, 2));
    int value = overlap.width() * overlap.height() * 100 +
                (r.topLeft() - option.topLeft()).manhattanLength();
    if (value < score) {
      score = value;
      best = r;
    }
  }
  d->setGeometry(best);
}
void Desktop::hover(QString role, bool inside) {
  if (role != "floating" && role != "detail")
    return;
  if (inside) {
    hoverClose.stop();
    c->setHovered(true);
    if (role == "floating" && !dragging && !menu)
      hoverOpen.start();
    sync();
  } else {
    hoverOpen.stop();
    hoverClose.start();
  }
}
void Desktop::startDrag(QPoint point) {
  if (dragging)
    return;
  dragging = true;
  hoverOpen.stop();
  hoverClose.stop();
  hide("detail");
  auto f = window("floating");
  offset = point - f->pos();
  f->edge = "";
  auto size = Model::floatingSize(c->state["quotas"].toArray(), c->s);
  auto target = QGuiApplication::screenAt(point);
  if (!target)
    target = f->screen();
  size = size.boundedTo(target->availableGeometry().size());
  offset.setX(std::clamp(offset.x(), 0, size.width() - 1));
  offset.setY(std::clamp(offset.y(), 0, size.height() - 1));
  f->resize(size);
  candidate.clear();
  c->setHovered(true);
  log("drag-start", Platform::inspect(f));
  moveDrag(point);
}
void Desktop::finishDrag(QString reason) {
  if (dragging) {
    dragging = false;
    hide("snap-preview");
    auto f = window("floating");
    auto r = fit(f->geometry(), f->screen()->availableGeometry(), candidate);
    c->position(
        {{"x", r.x()},
         {"y", r.y()},
         {"edge", candidate.isEmpty() ? QJsonValue() : QJsonValue(candidate)}});
    auto record = Platform::inspect(f);
    record["reason"] = reason;
    log("drag-end", record);
    hoverClose.start();
  }
}
void Desktop::moveDrag(QPoint point) {
  if (!dragging)
    return;
  auto f = window("floating");
  auto target = QGuiApplication::screenAt(point);
  if (!target)
    target = f->screen();
  auto work = target->availableGeometry();
  f->move(point - offset);
  auto r = f->geometry();
  candidate = c->s["autoCollapse"].toBool() ? snap(r, work) : QString();
  if (candidate.isEmpty())
    hide("snap-preview");
  else {
    auto preview = window("snap-preview");
    preview->edge = candidate;
    auto size =
        Model::floatingSize(c->state["quotas"].toArray(), c->s, candidate);
    preview->setGeometry(fit(QRect(r.topLeft(), size), work, candidate));
    if (!preview->isVisible())
      firstPaint(preview);
    preview->update();
  }
}
void Desktop::log(QString kind, J data) {
  QFile f(c->directory + "/window-events.jsonl");
  if (f.size() > 2 * 1024 * 1024) {
    f.remove();
  }
  if (f.open(QIODevice::WriteOnly | QIODevice::Append)) {
    data["event"] = kind;
    data["time"] = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    f.write(QJsonDocument(data).toJson(QJsonDocument::Compact) + "\n");
  }
}
void Desktop::repair(QString reason) {
  if (repairing || shuttingDown || menu)
    return;
  repairing = true;
  if (!reason.isEmpty())
    events.append(reason);
  A repairs;
  for (auto role : {"floating", "detail"}) {
    auto w = windows.value(role);
    auto result = Platform::repair(w);
    if (!result.isEmpty()) {
      result["surface"] = role;
      repairs.append(result);
    }
  }
  if (!repairs.isEmpty())
    log("topmost-repair", {{"repairs", repairs},
                           {"triggers", QJsonArray::fromStringList(events)}});
  events.clear();
  repairing = false;
}
void CALLBACK Desktop::winEvent(HWINEVENTHOOK, DWORD event, HWND hwnd,
                                LONG object, LONG child, DWORD, DWORD) {
  if (!instance || instance->shuttingDown || instance->repairing)
    return;
  if (event >= EVENT_OBJECT_CREATE &&
      (object != OBJID_WINDOW || child != CHILDID_SELF))
    return;
  if (event == EVENT_OBJECT_LOCATIONCHANGE && hwnd != GetForegroundWindow()) {
    bool ours = false;
    for (auto w : instance->windows)
      if (reinterpret_cast<HWND>(w->internalWinId()) == hwnd) {
        ours = true;
        break;
      }
    if (!ours)
      return;
  }
  auto d = instance;
  QMetaObject::invokeMethod(
      d,
      [d, event] {
        if (d->events.size() < 12)
          d->events.append(QString::number(event));
        if (!d->repairTimer.isActive())
          d->repairTimer.start();
      },
      Qt::QueuedConnection);
}
LRESULT CALLBACK Desktop::hostProc(HWND hwnd, UINT message, WPARAM wp,
                                   LPARAM lp) {
  auto d = instance;
  if (d && message == trayMessage) {
    UINT event = LOWORD(lp);
    if (event == WM_CONTEXTMENU || event == WM_RBUTTONUP ||
        event == NIN_SELECT || event == NIN_KEYSELECT) {
      if (!d->menu)
        QTimer::singleShot(0, d, [d] { d->popup(); });
      return 0;
    }
  }
  if (d && message == d->taskbarCreated) {
    Shell_NotifyIconW(NIM_ADD, &d->tray);
    Shell_NotifyIconW(NIM_SETVERSION, &d->tray);
    return 0;
  }
  if (d && message == quitMessage) {
    QTimer::singleShot(0, d, [d] { d->c->command("quit"); });
    return 0;
  }
  if (d && message == activateMessage) {
    QTimer::singleShot(0, d, [d] { d->show("settings"); });
    return 0;
  }
  return DefWindowProcW(hwnd, message, wp, lp);
}
bool Desktop::nativeEventFilter(const QByteArray &, void *message, qintptr *) {
  auto m = static_cast<MSG *>(message);
  if (m->message == WM_DISPLAYCHANGE || m->message == WM_SETTINGCHANGE)
    QTimer::singleShot(0, this, [this] { sync(); });
  return false;
}
void Desktop::popup() {
  if (menu || shuttingDown)
    return;
  menu = true;
  hoverOpen.stop();
  hoverClose.stop();
  hide("detail");
  c->setHovered(true);
  sync();
  auto popup = CreatePopupMenu();
  menuItems = {};
  auto add = [&](UINT id, QString label, UINT flags = 0) {
    auto text = label.toStdWString();
    AppendMenuW(popup, MF_STRING | flags, id, text.c_str());
    menuItems.append(J{{"label", label}, {"enabled", !(flags & MF_GRAYED)}});
  };
  auto separator = [&] {
    AppendMenuW(popup, MF_SEPARATOR, 0, nullptr);
    menuItems.append(J{{"label", ""}});
  };
  bool visible = c->state["visible"].toBool();
  add(2, visible ? "隐藏浮球" : "显示浮球", visible ? MF_CHECKED : 0);
  add(3, "设置");
  separator();
  auto u = c->state["update"].toObject();
  QString status = u["status"].toString(), label = "检查更新…";
  UINT flags = 0;
  if (u["checking"].toBool()) {
    label = "正在检查更新…";
    flags = MF_GRAYED;
  } else if (status == "available")
    label = u["error"].isString() ? "重试更新"
                                  : "更新到 v" + u["version"].toString();
  else if (status == "downloading") {
    label = QString("下载更新 %1%").arg(u["progress"].toInt());
    flags = MF_GRAYED;
  } else if (status == "downloaded")
    label = "重启安装";
  add(4, label, flags);
  add(5, "关于 Sub2API Radar");
  separator();
  add(6, "退出");
  POINT point{};
  GetCursorPos(&point);
  RECT iconRect{};
  NOTIFYICONIDENTIFIER identifier{sizeof(identifier)};
  identifier.hWnd = host;
  identifier.uID = 1;
  bool has = SUCCEEDED(Shell_NotifyIconGetRect(&identifier, &iconRect));
  if (has)
    point = {(iconRect.left + iconRect.right) / 2,
             (iconRect.top + iconRect.bottom) / 2};
  MONITORINFO monitor{sizeof(monitor)};
  GetMonitorInfoW(MonitorFromPoint(point, MONITOR_DEFAULTTONEAREST), &monitor);
  auto work = monitor.rcWork;
  UINT align = TPM_LEFTALIGN | TPM_TOPALIGN;
  int gap =
      std::max(6, MulDiv(6,
                         GetDpiForWindow(window("floating")->winId()
                                             ? reinterpret_cast<HWND>(
                                                   window("floating")->winId())
                                             : host),
                         96));
  if (has && iconRect.top >= work.bottom - 8) {
    point.y = std::min(iconRect.top - gap, work.bottom - gap);
    align = TPM_LEFTALIGN | TPM_BOTTOMALIGN;
  } else if (has && iconRect.bottom <= work.top + 8)
    point.y = iconRect.bottom + gap;
  else if (has && iconRect.right <= work.left + 8)
    point.x = iconRect.right + gap;
  else if (has && iconRect.left >= work.right - 8) {
    point.x = iconRect.left - gap;
    align = TPM_RIGHTALIGN | TPM_TOPALIGN;
  }
  SetForegroundWindow(host);
  UINT choice = TrackPopupMenuEx(popup, TPM_RETURNCMD | TPM_RIGHTBUTTON | align,
                                 point.x, point.y, host, nullptr);
  DestroyMenu(popup);
  PostMessageW(host, WM_NULL, 0, 0);
  menu = false;
  c->setHovered(false);
  sync();
  QTimer::singleShot(0, this, [this, choice] {
    if (choice == 2)
      c->command("visibility");
    else if (choice == 3)
      show("settings");
    else if (choice == 4)
      c->command("update");
    else if (choice == 5)
      show("about");
    else if (choice == 6)
      c->command("quit");
  });
}
J Desktop::inspect() {
  J output;
  for (auto i = windows.begin(); i != windows.end(); ++i)
    output[i.key()] = Platform::inspect(i.value());
  output["menu"] = menu;
  output["dragging"] = dragging;
  output["menuItems"] = menuItems;
  output["foreground"] =
      double(reinterpret_cast<quintptr>(GetForegroundWindow()));
  output["pid"] = int(GetCurrentProcessId());
  output["widgetCount"] = QApplication::allWidgets().size();
  if (windows.contains("settings"))
    output["settingsTab"] = static_cast<Settings *>(windows["settings"])->tab;
  return output;
}
void Desktop::reply(QString id, Result result, int attempt) {
  J value{{"id", id},
          {"ok", result.ok()},
          {"value", result.value},
          {"error", result.error}};
  QSaveFile f(c->directory + "/response.json");
  const auto bytes = QJsonDocument(value).toJson(QJsonDocument::Compact);
  if (f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit()) {
    if (attempt)
      log("harness-reply-retried", {{"attempts", attempt}, {"id", id}});
    return;
  }
  // Windows readers/scanners can briefly prevent an atomic replacement. The
  // request is already marked handled, so a lost reply must be retried here.
  if (attempt < 40)
    QTimer::singleShot(25, this, [this, id, result, attempt] {
      reply(id, result, attempt + 1);
    });
  else
    log("harness-reply-failed", {{"id", id}, {"error", f.errorString()}});
}
void Desktop::testNative(J args, Done done) {
  auto action = args["action"].toString();
  auto role = args["surface"].toString("floating");
  if (action == "inspect") {
    Result r;
    r.value = inspect();
    done(r);
  } else if (action == "menu") {
    done({});
    QTimer::singleShot(10, this, [this] { popup(); });
  } else if (action == "closeMenu") {
    EndMenu();
    done({});
  } else if (action == "demote") {
    auto w = window(role);
    SetWindowPos(reinterpret_cast<HWND>(w->winId()), HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    repairTimer.start();
    done({});
  } else if (action == "place") {
    c->position({{"x", args["x"]}, {"y", args["y"]}, {"edge", args["edge"]}});
    done({});
  } else if (action == "tab") {
    static_cast<Settings *>(window("settings"))->setTab(args["index"].toInt());
    done({});
  } else if (action == "control") {
    auto w = window("settings");
    auto name = args["name"].toString();
    if (name.startsWith("reset") || name == "login") {
      done(Result::fail("测试接口禁止此操作"));
      return;
    }
    auto object = w->findChild<QWidget *>(name);
    if (auto t = qobject_cast<Toggle *>(object)) {
      t->click();
      done({});
    } else if (auto e = qobject_cast<QLineEdit *>(object)) {
      e->setText(args["value"].toString());
      QMetaObject::invokeMethod(e, "editingFinished", Qt::DirectConnection);
      done({});
    } else if (auto s = qobject_cast<QSlider *>(object)) {
      s->setValue(args["value"].toInt());
      done({});
    } else
      done(Result::fail("控件不存在"));
  } else if (action == "quit") {
    done({});
    QTimer::singleShot(30, this, [this] { c->command("quit"); });
  } else
    done(Result::fail("未知测试操作"));
}
void Desktop::testRequest() {
  QFile f(c->directory + "/request.json");
  if (!f.open(QIODevice::ReadOnly))
    return;
  auto r = QJsonDocument::fromJson(f.readAll()).object();
  QString id = r["id"].toString();
  if (id.isEmpty() || id == lastRequest)
    return;
  lastRequest = id;
  auto action = r["action"].toString();
  auto done = [this, id](Result r) { reply(id, r); };
  if (action == "snapshot") {
    Result result;
    result.value = c->state;
    done(result);
  } else if (action == "native")
    testNative(r["args"].toObject(), done);
  else if (action == "show" || action == "hide") {
    auto surface = r["surface"].toString();
    if (!QStringList{"floating", "detail", "settings", "about", "snap-preview"}
             .contains(surface)) {
      done(Result::fail("未知窗口"));
      return;
    }
    if (action == "show")
      show(surface);
    else
      hide(surface);
    done({});
  } else if (action == "capture") {
    auto w = window(r["surface"].toString("floating"));
    QString name = r["name"].toString("capture.png");
    if (!w || QFileInfo(name).fileName() != name || !name.endsWith(".png")) {
      done(Result::fail("截图参数无效"));
      return;
    }
    QString path = c->directory + "/" + name;
    Result result;
    if (w->grab().save(path)) {
      result.value = path;
    } else
      result = Result::fail("截图失败");
    done(result);
  } else if (QStringList{"settings", "login", "logout", "refresh"}
                 .contains(action))
    c->command(action, r, [done](Result result) {
      Result wrapped;
      wrapped.value = J{{"ok", result.ok()},
                        {"error", result.error},
                        {"value", result.value}};
      done(wrapped);
    });
  else
    done(Result::fail("测试接口不允许该操作"));
}
