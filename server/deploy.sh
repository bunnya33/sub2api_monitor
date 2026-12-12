#!/usr/bin/env bash
# Application-name launcher for the Linux + systemd deployment template.
set -euo pipefail

APP_ID=radar-server
HEALTH_URL=http://127.0.0.1:8787/health
HEALTH_ATTEMPTS=15

version_pattern='^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$'
root="/opt/$APP_ID"
unit="$APP_ID.service"
unit_path="/etc/systemd/system/$unit"
control_path="/usr/local/bin/$APP_ID"
lock_dir="/run/$APP_ID-deploy"
staging=''
previous=''
was_active=0
transaction=''

fail() {
    printf '操作失败：%s\n' "$*" >&2
    exit 1
}

usage() {
    printf '      %s menu|uninstall\n' "${0##*/}"
    printf '      %s install VERSION  (从 GitHub 正式服务端 Release 安装或升级)\n' "${0##*/}"
    printf '用法：%s deploy VERSION BINARY SHA256_FILE\n' "${0##*/}"
    printf '      %s status|logs|start|stop|restart\n' "${0##*/}"
    printf '      %s viewer list|add NAME all/IDs|rotate NAME all/IDs|remove NAME\n' "${0##*/}"
    printf '      %s admin init|status|rotate\n' "${0##*/}"
}

linux_arch() {
    case $(uname -m) in
        x86_64) printf amd64 ;;
        aarch64|arm64) printf arm64 ;;
        *) fail '仅支持 Linux amd64 和 arm64。' ;;
    esac
}

fetch_release() {
    local version=$1 dest=$2 expected=$3 name base hash file
    [[ $version =~ $version_pattern ]] || fail '版本号无效。'
    name="$APP_ID-$version-linux-$(linux_arch)"
    base="https://github.com/bunnya33/sub2api_monitor/releases/download/server-v$version"
    curl -q -fsSL --proto '=https' --proto-redir '=https' --max-time 20 --max-filesize 1024 \
        -o "$dest/$name.sha256" "$base/$name.sha256"
    read -r hash file <"$dest/$name.sha256"
    [[ $file == "$name" && $hash =~ ^[0-9a-f]{64}$ ]] || fail '发行文件不匹配。'
    [[ $expected == - || $hash == "$expected" ]] || fail 'GitHub 资产摘要与校验文件不一致。'
    curl -q -fsSL --proto '=https' --proto-redir '=https' --max-time 100 --max-filesize 67108864 \
        -o "$dest/$name" "$base/$name"
    (cd "$dest" && sha256sum --check --status "$name.sha256") || fail '下载完整性校验失败。'
}

online_install() (
    require_root
    [[ $# == 1 && $1 =~ $version_pattern ]] || fail '请指定正式版本号，例如 install 0.8.0。'
    dir=$(mktemp -d)
    trap 'rm -rf -- "$dir"' EXIT
    fetch_release "$1" "$dir" -
    bin="$dir/$APP_ID-$1-linux-$(linux_arch)"
    bash "${BASH_SOURCE[0]}" deploy "$1" "$bin" "$bin.sha256"
)

write_updater() {
    local socket="$APP_ID-update.socket" helper="$APP_ID-update@.service"
    cat >"$staging/$socket" <<EOF
[Unit]
Description=Radar update requests
[Socket]
ListenStream=/run/$APP_ID-update.sock
SocketMode=0600
SocketUser=$APP_ID
Accept=yes
[Install]
WantedBy=sockets.target
EOF
    cat >"$staging/$helper" <<EOF
[Unit]
Description=Radar release installer
[Service]
Type=oneshot
ExecStart=$control_path update-request
TimeoutStartSec=240
StandardInput=socket
StandardOutput=socket
StandardError=journal
UMask=0077
PrivateTmp=yes
EOF
    install -m 0644 "$staging/$socket" "$staging/$helper" /etc/systemd/system/
    systemctl daemon-reload
    systemctl enable --now "$socket"
}

record_state() {
    printf '%s %s %s\n' "$task" "$target" "$1" >"$lock_dir/update-next"
    chown "root:$APP_ID" "$lock_dir/update-next"
    chmod 0640 "$lock_dir/update-next"
    mv -Tf "$lock_dir/update-next" "$lock_dir/update-state"
}

update_request() {
    local action task target hash extra dir bin before running
    require_root
    read -r -t 4 -n 180 action task target hash extra
    [[ $task =~ ^[0-9a-f]{64}$ && $target =~ $version_pattern && -z $extra ]] || fail '更新请求无效。'
    install -d -m 0755 "$lock_dir"
    exec {update_lock}>"$lock_dir/update-lock"
    flock -n "$update_lock" || fail '另一个更新正在进行。'
    before=$(probe_version) || fail '当前服务不可用。'
    [[ $before != "$target" && $(printf '%s\n' "$before" "$target" | LC_ALL=C sort -V | tail -n 1) == "$target" ]] || fail '需要更高版本。'
    dir="$lock_dir/candidate"
    bin="$dir/$APP_ID-$target-linux-$(linux_arch)"
    case $action in
        prepare)
            [[ $hash =~ ^[0-9a-f]{64}$ ]] || fail '摘要无效。'
            record_state preparing
            printf 'accepted\n'
            exec 1>&2
            rm -rf -- "$dir"
            install -d -m 0700 "$dir"
            (
                trap 'record_state failed' EXIT
                fetch_release "$target" "$dir" "$hash"
                trap - EXIT
            )
            record_state ready
            ;;
        apply)
            [[ $hash == - && $(<"$lock_dir/update-state") == "$task $target ready" ]] || fail '更新任务不匹配。'
            record_state applying
            printf 'accepted\n'
            exec 1>&2
            if "$control_path" deploy "$target" "$bin" "$bin.sha256" && running=$(probe_version) && [[ $running == "$target" ]]; then
                record_state completed
            elif running=$(probe_version) && [[ $running == "$before" ]]; then
                record_state restored
            else
                record_state failed
            fi
            ;;
        *) fail '仅支持准备或应用正式版本。' ;;
    esac
}

require_root() {
    [[ $EUID == 0 ]] || fail '该操作需要管理员权限，请使用 sudo。'
}

lock_service() {
    require_root
    install -d -m 0755 "$lock_dir"
    exec {deploy_lock}>"$lock_dir/lock"
    flock -n "$deploy_lock" || fail '另一个部署或服务控制操作正在进行。'
}

probe_version() {
    local response body
    response=$(curl -fsS --noproxy '*' --max-time 1 \
        --write-out $'\n%{http_code}' "$HEALTH_URL" 2>/dev/null) || return 1
    [[ ${response##*$'\n'} == 200 ]] || return 1
    body=${response%$'\n'*}
    body=${body%$'\n'}
    [[ $body =~ $version_pattern ]] || return 1
    printf '%s\n' "$body"
}

wait_for_version() {
    local expected=$1 attempt running
    for ((attempt = 1; attempt <= HEALTH_ATTEMPTS; attempt++)); do
        if systemctl is-active --quiet "$unit" && running=$(probe_version) && [[ $running == "$expected" ]]; then
            return 0
        fi
        sleep 1
    done
    return 1
}

switch_to() {
    ln -s -- "$1" "$staging/current" && mv -Tf -- "$staging/current" "$root/current"
}

finish_deploy() {
    local result=$1
    if (( result != 0 )); then
        case $transaction in
            install)
                if systemctl disable --now "$unit" >/dev/null 2>&1 || ! systemctl is-active --quiet "$unit"; then
                    rm -f -- "$unit_path" "$control_path" "$root/current"
                    systemctl daemon-reload
                    systemctl reset-failed "$unit" 2>/dev/null || true
                    printf '首次安装失败，已清理启动入口。持久数据保留。\n' >&2
                else
                    printf '首次安装失败且服务停止失败。请检查 %s。\n' "$unit" >&2
                fi
                ;;
            upgrade)
                rm -f -- "$staging/current"
                systemctl reset-failed "$unit" 2>/dev/null || true
                if switch_to "$previous" && systemctl restart "$unit" && wait_for_version "${previous##*/}"; then
                    if (( was_active )) || systemctl stop "$unit"; then
                        printf '升级失败，已恢复上一版 %s。\n' "${previous##*/}" >&2
                    else
                        printf '程序已恢复，服务停止失败。请检查 %s。\n' "$unit" >&2
                    fi
                else
                    printf '升级失败且上一版未通过恢复检查。请检查 %s 的日志。\n' "$unit" >&2
                fi
                ;;
        esac
    fi
    if [[ -n $staging ]]; then
        rm -rf -- "$staging"
    fi
}

write_unit() {
    cat >"$staging/$unit" <<EOF
# Managed by $APP_ID
[Unit]
Description=$APP_ID
After=network.target

[Service]
Type=exec
NoNewPrivileges=yes
PrivateTmp=yes
ProtectSystem=strict
ProtectHome=yes
UMask=0077
User=$APP_ID
StateDirectory=$APP_ID
StateDirectoryMode=0700
WorkingDirectory=/var/lib/$APP_ID
EnvironmentFile=/etc/$APP_ID/service.env
ExecStart=$root/current/app
Restart=on-failure
RestartSec=2s
TimeoutStopSec=20s

[Install]
WantedBy=multi-user.target
EOF
    install -m 0644 "$staging/$unit" "$unit_path"
    install -m 0755 "${BASH_SOURCE[0]}" "$control_path"
    systemctl daemon-reload
}

stage_binary() {
    local archive=$2 checksum=$3 name=$4 expected listed actual
    install -m 0755 -- "$archive" "$staging/app"
    install -m 0600 -- "$checksum" "$staging/checksum"
    read -r expected listed <"$staging/checksum" || fail '无效的校验文件。'
    [[ $expected =~ ^[[:xdigit:]]{64}$ && ${listed#\*} == "$name" ]] || fail '校验记录未匹配目标资产。'
    actual=$(sha256sum -- "$staging/app")
    [[ ${actual%% *} == "${expected,,}" ]] || fail '程序 SHA-256 校验失败。'
}

deploy() {
    [[ $# == 3 ]] || fail '请提供版本、程序文件和 SHA-256 文件。'
    local version=$1 arch load_state candidate name tool
    [[ $version =~ $version_pattern ]] || fail '版本格式应为 MAJOR.MINOR.PATCH。'
    [[ $(uname -s) == Linux && -d /run/systemd/system ]] || fail '需要由 systemd 管理的 Linux。'
    arch=$(linux_arch)
    for tool in curl flock install sha256sum systemctl getent useradd runuser ss; do
        command -v "$tool" >/dev/null || fail "缺少命令 $tool。"
    done
    lock_service

    [[ -s /etc/$APP_ID/service.env ]] || fail '请先按 README 配置 /etc/radar-server/service.env。'
    [[ ! -L /etc/$APP_ID/service.env ]] || fail '配置不能为符号链接。'
    chown root:root "/etc/$APP_ID/service.env"
    chmod 0600 "/etc/$APP_ID/service.env"
    load_state=$(systemctl show -p LoadState --value "$unit")
    if [[ -L $root/current ]]; then
        previous=$(readlink -f -- "$root/current")
        [[ $previous == "$root/releases/${previous##*/}" && ${previous##*/} =~ $version_pattern && -x $previous/app ]] ||
            fail '现有版本链接不符合模板布局。'
        [[ $load_state == loaded && -f $unit_path ]] || fail '现有安装缺少 unit。'
        grep -Fxq -e "# Managed by $APP_ID" -e "# Managed by $APP_ID-ctl" "$unit_path" || fail '现有服务使用不同的安装方式。'
        [[ -x $control_path && ! -L $control_path && -f $control_path ]] || fail "缺少应用名入口 $control_path。旧版请先按迁移说明安装新版控制脚本。"
        grep -Fxq '# Application-name launcher for the Linux + systemd deployment template.' "$control_path" ||
            fail "现有命令 $control_path 不属于此模板，请核对应用名入口。"
        [[ $(printf '%s\n' "${previous##*/}" "$version" | LC_ALL=C sort -V | tail -n 1) == "$version" ]] ||
            fail '目标版本早于已安装版本，请走项目的降级流程。'
    else
        [[ $load_state == not-found && ! -e $root/current && ! -e $unit_path && ! -L $unit_path && ! -e $control_path && ! -L $control_path ]] ||
            fail '同名服务或管理文件已存在，请先核对现有部署。'
        [[ -z $(ss -Hltn 'sport = :8787') ]] || fail '端口 8787 已被占用。'
        if getent passwd "$APP_ID" >/dev/null; then
            [[ $(getent passwd "$APP_ID" | cut -d: -f6,7) == "/var/lib/$APP_ID:/usr/sbin/nologin" ]] || fail '同名账户用途不明，已停止安装。'
        else
            useradd --system --user-group --no-create-home --home-dir "/var/lib/$APP_ID" --shell /usr/sbin/nologin "$APP_ID"
        fi
        if command -v "$APP_ID" >/dev/null; then
            fail "系统已有同名命令 $APP_ID。请沿用项目已有入口或选择无冲突的应用名。"
        fi
    fi

    install -d -m 0755 "$root/releases"
    trap 'finish_deploy "$?"' EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM
    staging=$(mktemp -d "$root/.deploy.XXXXXXXX")
    name="$APP_ID-$version-linux-$arch"
    stage_binary "$version" "${2-}" "${3-}" "$name"

    candidate="$root/releases/$version"
    if [[ -e $candidate || -L $candidate ]]; then
        [[ ! -L $candidate && -f $candidate/app && ! -L $candidate/app ]] || fail '当前发布目录不符合模板布局。'
        cmp -s -- "$staging/app" "$candidate/app" || fail '同一版本对应的产物不同。请发布新版本。'
    else
        install -d -m 0755 "$staging/release"
        mv -- "$staging/app" "$staging/release/app"
        mv -T -- "$staging/release" "$candidate"
    fi
    if [[ $candidate == "$previous" ]]; then
        if [[ ${BASH_SOURCE[0]} != "$control_path" ]]; then
            install -m 0755 "${BASH_SOURCE[0]}" "$control_path"
        fi
        write_updater
        printf '版本 %s 和产物已安装。\n' "$version"
        show_status
        return
    fi

    if [[ -z $previous ]]; then
        transaction=install
        write_unit
    else
        systemctl is-active --quiet "$unit" && was_active=1
        transaction=upgrade
    fi
    switch_to "$candidate"
    systemctl restart "$unit"
    wait_for_version "$version" || fail "服务未在规定时间内报告目标版本 $version。"
    if [[ $transaction == install ]]; then
        systemctl enable "$unit"
    elif (( ! was_active )); then
        systemctl stop "$unit"
    fi
    if [[ ${BASH_SOURCE[0]} != "$control_path" ]]; then
        install -m 0755 "${BASH_SOURCE[0]}" "$staging/launcher"
        install -m 0755 "$staging/launcher" "$control_path"
    fi
    write_updater
    transaction=''
    printf '版本 %s 已通过健康检查。\n日志：%s logs\n' "$version" "$APP_ID"
    printf '管理菜单：sudo %s\n' "$APP_ID"
    show_status
}

show_status() {
    local installed running state
    installed=$(readlink -- "$root/current" 2>/dev/null) || installed=''
    state=$(systemctl is-active "$unit") || true
    printf '服务：%s\n安装版本：%s\n服务状态：%s\n' "$unit" "${installed##*/}" "${state:-未知}"
    if [[ $state == active ]]; then
        running=$(probe_version) || running='健康检查未通过'
        printf '运行版本：%s\n' "$running"
    fi
}

change_service() (
    lock_service
    systemctl "$1" "$unit"
)

show_logs() {
    journalctl --unit "$unit" --lines 80 --no-pager
}

uninstall() {
    require_root
    local answer dir
    read -r -p '将停止并卸载 Radar Server，保留账号和配置。输入 UNINSTALL 确认：' answer
    [[ $answer == UNINSTALL ]] || { printf '已取消。\n'; return; }
    lock_service
    exec {maintenance}>"$lock_dir/update-lock"
    flock -n "$maintenance" || fail '更新正在进行。'
    [[ -L $root/current && ! -L $root && ! -L $root/releases ]] || fail '目录布局异常，未卸载。'
    grep -Fxq "# Managed by $APP_ID" "$unit_path" || fail '服务不属于本项目。'
    grep -Fxq 'Description=Radar update requests' "/etc/systemd/system/$APP_ID-update.socket" || fail '更新服务不属于本项目。'
    grep -Fxq "ExecStart=$control_path update-request" "/etc/systemd/system/$APP_ID-update@.service" || fail '更新助手不属于本项目。'
    systemctl disable --now "$APP_ID-update.socket" "$unit"
    rm -f -- "$unit_path" "/etc/systemd/system/$APP_ID-update.socket" "/etc/systemd/system/$APP_ID-update@.service" "$root/current"
    for dir in "$root/releases/"*; do
        if [[ -d $dir && ! -L $dir && ${dir##*/} =~ $version_pattern ]]; then
            rm -f -- "$dir/app"
            rmdir --ignore-fail-on-non-empty "$dir"
        fi
    done
    systemctl daemon-reload
    rm -f -- "$control_path"
    printf '服务已卸载。保留 /etc/%s/ 和 /var/lib/%s/，重装时沿用。\n' "$APP_ID" "$APP_ID"
}

menu() {
    local choice action answer
    local -a elevate=()
    if (( EUID != 0 )); then elevate=(sudo); fi
    while true; do
        printf '\nSub2API Radar · 服务管理\n'
        show_status
        printf '\n  1 查看状态    2 最近日志\n  3 启动服务    4 停止服务    5 重启服务\n'
        printf '\n  6 管理员账号  7 重置管理员密码\n  8 更新服务    9 卸载服务\n\n  0 退出\n'
        read -r -p '请选择：' choice || return 0
        case $choice in
            0) return ;;
            1) continue ;;
            2) action=logs ;;
            3) action=start ;;
            4|5|7)
                case $choice in
                    4) action=stop; prompt='停止服务会中断访问' ;;
                    5) action=restart; prompt='重启会短暂中断访问' ;;
                    7) action=rotate; prompt='重置管理员密码会撤销后台会话' ;;
                esac
                read -r -p "$prompt，确认？[y/N] " answer
                [[ $answer == y || $answer == Y ]] || continue ;;
            6) action='admin' ;;
            8)
                read -r -p '输入目标版本号，安装将重启服务（回车取消）：' answer
                [[ -n $answer ]] || continue
                "${elevate[@]}" "$control_path" install "$answer" || printf '未完成升级，请检查上方提示。\n'
                continue ;;
            9) "${elevate[@]}" "$control_path" uninstall || true; [[ -x $control_path ]] || return 0; continue ;;
            *) printf '请输入 0 到 9。\n'; continue ;;
        esac
        case $action in
            admin) "${elevate[@]}" "$control_path" admin status || true ;;
            rotate) "${elevate[@]}" "$control_path" admin rotate || true ;;
            *) "${elevate[@]}" "$control_path" "$action" || true ;;
        esac
    done
}

if [[ ${BASH_SOURCE[0]} != "$0" ]]; then return; fi
case ${1-menu} in
    menu) menu ;;
    uninstall) uninstall ;;
    install) shift; online_install "$@" ;;
    update-request) update_request ;;
    deploy) shift; deploy "$@" ;;
    status) show_status ;;
    logs) show_logs ;;
    start|stop|restart) change_service "$1" ;;
    viewer|admin)
        require_root
        lock_service
        command_name=$1
        shift
        cd "/var/lib/$APP_ID"
        exec runuser -u "$APP_ID" -- env RADAR_DATA_DIR=./data "$root/current/app" "$command_name" "$@"
        ;;
    -h|--help) usage ;;
    *) usage >&2; exit 2 ;;
esac
