#!/usr/bin/env bash
# run.sh <name> <command...>: runs a command and keeps its output in build/logs/<name>.log.
# If it fails on GitHub, the lines that tell why appear on the page of the build, where everybody can read them.
export LC_ALL=C.UTF-8
set -euo pipefail

logs="$(cd "$(dirname "$0")/../.." && pwd)/build/logs"
name=$1
shift
mkdir -p "$logs"
log="$logs/$name.log"

echo "== $name: $*"
if "$@" 2>&1 | tee "$log"; then exit 0; fi

# One message on the page of the build. It has one line and at most 4096 characters.
message() {
  local text
  text="$(tr -d '\r' | cut -c1-240 | head -c 3600 | sed 's/%/%25/g' | awk '{ printf "%s%%0A", $0 }')" || true
  printf '::error title=%s::%s\n' "$1" "$text"
}

if [ -n "${GITHUB_ACTIONS:-}" ]; then
  why='(error|Error|ERROR|fatal): |Error [0-9]+$|\*\*\* |undefined reference|No such file|not found|FAIL|Failed|Exception'
  { grep -E "$why" "$log" || true; } | tail -n 25 | message "$name failed" || true
  tail -n 25 "$log" | message "$name (last lines)" || true
fi
exit 1
