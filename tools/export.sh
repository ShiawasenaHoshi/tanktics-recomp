#!/bin/sh
# Ghidra headless → re/pcode/. Требует GHIDRA_INSTALL_DIR и JAVA_HOME (или значения по умолчанию ниже).
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
GHIDRA=${GHIDRA_INSTALL_DIR:-$HOME/Tools/ghidra_12.2_PUBLIC}
export JAVA_HOME=${JAVA_HOME:-/opt/homebrew/opt/openjdk/libexec/openjdk.jdk/Contents/Home}
PROJ=$(mktemp -d)
trap 'rm -rf "$PROJ"' EXIT
mkdir -p "$ROOT/re" "$ROOT/build"
EXTRA_LIST="$ROOT/build/export_extra_entries.txt"
{
  for f in "$ROOT/tools/ghidra/extra_entries.txt" "$ROOT/re/missing_entries.txt"; do
    [ -f "$f" ] || continue
    grep -v '^#' "$f" | grep -v '^[[:space:]]*$' || true
  done
} >"$EXTRA_LIST"
"$GHIDRA/support/analyzeHeadless" "$PROJ" tt \
  -import "$ROOT/original/game/tankEngl.exe" \
  -scriptPath "$ROOT/tools/ghidra" \
  -postScript ExportPcode.java "$ROOT/re/pcode" "$EXTRA_LIST" \
  -deleteProject 2>&1 | grep -E 'ExportPcode|ERROR|Exception' || true
test -s "$ROOT/re/pcode/functions.json"
echo "ok: re/pcode"