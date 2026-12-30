#!/usr/bin/env bash
set -euo pipefail

repo_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
build_dir="$repo_dir/build-rel"

# 내 기기에는 배포본이 아니라 이 저장소의 로컬 빌드를 설치한다.
if [[ "$(uname)" == Darwin ]]; then
    export PATH="/opt/homebrew/bin:$PATH"
    cmake -S "$repo_dir" -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix qtbase)"
    cmake --build "$build_dir"
    # 같은 Developer ID로 서명해야 다시 빌드해도 화면 기록 권한이 유지된다.
    identity=$(security find-identity -v -p codesigning | awk '/"Developer ID Application: / {print $2; exit}')
    [[ -n "$identity" ]] || { echo "Developer ID Application 인증서가 없습니다" >&2; exit 1; }
    codesign --force --deep --sign "$identity" "$build_dir/Gipin.app"
    codesign --verify --deep --strict "$build_dir/Gipin.app"
    label=dev.zidell.gipin.hotkey
    plist="$HOME/Library/LaunchAgents/$label.plist"
    launchctl bootout "gui/$(id -u)/$label" 2>/dev/null || true
    pkill -f /Applications/Gipin.app/Contents/MacOS/Gipin || true
    rm -rf /Applications/Gipin.app
    ditto "$build_dir/Gipin.app" /Applications/Gipin.app
    if [[ -f "$plist" ]]; then
        launchctl bootstrap "gui/$(id -u)" "$plist"
    else
        open /Applications/Gipin.app
    fi
    printf 'Installed local build -> /Applications/Gipin.app\n'
    exit 0
fi
bin_dir="$HOME/.local/bin"
app_dir="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
icon_dir="${XDG_DATA_HOME:-$HOME/.local/share}/icons/hicolor/scalable/apps"
doc_dir="${XDG_DATA_HOME:-$HOME/.local/share}/doc/gipin"

cmake -S "$repo_dir" -B "$build_dir" -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build "$build_dir"

mkdir -p "$bin_dir" "$app_dir" "$icon_dir" "$doc_dir"

ln -sfn "$build_dir/gipin" "$bin_dir/gipin"
sed "s|^Exec=gipin|Exec=$bin_dir/gipin|" "$repo_dir/dev.zidell.Gipin.desktop" > "$app_dir/dev.zidell.Gipin.desktop"
chmod 644 "$app_dir/dev.zidell.Gipin.desktop"
ln -sfn "$repo_dir/icons/dev.zidell.Gipin.svg" "$icon_dir/dev.zidell.Gipin.svg"
ln -sfn "$repo_dir/docs/readme.txt" "$doc_dir/readme.txt"

# 주석 포함 기본 설정 파일을 만든다(이미 있으면 그대로 둔다).
"$build_dir/gipin" --init-config

if command -v kbuildsycoca6 >/dev/null 2>&1; then
    kbuildsycoca6 --noincremental >/dev/null 2>&1 || true
    LANG=ko_KR.UTF-8 LC_ALL=ko_KR.UTF-8 kbuildsycoca6 --noincremental >/dev/null 2>&1 || true
fi

# 떠 있는 트레이는 새 빌드로 다시 띄운다.
if pkill -f -- "gipin --tray" 2>/dev/null; then
    sleep 1
    systemctl --user reset-failed gipin-tray 2>/dev/null || true
    systemd-run --user --unit=gipin-tray --collect "$bin_dir/gipin" --tray >/dev/null
fi

printf 'Installed gipin -> %s/gipin\n' "$bin_dir"
