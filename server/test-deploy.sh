#!/usr/bin/env bash
# Exercise the real request parser, locking and checksum paths with isolated fixtures.
set -euo pipefail
source "$(dirname "$0")/deploy.sh"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
lock_dir="$work/run"
control_path=fixture_deploy
require_root() { :; }
chown() { :; }
probe_version() { if [[ -f $work/done ]]; then printf '0.10.0'; else printf '0.8.0'; fi; }
fixture_deploy() {
    [[ $1 == deploy && $2 == 0.10.0 ]] || return 1
    [[ $mode != reject ]] || return 1
    touch "$work/done"
}
hash=$(printf fixture | sha256sum | cut -d' ' -f1)
fixture_hash=$hash
id=$(printf task | sha256sum | cut -d' ' -f1)
curl() {
    local dest
    while [[ $1 != -o ]]; do shift; done
    dest=$2
    [[ $3 == https://github.com/bunnya33/sub2api_monitor/releases/download/server-v0.10.0/* ]]
    case $dest in
      *.sha256) printf '%s  %s\n' "$fixture_hash" "$(basename "${dest%.sha256}")" >"$dest" ;;
      *) printf '%s' "$mode" >"$dest" ;;
    esac
}
check() { [[ $(<"$lock_dir/update-state") == "$id 0.10.0 $1" ]]; }
mode=fixture
(update_request <<<"prepare $id 0.10.0 $hash")
check ready
mode=reject
(update_request <<<"apply $id 0.10.0 -")
check restored
mode=broken
set +e
(set -e; update_request <<<"prepare $id 0.10.0 $hash")
result=$?
set -e
[[ $result != 0 ]]
check failed
mode=fixture
(update_request <<<"prepare $id 0.10.0 $hash")
(update_request <<<"apply $id 0.10.0 -")
check completed
if (update_request <<<"prepare $id 0.8.0 $hash"); then exit 1; fi
if (update_request <<<"apply $id ../invalid -"); then exit 1; fi
printf 'PASS update helper: verified preparation, failed checksum, restart, recovery, invalid versions\n'
