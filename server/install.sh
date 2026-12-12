#!/usr/bin/env bash
# Interactive installer for the verified Linux archive.
set -euo pipefail
set +x
umask 077
src=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)
fail() { printf '安装失败：%s\n' "$*" >&2; exit 1; }
[[ $EUID == 0 && $(uname -s) == Linux && -d /run/systemd/system ]] || fail '请在运行 systemd 的 Linux 上执行 sudo bash install.sh。'
case $(uname -m) in
    x86_64) arch=amd64 ;;
    aarch64|arm64) arch=arm64 ;;
    *) fail '不支持的处理器架构。' ;;
esac
for tool in curl flock install sha256sum systemctl getent useradd runuser ss; do
    command -v "$tool" >/dev/null || fail "缺少 $tool，请安装对应系统工具后重试。"
done
shopt -s nullglob
bins=("$src"/radar-server-*-linux-"$arch")
[[ ${#bins[@]} == 1 && -f $src/deploy.sh ]] || fail "请完整解压对应 linux-$arch 的发布包。"
bin=${bins[0]}
name=${bin##*/}
[[ $name =~ ^radar-server-([0-9]+\.[0-9]+\.[0-9]+)-linux-$arch$ ]] || fail '发布包文件名异常。'
version=${BASH_REMATCH[1]}
read -r hash listed <"$bin.sha256"
actual=$(sha256sum "$bin")
[[ $listed == "$name" && $hash == "${actual%% *}" ]] || fail '程序 SHA256 不匹配。'

exec 9>/run/radar-server-install.lock
flock -n 9 || fail '已有安装向导正在运行。'
config=/etc/radar-server/service.env
control=/usr/local/bin/radar-server
admin_addr=127.0.0.1:8788
[[ ! -L /etc/radar-server && ! -L $config ]] || fail '配置目录或文件不能是符号链接。'
if [[ -e $config ]]; then
    [[ -s $config ]] || fail "配置为空，请先检查 $config。"
    printf '沿用现有配置 %s。\n' "$config"
    while IFS='=' read -r key value; do
        if [[ $key == RADAR_ADMIN_LISTEN ]]; then admin_addr=${value//\"/}; fi
    done <"$config"
else
    if [[ -n $(ss -Hltn 'sport = :8787 or sport = :8788') ]]; then fail '8787 或 8788 端口已被占用。'; fi
    printf '\nSub2API Radar Server %s · 首次安装\n' "$version"
    exec 3<>/dev/tty || fail '首次安装需要交互终端，或预先配置 /etc/radar-server/service.env。'
    while true; do
        read -r -u 3 -p 'Sub2API 地址 [http://127.0.0.1:8080]：' url
        url=${url:-http://127.0.0.1:8080}
        if [[ $url =~ ^(https://[a-zA-Z0-9.-]+|http://(localhost|127\.0\.0\.1)|https?://\[::1\])(:[0-9]{1,5})?(/[a-zA-Z0-9._~/-]*)?$ ]]; then break; fi
        printf '请填写 HTTPS 地址或本机 HTTP 地址，不要包含用户名、密码或查询参数。\n'
    done
    while true; do
        IFS= read -r -s -u 3 -p 'Sub2API Admin API Key（输入不回显）：' secret
        printf '\n'
        if [[ $secret =~ ^[[:graph:]]+$ && $secret != *"'"* && $secret != *'\'* ]]; then break; fi
        printf '密钥不能为空或含空白、单引号、反斜线。\n'
    done
    while true; do
        read -r -u 3 -p '采集间隔，单位秒 [60]：' seconds
        seconds=${seconds:-60}
        if [[ $seconds =~ ^[1-9][0-9]{0,4}$ ]] && ((seconds >= 5 && seconds <= 86400)); then break; fi
        printf '请输入 5 至 86400 的整数。\n'
    done
    exec 3>&-
    install -d -m 0700 /etc/radar-server
    tmp=$(mktemp /etc/radar-server/.settings.XXXXXXXX)
    trap 'rm -f -- "$tmp"' EXIT
    printf "SUB2API_URL='%s'\nSUB2API_ADMIN_KEY='%s'\nRADAR_INTERVAL=%ss\nRADAR_ADMIN_LISTEN=%s\n" \
        "$url" "$secret" "$seconds" "$admin_addr" >"$tmp"
    unset secret
    ln "$tmp" "$config"
    rm -f -- "$tmp"
    trap - EXIT
fi

bash "$src/deploy.sh" deploy "$version" "$bin" "$bin.sha256"
if [[ ! -f /var/lib/radar-server/data/admin.json ]]; then
    # Never send first-run credentials into a pipe or a deployment log.
    if [[ -t 1 ]]; then
        "$control" admin init
    else
        receipt=$(mktemp /run/radar-server-deploy/credentials.XXXXXXXX)
        "$control" admin init >"$receipt"
        printf '首次登录凭据保存在 %s（仅 root 可读，重启前领取并删除）。\n' "$receipt"
    fi
    "$control" restart
else
    "$control" admin status
    printf '已保留管理员密码和查看账号。\n'
fi
systemctl enable --now radar-server.service
for _ in {1..20}; do
    running=$(curl -q -fsS --noproxy '*' --max-time 1 http://127.0.0.1:8787/health 2>/dev/null) || running=''
    if [[ $running == "$version" ]]; then break; fi
    sleep 1
done
[[ $running == "$version" ]] || fail '服务未就绪，请执行 sudo radar-server logs。'
if [[ $admin_addr != off ]]; then
    curl -q -fsS --noproxy '*' --max-time 5 "http://$admin_addr/" -o /dev/null || fail '管理后台未就绪，请检查配置和端口。'
    printf '管理后台（仅服务器本机）：http://%s/\n' "$admin_addr"
    printf '远程管理：在自己电脑上运行 ssh -N -L 18788:%s 用户名@服务器地址，再打开 http://127.0.0.1:18788/\n' "$admin_addr"
else
    printf '管理后台已按原配置关闭。\n'
fi
printf 'Radar Server %s 安装完成，已启用开机启动。\n查看 API：http://127.0.0.1:8787（外部访问请配置 HTTPS 反向代理）\n管理菜单：sudo radar-server\n' "$version"
