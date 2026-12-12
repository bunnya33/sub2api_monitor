#!/usr/bin/env bash
# Test bootstrap resolution with local Release fixtures. Real service installation is CI-only.
set -euo pipefail
version=${1:?missing version}
repo=$(cd "$(dirname "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
export src="$repo/server/dist" fixture_version="$version"
archive="radar-server-$version-linux-amd64.tar.gz"
export archive
digest=$(sha256sum "$src/$archive")
export fixture_digest=${digest%% *}
curl() {
    local out url
    while [[ $1 != -o ]]; do shift; done
    out=$2
    url=$3
    case $url in
        https://api.github.com/repos/bunnya33/sub2api_monitor/releases*)
            printf '[{"tag_name":"server-v99.1.1","draft":true},{"tag_name":"v3.0.0"},{"tag_name":"server-v%s","assets":[{"name":"%s","digest":"sha256:%s"},{"name":"%s.sha256"}]}]' \
                "$fixture_version" "$archive" "$fixture_digest" "$archive" >"$out" ;;
        "https://github.com/bunnya33/sub2api_monitor/releases/download/server-v$fixture_version/$archive"*)
            cp "$src/${url##*/}" "$out" ;;
        *) return 1 ;;
    esac
}
export -f curl
# Intercept privilege escalation on a development machine. Never run install.sh there.
[[ $EUID != 0 ]]
sudo() {
    [[ $1 == bash && $2 == */pkg/install.sh && -s $2 ]]
    [[ -f ${2%/*}/deploy.sh && -f ${2%/*}/${archive%.tar.gz} ]]
}
export -f sudo
bash <"$repo/bootstrap.sh"
if fixture_digest=$(printf '%064d' 0) bash <"$repo/bootstrap.sh"; then exit 1; fi
unset -f sudo curl
[[ ${GITHUB_ACTIONS:-} == true && ${RUNNER_ENVIRONMENT:-} == github-hosted ]] || exit 0
[[ ! -e /opt/radar-server && ! -e /etc/radar-server && ! -e /var/lib/radar-server ]]
cd "$work"
tar -xzf "$src/$archive"
# The tty transcript contains disposable credentials. Never print it in CI.
printf 'http://127.0.0.1:1\nfixture-token\n60\n' | timeout 90 script -qe -c 'sudo bash install.sh' /dev/null >"$work/transcript" || {
    sudo systemctl status radar-server --no-pager || true
    sudo journalctl -u radar-server -n 25 --no-pager || true
    exit 1
}
grep -q '仅本次显示' "$work/transcript"
check() {
    systemctl is-enabled --quiet radar-server.service
    systemctl is-active --quiet radar-server-update.socket
    [[ $(curl -fsS http://127.0.0.1:8787/health) == "$version" ]]
    curl -fsS http://127.0.0.1:8788/ | grep -q 'Sub2API Radar'
    sudo sha256sum /etc/radar-server/service.env /var/lib/radar-server/data/admin.json
}
before=$(check)
sudo bash install.sh
after=$(check)
[[ $before == "$after" ]]
printf '0\n' | sudo radar-server
printf 'UNINSTALL\n' | sudo radar-server uninstall
[[ ! -e /usr/local/bin/radar-server && ! -e /opt/radar-server/current ]]
[[ $(sudo sha256sum /etc/radar-server/service.env /var/lib/radar-server/data/admin.json) == "$before" ]]
printf 'PASS Linux systemd installation, credentials, idempotence and removal\n'
