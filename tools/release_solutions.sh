#!/usr/bin/env bash
# Copy the solutions of finished sheets to exercises/solutions/sheetNN/, where
# the students find them:
#
#   exercises/pdf/SheetNN_solutions.pdf           -> SheetNN_solutions.pdf
#   code/solutions/wokwi/sheetNN_*/               -> wokwi/sheetNN_*/
#   code/solutions/wokwi_vscode/sheetNN_*/ + .code-workspace -> wokwi_vscode/
#   code/solutions/jslinux/sheetNN/               -> jslinux/
#   code/solutions/bonus/jslinux/sheetNN/         -> jslinux_bonus/
#
# Only files tracked by git are copied (no .pio build folders). The chip
# paths in wokwi.toml are rewritten, so the VS Code copies still find the
# prebuilt chips in code/wokwi_vscode/chips/.
# The masters stay in code/solutions/ and exercises/pdf/: edit there, rebuild
# the PDF, then rerun this script.
#
#   tools/release_solutions.sh 01 02 03
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
cd "$root"
(( $# )) || { echo "usage: $0 NN [NN ...]" >&2; exit 2; }

# copy_tracked <source dir> <target dir>
copy_tracked() {
  local from="$1" to="$2" file
  while IFS= read -r file; do
    mkdir -p "$to/$(dirname "${file#"$from"/}")"
    cp "$file" "$to/${file#"$from"/}"
  done < <(git ls-files "$from")
}

for nn in "$@"; do
  out="exercises/solutions/sheet$nn"
  rm -rf "$out"
  mkdir -p "$out"
  cp "exercises/pdf/Sheet${nn}_solutions.pdf" "$out/"
  for dir in code/solutions/wokwi/sheet${nn}_*/; do
    [[ -d "$dir" ]] && copy_tracked "${dir%/}" "$out/wokwi/$(basename "$dir")"
  done
  for dir in code/solutions/wokwi_vscode/sheet${nn}_*/; do
    [[ -d "$dir" ]] || continue
    copy_tracked "${dir%/}" "$out/wokwi_vscode/$(basename "$dir")"
    # code/solutions/wokwi_vscode/<proj> -> exercises/solutions/sheetNN/wokwi_vscode/<proj>
    sed -i "s|'../../../wokwi_vscode/chips/|'../../../../../code/wokwi_vscode/chips/|" \
      "$out/wokwi_vscode/$(basename "$dir")/wokwi.toml"
  done
  ws="code/solutions/wokwi_vscode/sheet$nn.code-workspace"
  [[ -f "$ws" ]] && cp "$ws" "$out/wokwi_vscode/"
  [[ -d "code/solutions/jslinux/sheet$nn" ]] && copy_tracked "code/solutions/jslinux/sheet$nn" "$out/jslinux"
  [[ -d "code/solutions/bonus/jslinux/sheet$nn" ]] && copy_tracked "code/solutions/bonus/jslinux/sheet$nn" "$out/jslinux_bonus"
  echo "released: $out"
done
