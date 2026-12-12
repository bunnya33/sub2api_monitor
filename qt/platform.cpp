#include <windows.h>

#include "platform.h"
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <commctrl.h>
#include <dwmapi.h>
#include <wincrypt.h>
namespace Platform {
void configureApplication() {
  // Qt 6.8's DirectWrite font database eagerly builds a large system-font
  // collection. The supported GDI database keeps this small Widgets UI lean;
  // Qt still scales text at the current screen DPI and loads custom TTFs.
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
    qputenv("QT_QPA_PLATFORM", "windows:fontengine=gdi:nodirectwrite");
}
QByteArray crypt(QByteArray input, bool encrypt, QString *error) {
  DATA_BLOB in{DWORD(input.size()), reinterpret_cast<BYTE *>(input.data())},
      out{};
  bool ok = encrypt
                ? CryptProtectData(&in, L"Sub2API Radar Qt", nullptr, nullptr,
                                   nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)
                : CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr,
                                     CRYPTPROTECT_UI_FORBIDDEN, &out);
  SecureZeroMemory(input.data(), size_t(input.size()));
  if (!ok) {
    if (error)
      *error = "无法读取 Windows 加密凭据";
    return {};
  }
  QByteArray result(reinterpret_cast<char *>(out.pbData), out.cbData);
  SecureZeroMemory(out.pbData, out.cbData);
  LocalFree(out.pbData);
  return result;
}
QByteArray protect(QByteArray clear, QString *error) {
  return crypt(clear, true, error);
}
QByteArray unprotect(QByteArray encrypted, QString *error) {
  return crypt(encrypted, false, error);
}
QString autoStart(bool enabled, bool test) {
  if (test)
    return {};
  HKEY key;
  auto status = RegCreateKeyExW(
      HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
      0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
  if (status != ERROR_SUCCESS)
    return "无法设置开机自启动";
  if (enabled) {
    auto cmd =
        ("\"" +
         QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) +
         "\"")
            .toStdWString();
    status = RegSetValueExW(key, L"Sub2API Radar Qt", 0, REG_SZ,
                            reinterpret_cast<const BYTE *>(cmd.c_str()),
                            DWORD((cmd.size() + 1) * sizeof(wchar_t)));
  } else {
    status = RegDeleteValueW(key, L"Sub2API Radar Qt");
    if (status == ERROR_FILE_NOT_FOUND)
      status = ERROR_SUCCESS;
  }
  RegCloseKey(key);
  return status == ERROR_SUCCESS ? QString()
                                 : QString("无法保存开机自启动设置");
}
bool visible(HWND hwnd) {
  if (!IsWindowVisible(hwnd) || IsIconic(hwnd))
    return false;
  DWORD cloak = 0;
  DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloak, sizeof(cloak));
  return !cloak;
}
bool sameBand(HWND a, HWND b) {
  using GetBand = BOOL(WINAPI *)(HWND, DWORD *);
  static auto get = reinterpret_cast<GetBand>(
      GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetWindowBand"));
  DWORD x = 0, y = 0;
  return !get || !get(a, &x) || !get(b, &y) || x == y;
}
J inspect(QWidget *w) {
  if (!w)
    return {};
  auto hwnd = reinterpret_cast<HWND>(w->internalWinId());
  if (!hwnd)
    return {{"hwnd", 0}, {"visible", false}, {"nativeResources", false}};
  RECT r{};
  GetWindowRect(hwnd, &r);
  int ordinary = 0;
  for (HWND above = GetWindow(hwnd, GW_HWNDPREV); above;
       above = GetWindow(above, GW_HWNDPREV))
    if (visible(above) && sameBand(hwnd, above) &&
        !(GetWindowLongPtr(above, GWL_EXSTYLE) & WS_EX_TOPMOST))
      ordinary++;
  return {
      {"hwnd", double(reinterpret_cast<quintptr>(hwnd))},
      {"x", int(r.left)},
      {"y", int(r.top)},
      {"width", int(r.right - r.left)},
      {"height", int(r.bottom - r.top)},
      {"dpi", int(GetDpiForWindow(hwnd))},
      {"visible", bool(IsWindowVisible(hwnd))},
        {"nativeResources", true},
      {"topmost", bool(GetWindowLongPtr(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST)},
      {"ordinaryAbove", ordinary}};
}
J repair(QWidget *w) {
  if (!w || !w->isVisible() || w->isMinimized())
    return {};
  auto hwnd = reinterpret_cast<HWND>(w->winId());
  if (!visible(hwnd))
    return {};
  bool flag = GetWindowLongPtr(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST;
  HWND anchor = HWND_TOPMOST;
  int ordinary = 0;
  for (HWND above = GetWindow(hwnd, GW_HWNDPREV); above;
       above = GetWindow(above, GW_HWNDPREV)) {
    if (!visible(above) || !sameBand(hwnd, above))
      continue;
    if (!(GetWindowLongPtr(above, GWL_EXSTYLE) & WS_EX_TOPMOST)) {
      ordinary++;
      anchor = HWND_TOPMOST;
    } else if (anchor == HWND_TOPMOST)
      anchor = above;
  }
  if (flag && !ordinary)
    return {};
  constexpr UINT flags = SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE |
                         SWP_NOOWNERZORDER;
  // Insertion after the last topmost window can leave an ordinary window
  // in the non-topmost band even when SetWindowPos reports success.
  if (!flag)
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, flags);
  if (flag || (anchor != HWND_TOPMOST && IsWindow(anchor)))
    SetWindowPos(hwnd, anchor, 0, 0, 0, 0, flags);
  const bool ok = (GetWindowLongPtr(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
  return {{"time", double(Model::now())},
          {"topmost", flag},
          {"ordinaryAbove", ordinary},
          {"repaired", bool(ok)}};
}
void nativeStyle(QWidget *w, bool tool) {
  auto hwnd = reinterpret_cast<HWND>(w->internalWinId());
  if (!hwnd)
    return;
  auto ex = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
  if (tool)
    ex |= WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
  else
    ex = (ex & ~WS_EX_TOOLWINDOW) | WS_EX_APPWINDOW;
  SetWindowLongPtr(hwnd, GWL_EXSTYLE, ex);
  DWMNCRENDERINGPOLICY policy = DWMNCRP_DISABLED;
  DwmSetWindowAttribute(hwnd, DWMWA_NCRENDERING_POLICY, &policy,
                        sizeof(policy));
}
bool message(QWidget *owner, QString title, QString text, bool confirm,
             QString label, QString detail) {
  auto t = title.toStdWString(), m = text.toStdWString(),
       l = label.toStdWString(), d = detail.toStdWString();
  TASKDIALOG_BUTTON buttons[] = {{IDYES, l.empty() ? L"确定" : l.c_str()},
                                 {IDCANCEL, L"取消"}};
  TASKDIALOGCONFIG c{};
  c.cbSize = sizeof(c);
  c.hwndParent = owner && owner->isVisible()
                     ? reinterpret_cast<HWND>(owner->winId())
                     : nullptr;
  c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
  c.pszWindowTitle = t.c_str();
  c.pszMainInstruction = m.c_str();
  c.pszContent = d.empty() ? nullptr : d.c_str();
  c.pszMainIcon = confirm ? TD_WARNING_ICON : TD_INFORMATION_ICON;
  if (confirm) {
    c.cButtons = 2;
    c.pButtons = buttons;
    c.nDefaultButton = IDCANCEL;
  } else {
    c.dwCommonButtons = TDCBF_OK_BUTTON;
    c.nDefaultButton = IDOK;
  }
  int answer = IDCANCEL;
  if (FAILED(TaskDialogIndirect(&c, &answer, nullptr, nullptr)))
    answer = MessageBoxW(c.hwndParent, m.c_str(), t.c_str(),
                         confirm ? MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION
                                 : MB_OK | MB_ICONINFORMATION);
  return !confirm || answer == IDYES;
}
} // namespace Platform
