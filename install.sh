#!/usr/bin/env bash
set -euo pipefail

repo_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
build_dir="$repo_dir/build-rel"
bin_dir="$HOME/.local/bin"
app_dir="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
icon_dir="${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/scalable/apps"
doc_dir="${XDG_DATA_HOME:-$HOME/.local/share}/doc/gipin"

cmake -S "$repo_dir" -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$build_dir"

mkdir -p "$bin_dir" "$app_dir" "$icon_dir" "$doc_dir"

ln -sfn "$build_dir/gipin" "$bin_dir/gipin"
sed "s|^Exec=gipin$|Exec=$bin_dir/gipin|" "$repo_dir/dev.zidell.Gipin.desktop" > "$app_dir/dev.zidell.Gipin.desktop"
chmod 644 "$app_dir/dev.zidell.Gipin.desktop"
ln -sfn "$repo_dir/icons/dev.zidell.Gipin.svg" "$icon_dir/dev.zidell.Gipin.svg"
ln -sfn "$repo_dir/docs/readme.txt" "$doc_dir/readme.txt"

# 주석 포함 기본 설정 파일을 만든다(이미 있으면 그대로 둔다).
"$build_dir/gipin" --init-config

if command -v kbuildsycoca6 >/dev/null 2>&1; then
    kbuildsycoca6 --noincremental >/dev/null 2>&1 || true
    LANG=ko_KR.UTF-8 LC_ALL=ko_KR.UTF-8 kbuildsycoca6 --noincremental >/dev/null 2>&1 || true
fi

printf 'Installed gipin -> %s/gipin\n' "$bin_dir"
