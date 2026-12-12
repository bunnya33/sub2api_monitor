#!/usr/bin/env bash
# Run from a terminal: curl -fsSL https://raw.githubusercontent.com/bunnya33/sub2api_monitor/main/bootstrap.sh | bash
set -euo pipefail

bootstrap() (
    set -euo pipefail
    umask 077
    fail() { printf '安装失败：%s\n' "$*" >&2; exit 1; }
    [[ $(uname -s) == Linux && -d /run/systemd/system ]] || fail '需要运行 systemd 的 Linux。'
    case $(uname -m) in
        x86_64) arch=amd64 ;;
        aarch64|arm64) arch=arm64 ;;
        *) fail '仅支持 Linux x86_64 和 ARM64。' ;;
    esac
    for tool in curl tar sha256sum mktemp; do command -v "$tool" >/dev/null || fail "缺少 $tool。"; done
    elevate=()
    if (( EUID != 0 )); then
        command -v sudo >/dev/null || fail '请以 root 身份运行或先安装 sudo。'
        elevate=(sudo)
    fi
    tmp=$(mktemp -d)
    trap 'rm -rf -- "$tmp"' EXIT
    repo=bunnya33/sub2api_monitor
    download() {
        curl -q -fsSL --proto '=https' --proto-redir '=https' --retry 3 --connect-timeout 15 \
            --max-time 300 --max-filesize "$3" -o "$2" "$1"
    }

    version=${RADAR_VERSION:-}
    digest=''
    if [[ -z $version ]]; then
        command -v python3 >/dev/null || fail '自动选版需要 python3，或通过 RADAR_VERSION 指定版本。'
        printf '正在检查 Radar Server 正式版本（linux-%s）…\n' "$arch"
        download "https://api.github.com/repos/$repo/releases?per_page=100" "$tmp/releases.json" 8388608
        selection=$(python3 - "$arch" 3<"$tmp/releases.json" <<'PY'
import json, os, re, sys
arch = sys.argv[1]
eligible = []
for release in json.load(os.fdopen(3)):
    tag = release.get("tag_name", "")
    if release.get("draft") or release.get("prerelease") or not re.fullmatch(r"server-v[0-9]+\.[0-9]+\.[0-9]+", tag):
        continue
    version = tag[8:]
    archive = f"radar-server-{version}-linux-{arch}.tar.gz"
    assets = {a["name"]: a for a in release["assets"]}
    digest = assets.get(archive, {}).get("digest") or ""
    if archive+".sha256" in assets and re.fullmatch(r"sha256:[0-9a-f]{64}", digest):
        eligible.append((tuple(map(int, version.split("."))), version, digest[7:]))
if not eligible:
    sys.exit("没有找到适用的 Radar Server 正式发布包。")
print(*max(eligible)[1:])
PY
        )
        read -r version digest <<<"$selection"
    fi
    [[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail '版本号无效。'
    name="radar-server-$version-linux-$arch"
    archive="$name.tar.gz"
    base="https://github.com/$repo/releases/download/server-v$version"
    printf '正在下载 %s…\n' "$archive"
    download "$base/$archive.sha256" "$tmp/checksum" 1024
    read -r hash listed <"$tmp/checksum"
    [[ $hash =~ ^[0-9a-f]{64}$ && $listed == "$archive" ]] || fail '发布包校验文件无效。'
    [[ -z $digest || $hash == "$digest" ]] || fail 'GitHub 资产摘要不一致。'
    download "$base/$archive" "$tmp/$archive" 67108864
    actual=$(sha256sum "$tmp/$archive")
    [[ ${actual%% *} == "$hash" ]] || fail '下载文件损坏，未执行安装。'
    mkdir "$tmp/pkg"
    tar -xzf "$tmp/$archive" --no-same-owner --no-same-permissions -C "$tmp/pkg" -- install.sh deploy.sh "$name" "$name.sha256"
    for file in install.sh deploy.sh "$name" "$name.sha256"; do
        [[ -f $tmp/pkg/$file && ! -L $tmp/pkg/$file ]] || fail "发布包内容无效：$file"
    done
    printf '校验通过，开始安装 Radar Server %s。\n' "$version"
    "${elevate[@]}" bash "$tmp/pkg/install.sh"
)

# Keep the call last so the whole script is parsed before consuming a pipe.
bootstrap
