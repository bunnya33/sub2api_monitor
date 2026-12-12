# Sub2API Radar · Qt Widgets Windows

独立的 **C++17 + Qt 6.8.3 Widgets** 实现，产品说明为「Sub2API 账号额度监测工具」。Electron、Flutter 和历史 WPF 代码保留，可分别构建和并行安装。

后续桌面项目可参考 [Qt 桌面应用通用开发规范](../docs/qt-desktop-guidelines.zh-CN.md)，以低内存、视觉表现和动画体验为重点，包含技术选型、资源生命周期、DPI 及发布验收要求。

## 0.6.0 连接方式

请先部署配套的 [Radar Server](../server/README.md)，由服务器管理员分配只读查看账号。在「设置 → 连接」输入 Radar Server 的 HTTPS 地址、查看账号和密码，登录后自动退出演示模式。客户端只连接 Radar Server 查看额度，不接受旧版 sub2api 管理员凭据。服务端依据授权范围过滤可见账号。

## 本地运行与打包

需要 Windows 10/11 x64、CMake、Visual Studio C++ 桌面开发组件、Qt 6.8.3 MSVC x64。验证脚本需要 Node.js，生成安装包还需 NSIS。

在项目根目录执行：

```powershell
# 检查、Release、依赖部署、隔离验证、ZIP、安装包和 SHA256
./qt/tool/build.ps1 -QtPath 'F:/toolchains/Qt/6.8.3/msvc2022_64'

# Visual Studio 2022 用户指定对应生成器
./qt/tool/build.ps1 -QtPath 'C:/Qt/6.8.3/msvc2022_64' -Generator 'Visual Studio 17 2022'

# 可选：只生成便携包
./qt/tool/build.ps1 -ZipOnly
```

输出到 `qt/dist/`：

- `Sub2API-Radar-Qt-Setup-0.6.0.exe`：当前用户安装，不需要管理员权限。
- `Sub2API-Radar-Qt-0.6.0-windows-x64.zip`：解压后运行 `sub2api_radar_qt.exe`，保留同目录 DLL 和插件目录。

安装目录为 `%LOCALAPPDATA%/Programs/sub2api-radar-qt`，自启动项、快捷方式和卸载项带 Qt 标识。打包附带 Visual C++ Runtime、Qt 动态库和许可说明。脚本仅做本地构建，不会推送代码、上传 Release 或发布热更新。

## 界面与功能

沿用当前 Electron / Flutter 版的白色面板、圆角、尺寸、间距、深绿主按钮、蓝色动画开关和五页设置。使用 Qt 控件配合样式表与 QPainter 绘制，没有嵌入浏览器或 Flutter engine；Element Plus 的 JavaScript 组件本身不参与 Qt 运行。

- **浮球**：多个账号、5h/7d 角标、背景计算的文字颜色、可选描边、独立并发卡片、别名、正整数宽度及字号。
- **合并**：等额账号分别按支持的额度周期计算平均值；5h 不纳入无 5h 限制的 Pro / Max 等方案。未知额度显示 `--`，并发相加。详情仍保留各账号。
- **贴边**：四边吸附、拖动过程预览、账号与周期轮播、顶部/底部及两侧独立宽度。整个浮球可拖动；右键不弹菜单。
- **详情**：平台、认证方式、订阅和隐私标签在同一行；到期时间单独一行。OpenAI 的 prolite / 5x 显示为 Pro 100，pro / chatgpt_pro / 20x 显示为 Pro 200。5h 与 7d 分别显示请求数、Token 数、账号计费 A 和用户计费 U；OpenAI OAuth 的 7 天预计总费用按原始账号费用与非零已用比例推算。
- **设置**：显示 / 刷新 / 样式 / 连接 / 账号；关闭后保留页签。浮球字号与粗细不会改变设置文字。导入 TTF 的字体族应用于自绘界面，托盘原生菜单仍用系统字体。
- **账号**：支持本地选择、别名和查看重置卡快照。未提供重置卡数据时显示未知，不提供管理员操作。
- **托盘**：使用 Win32 原生菜单，不提供手动刷新入口；更新状态显示红点，菜单外点击和失焦由 Windows 处理。

额度颜色沿用 sub2api：已用 `>=90%` 红、`>=75%` 黄、其余绿；剩余 `<=20%` 红、`<=50%` 黄、其余绿。并发大于零黄色，达到上限红色。倒计时显示 `5d20h` / `4h3m` / `3m`，只有小于一分钟才显示秒。Team / Business Standard 支持 5h，Pro / Max 等无 5h 的方案回退到 7d。

## 窗口与内存结构

整个应用只有一个进程、一个 QApplication 和一个 Controller。浮球、详情、设置、关于和贴边预览都是按需创建的 QWidget，**不会为每个窗口建立独立界面引擎**。窗口隐藏 1.5 秒后释放原生窗口与绘图缓冲；详情、设置还会卸载页面控件，显示时重建。设置页签、连接输入和 Controller 保留，异步回调不会引用已经删除的窗口对象。网络使用异步 QNetworkAccessManager，UI 与状态更新都在 Qt 主线程串行处理。

窗口从创建开始就是无边框，显示前确定尺寸和布局；透明窗口在 Qt 首次绘图缓冲提交后才呈现内容，避免再分配同尺寸的离屏副本。浮球、详情及预览不抢焦点、不出现在任务栏，原生资源重建时重新设置这些属性。Qt PerMonitorV2 处理 DPI，拖动固定逻辑尺寸，不反复将物理宽高作为逻辑尺寸写回。详情从四个方向选择避开浮球的位置，过高内容可滚动。

0.5.2 默认使用 Qt 支持的 Windows GDI 字体后端，保留 Segoe UI、微软雅黑和自定义 TTF；限制图像缓存为 1 MiB，使用调色板替代每个标签独立的 CSS 颜色规则。Windows 10 2004 及之后使用 Segment Heap，较早系统忽略该清单设置。没有调用清空工作集接口。[优化对比报告](docs/memory-optimization.md) 使用任务管理器接近的口径记录修改前后结果。

置顶检查由 WinEvent 的前台、排序、位置、最小化和桌面切换事件触发，合并延迟 25ms，只有发现异常才修复；没有每隔几秒强行置顶。浮球和详情都参与检查，保留已有置顶截图窗口在上方。拖动由 Qt 鼠标事件直接更新位置，松手、捕获丢失和取消操作统一结束拖动、释放捕获并恢复光标，不用全局按键轮询提前终止。`window-events.jsonl` 记录窗口事件、拖动结束原因和实际修复，超过 2 MiB 后重建，不记录密码、令牌或其他应用标题。

[实测内存报告](docs/memory-report.md) 包含 Qt 与 Flutter Release 对照、环境、采样口径和数据路径。驻留内存包含可共享 DLL/字体页，私有提交内存包含可能不在物理 RAM 的页面，两者不能相加，也不能相互代替。

## 登录、凭据与更新

独立数据目录 `%APPDATA%/sub2api-radar-qt`。首次可单向导入旧版本设置和 `custom.ttf`，不会修改 Electron / Flutter 的目录；加密会话不跨版本迁移，需要在 Qt「连接」页重新登录。

只使用 Radar Server 的查看账号；选择「记住登录」后，会话令牌由 Windows 当前用户 DPAPI 加密写入 viewer.dpapi。旧版 session.dpapi 不会被读取或转发。退出时清除本机会话并请求服务器撤销。若要使旧版管理员会话立即失效，请在旧版退出登录或在上游撤销。

服务端统一采集，客户端保持一个只读的等待请求，有新版本后自动更新数据。断网时保留已有结果并提示重连；授权失效时清空数据。原有「刷新」页中的采集间隔改为只读；版本检查和账号轮播仍可单独设置。

更新启动检查一次，之后默认每 10 分钟检查，可调整。只接受仓库 `bunnya33/sub2api-radar` 的 **Qt 专用附件** `Sub2API-Radar-Qt-Setup-X.Y.Z.exe`，下载后校验 GitHub SHA256 digest，下载与重启安装分别确认。仓库后续需要正式发布对应附件；本次未发布热更新。

## 验证与复测

```powershell
# build.ps1 已包含这两项
ctest --test-dir qt/build -C Release --output-on-failure
node qt/tool/smoke.cjs

# 双客户端联调，需先运行 server/build.ps1
node qt/tool/server-smoke.cjs

# 样式截图，输出 qt/artifacts/screenshots
node qt/tool/visual.cjs

# Qt 与 Flutter 三轮内存对比（需要两个 Release 可执行文件）
node qt/tool/measure-memory.cjs
```

领域测试覆盖阈值、订阅判断、合并、倒计时、正整数尺寸、对比色、API 映射和 DPAPI。设置控件测试还覆盖浮球字号不影响设置、连续拖动不透明度滑块、别名保存、关闭后保留页签；Qt 强制 125% / 150% / 175% / 200% 的尺寸、贴边与详情避让检查通过。窗口集成检查使用隔离临时数据及本地模拟 HTTP 服务，验证反复打开设置和菜单、详情避让、置顶恢复、登录、四账号读取和退出。**没有调用或测试重置接口，没有使用用户服务器和重置卡。**

测试文件接口仅在同时指定 `RADAR_TEST_MODE=1` 和 `RADAR_DATA_DIR` 时启用；白名单不提供重置、状态修改或更新安装操作。正常启动不读取测试指令。

当前环境验证以单屏 100% 为主，另有 Qt 强制比例测试；真实不同 DPI 显示器之间拖动、任务栏溢出区域及所有 Windows 版本的输入行为仍需在对应设备回归。Windows 自动化工具在本次测试中连续两次返回 `failed to activate captured window`，因此没有把鼠标实机操作记为已通过；截图通过 QWidget::grab 校验，窗口状态由 Win32 查询。

## 文件

| 路径 | 用途 |
| --- | --- |
| `model.*` | 显示、颜色、订阅、合并、接口映射 |
| `api.*` / `controller.*` | 只读账号登录、订阅快照、设置、凭据、更新 |
| `ui.*` / `settings.cpp` | 自绘窗口、进度、动画开关、设置 |
| `desktop.*` / `platform.*` | 多窗口、拖动、贴边、原生托盘、置顶、DPAPI |
| `tool/build.ps1` | 固定本地打包流程 |
| `tool/measure-memory.cjs` | 三轮同条件内存对照 |

Qt 按 LGPLv3 动态链接，许可及对应源码地址见 `THIRD-PARTY-NOTICES.txt` 和 `licenses/`。
