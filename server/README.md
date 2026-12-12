# Sub2API Radar Server 0.8.1

Go 单机服务，配合 Qt 0.6.0 查看端。管理员只在服务器配置 sub2api 的 Admin API Key。服务启动即采集，完成后默认等待 60 秒再开始下一轮，即使没有在线客户端也照常执行。一个实例只运行一个采集循环，禁止同时为同一上游部署多个采集实例。

## Linux 一键安装

通过 SSH 登录使用 systemd 的 Debian / Ubuntu（amd64、arm64），在终端执行：

```bash
curl -fsSL https://raw.githubusercontent.com/bunnya33/sub2api_monitor/main/bootstrap.sh | bash
```

需要 curl、tar、Python 3、coreutils、util-linux、iproute2 和系统账号工具，非 root 用户还需 sudo。脚本选取版本号最高的正式 server-v Release，校验 GitHub 资产摘要与 SHA256，调用包内的 install.sh。服务器不需要编译环境。指定版本可用 `curl -fsSL https://raw.githubusercontent.com/bunnya33/sub2api_monitor/main/bootstrap.sh | RADAR_VERSION=0.8.1 bash`，直接从指定标签下载并核对校验文件，不依赖 Python 3。

首次填写上游地址、Admin API Key 和采集间隔。密钥输入不回显。安装器只创建缺失的配置和管理员，启用 systemd 开机启动，检查查看 API 和管理页面。安装成功不代表上游密钥有效，请登录后台核实同步状态。重复安装保留原配置、管理员、查看账号。不要把管理员密码填到 Qt 客户端。

安装后执行 `sudo radar-server` 打开管理菜单，提供状态、日志、启停、重启、管理员账号、重置管理员密码、升级和卸载。卸载需输入 UNINSTALL，保留 /etc/radar-server/ 和 /var/lib/radar-server/。无交互时预先配置下方的 service.env；首次密码在 /run/radar-server-deploy/ 下，仅 root 可读，请按提示领取后删除。

**离线安装：** 从 [Releases](https://github.com/bunnya33/sub2api_monitor/releases) 下载匹配的 tar.gz 和同名 .sha256 到新目录。以 amd64 为例：

```bash
sha256sum -c radar-server-0.8.1-linux-amd64.tar.gz.sha256
tar -xzf radar-server-0.8.1-linux-amd64.tar.gz
sudo bash install.sh
```

## 自动构建与发布

[Radar Server 工作流](https://github.com/bunnya33/sub2api_monitor/actions/workflows/server.yml) 在 main 的服务端或构建依赖变化时运行，也可通过 Run workflow 手动执行。构建 Linux amd64、Linux arm64 和 Windows amd64，附 SHA256，测试通过后从运行页的 Artifacts 下载。普通提交**不发布正式版本，也不会更改运行中的服务器**。

正式发布时先修改 main.go 中的 version，提交并检查构建结果。仅在明确要发布时打匹配的标签，例如 `git tag server-v0.8.0` 和 `git push origin server-v0.8.0`。工作流会再次检查版本并发布非 Latest 的服务端 Release。不要移动或覆盖已有版本的标签。桌面端不使用此发布通道。

## Web 账号管理后台

后台由 Go 程序内嵌，部署不需要额外的 Node.js、数据库或前端容器。管理的是 Radar 查看账号，不会修改 sub2api 上游账号。0.6.0 用户沿用原数据目录和查看密码；升级前请先备份配置和数据目录。旧版本不识别停用状态，启用后台后不要将当前账号库直接交给旧版运行。

通过一键安装或包内 install.sh 安装时已初始化后台。仅手动部署且没有管理员时，需要在受信任的本机终端初始化独立管理员，记录一次性展示的随机密码，然后重启。重复 init 不更换密码。

~~~bash
sudo radar-server admin init
sudo radar-server restart
~~~

Windows 在服务使用的同一工作目录、同一 RADAR_DATA_DIR 下执行 `./radar-server.exe admin init`，再启动或重启 serve。管理员与 Qt 查看账号互不通用。后台默认地址 http://127.0.0.1:8788/，只监听回环；Qt 查看 API 继续使用 8787。管理口不应加入公开查看端的反向代理。远程管理推荐在自己电脑上使用：

~~~bash
ssh -N -L 127.0.0.1:18788:127.0.0.1:8788 user@server
~~~

保持 SSH 连接，浏览器打开 http://127.0.0.1:18788/ 。如果改用独立的受限 HTTPS 站点，务必保留 Host，设置 X-Forwarded-Proto 为 https，禁止缓存和跨域。不要在同一管理域名运行不受信任的其他应用。

- “新建账号”选择可见的上游账号，或明确选择全部（包含以后新增）。创建和重置时只显示一次密码。没有上游快照时可稍后刷新目录。刷新列表不触发采集。
- 修改授权后，在线客户端会重新获取可见范围，不用修改密码。停用、强制下线、重置密码、删除都会使旧查看会话失效。删除不影响 sub2api 本身。账号已变更时，请先刷新再操作。避免在 CLI 和网页同时修改同一账号。
- 管理员登录在服务端内存中保留，最长 8 小时，退出或服务重启即失效。忘记管理员名称执行 `sudo radar-server admin status`，忘记密码执行 `sudo radar-server admin rotate`，旧管理会话同时失效。Windows 使用同名子命令。不要将命令的凭据输出写入日志。
- 通过 service.env 的 RADAR_ADMIN_LISTEN 设置本机管理端口，设为 off 并重启可关闭后台，保留账号。重新启用改回 127.0.0.1:8788 后重启。端口冲突会导致启动失败，请事先检查。没有 SSH 数字菜单。

## 手动部署（可选）

适用于使用 systemd 的 Debian / Ubuntu（amd64 或 arm64）。需要 Bash、GNU coreutils、util-linux、iproute2、curl、useradd 和 systemd。使用与机器架构匹配的本地 tar.gz，解压后进入包含 deploy.sh 的目录。示例为 amd64；ARM 机器把文件名中的 amd64 改为 arm64。

1. 首次创建配置。已安装时保留原文件，不要覆盖。

~~~bash
sudo install -d -m 0700 /etc/radar-server
sudo install -m 0600 service.env.example /etc/radar-server/service.env
sudoedit /etc/radar-server/service.env
~~~

设置 SUB2API_URL（例如本机 http://127.0.0.1:8080 或 HTTPS 域名）、SUB2API_ADMIN_KEY（sub2api 管理后台生成的 Admin API Key，不是用户的模型调用 Key）、RADAR_INTERVAL（如 60s，允许 5s 到 24h）。密钥只填在服务端文件中。若 sub2api 开在其他机器，请使用 HTTPS。

2. 安装并确认状态。脚本校验文件名和 SHA256，用专用低权限账号运行，开机启动。如果启动或健康检查失败，升级会尝试恢复上一版本。

~~~bash
sudo bash ./deploy.sh deploy 0.8.1 ./radar-server-0.8.1-linux-amd64 ./radar-server-0.8.1-linux-amd64.sha256
sudo radar-server status
sudo radar-server logs
~~~

程序位于 /opt/radar-server/releases/<版本>/app，current 指向当前版本；数据位于 /var/lib/radar-server/data，配置位于 /etc/radar-server/service.env。更新时只需执行新包的 deploy 命令，保留账号和配置。更新会短暂重启服务。修改配置后执行 sudo radar-server restart。安装脚本按固定的本机 8787 端口做健康检查，不要改动服务监听端口和数据目录。

也可配置好上述 service.env 后，执行 `sudo bash ./deploy.sh install 0.8.1` 下载并校验对应的程序。此底层命令只部署程序，首次安装推荐用上方的一键向导。

3. 按上方说明启用 Web 后台分配查看账号，或继续使用以下本机命令。最后一个参数是明确授权的 sub2api 上游账号 ID 列表；all 包含未来新增的账号。每次创建或轮换密码仅显示一次，命令行参数无需包含密码。

~~~bash
sudo radar-server viewer add alice 12,25
sudo radar-server viewer add owner all
sudo radar-server viewer list
sudo radar-server viewer rotate alice 12,25,32
sudo radar-server viewer remove alice
~~~

上面是独立的操作示例。rotate 同时更新授权范围、生成新密码并使旧会话失效。remove 删除查看账号。后台等待中的下次响应也会重新鉴权。查看账号使用 1～96 位字母、数字或 @._+-，以英文字母或数字开头。没有对外开放的注册、账号管理、手动采集或写入上游的接口。

4. 远程客户端通过 HTTPS 反向代理访问，服务自身只监听回环地址。使用已有 TLS 证书，在独立域名的 Nginx HTTPS server 块中加入：

~~~nginx
location /api/v1/viewer/ {
    proxy_pass http://127.0.0.1:8787;
    proxy_http_version 1.1;
    proxy_set_header Host $host;
    proxy_set_header Authorization $http_authorization;
    proxy_read_timeout 45s;
    proxy_buffering off;
    proxy_cache off;
}
~~~

不要把 sub2api 管理端或配置目录反代到查看域名。Qt 设置 > 连接：填 https://radar.example.com、查看账号和一次显示的密码。首次登录会显示授权列表中的前 100 个账号，可在“账号”页选择和改别名。仅在同机测试时可填 http://127.0.0.1:8787。

## 后台更新与回退

从旧版升级到 0.8.0 必须先用**新包中的 deploy.sh** 安装一次，启用 radar-server-update.socket 和按需启动的 radar-server-update@.service。Windows 或直接运行的二进制不支持 systemd 更新。Linux 可用 `sudo systemctl status radar-server-update.socket` 检查。

1. 登录后后台检查公开 GitHub Releases，结果缓存 10 分钟。点击右上角的版本号可手动检查；只接受当前架构、稳定版 server-v 标签、SHA256 摘要和文件均齐全的较新版本。
2. 阅读发布说明并备份 /etc/radar-server/ 和 /var/lib/radar-server/data/。点击“下载并校验”后，独立助手从固定仓库通过 HTTPS 下载到 /run/radar-server-deploy/，比对发布资产摘要和校验文件，不停止现有程序。校验失败不安装。新准备任务会替换旧任务。
3. 点击“应用并重启”才切换版本。单机服务会短暂停止，重启后核对 /health 和实际版本；健康检查失败时尝试恢复旧程序，数据不自动回滚。更新结果通过本次浏览器的随机任务凭据查询。服务重启后管理员需要重新登录。机器重启后临时任务失效。
4. 如果长时间未恢复，通过 SSH 执行 `sudo radar-server status`、`sudo radar-server logs` 和 `sudo journalctl -u 'radar-server-update@*' -n 80`。也可通过 `sudo radar-server install 版本号` 升级，或上传可信本地包执行 deploy。更新助手不接受自定义命令、仓库或下载 URL，Go 服务不需要 sudo 权限。依赖部署脚本本身变化的版本务必按发布说明用新版脚本升级。

## 独立运行与开发

Go 1.25+，仅使用标准库。Windows x64 ZIP 中的 radar-server.exe 是独立命令行服务，可用于本机运行。在同一工作目录使用同一 RADAR_DATA_DIR，设置 SUB2API_URL、SUB2API_ADMIN_KEY 和可选的 RADAR_INTERVAL 环境变量后，运行以下命令。可直接在 PowerShell 中通过隐藏输入读取密钥。

~~~powershell
$env:RADAR_DATA_DIR = Join-Path $env:LOCALAPPDATA 'RadarServer/data'
$env:SUB2API_URL = 'http://127.0.0.1:8080'
$env:SUB2API_ADMIN_KEY = [Net.NetworkCredential]::new('',(Read-Host 'Admin API Key' -AsSecureString)).Password
./radar-server.exe viewer add owner all
./radar-server.exe serve
~~~

完整构建需要 Go 1.25+、Node.js 22.12+ 和根项目依赖（根目录执行 npm ci --ignore-scripts）。在 server/ 执行 go test ./...、go vet ./... 和 ./build.ps1。脚本会检查 Vue 3 + TypeScript 前端，Vite 编译到 public/admin/，再用 go:embed 内嵌到 Windows amd64 ZIP、Linux amd64 / arm64 tar.gz 的程序中，并生成 SHA256。不能跳过前端构建直接从干净工作区打包。

构建后从仓库根目录运行 node server/web/smoke.cjs，使用本机 Chrome 测试管理后台；追加 --preview 启动 2 小时的本机隔离预览，凭据位置见输出。构建 Qt 后运行 node qt/tool/server-smoke.cjs 验证两个 Qt 进程与服务的数据同步及授权撤销。两个测试均使用临时目录与模拟上游。构建、发布、安装相互独立。

## 接口与数据边界

- GET /health：返回服务版本，只表示本机 API 已启动。检查实际采集结果请看日志及客户端“采集于”时间。
- POST /api/v1/viewer/login：JSON 字段 username、password；返回 role=viewer 和 token。密码使用独立随机盐及 PBKDF2-HMAC-SHA256（600000 次）保存。仅持久化会话令牌的摘要，30 天到期。每实例每分钟最多 30 次登录尝试，同时校验最多两个密码。管理口另有独立的 /api/admin/ 路由、同站 HttpOnly Cookie、每分钟 10 次登录限制和跨站写请求防护。
- GET /api/v1/viewer/snapshot：Bearer 鉴权，只返回授权范围内的快照。携带 after=当前 revision 时等待变化，最长 20 秒，无变化返回 unchanged=true。收到结果后继续等待，所有读操作都不发起上游刷新。
- POST /api/v1/viewer/logout：撤销当前 Bearer 会话。客户端断线时无法通知注销，可用 rotate 撤销所有旧会话。
- 服务端仅通过 x-api-key 读取 /api/v1/admin/accounts 和各账号的 /usage（force=false）。Claude OAuth / setup-token 用 passive，其他账号用 active。重置卡仅取列表已包含的 codex_reset_credit_snapshot；没有快照时显示未知，不调用独立配额查询或重置接口。
- 上游凭据、令牌、原始错误和重置卡标识不属于响应字段。仅保留当前内存快照；采集失败时标记缓存并保留可用值，429 时遵守等待时间。服务重启后重新采集，账号和会话在数据目录持久化。备份时保护配置和数据目录，不能把它们放入发布包。
- 订阅档位优先读取 credentials.plan_type，其次 parent_plan_type；隐私和到期时间支持父账号回退。各窗口独立读取 window_stats。预计总费用由客户端按原始账号费用 × 100 ÷ 7 天已用百分比推算，不使用四舍五入后的显示值。
