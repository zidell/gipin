# Gipin

[소개 페이지와 다운로드](https://zidell.github.io/gipin/)

데스크톱 화면의 원하는 영역을 드래그해 즉시 독립된 플로팅 창으로 고정(pin)해 띄우는 경량 유틸리티입니다. C++20 + Qt 6 Widgets로 만들었으며 **Linux(KDE Plasma 6 Wayland) · macOS · Windows**에서 동작합니다.

## 주요 기능

- **자동 닫기**: 핀은 2초간 표시된 뒤 1초 동안 서서히 사라집니다. 사라지기 전에 위치나 크기를 바꾸면 원래 투명도로 돌아와 직접 닫을 때까지 유지됩니다.

- **즉시 크롭 & 원위치 플로팅**: 전체 화면 스냅샷 위에서 영역을 드래그해 놓는 즉시, 캡처된 위치와 보여지는 크기 그대로 독립된 플로팅 창을 띄웁니다.
- **OS별 고속 캡처**:
  - **Linux (KDE Plasma 6)**: `org.kde.KWin.ScreenShot2` D-Bus API로 raw 픽셀을 파이프로 직접 받아 zero-copy `QImage`로 렌더링하며, 미지원 환경에서는 `spectacle`·`grim`으로 폴백합니다.
  - **Windows**: `QScreen::grabWindow(0)`로 외부 프로세스·임시 파일 없이 활성 모니터를 즉시 메모리 캡처합니다.
  - **macOS**: 활성 모니터 영역에 대해 `screencapture -x -t bmp -R`로 비압축 고속 캡처하며 `NSFloatingWindowLevel` / `CanJoinAllSpaces`로 Space·전체화면 위에도 플로팅됩니다. 앱 번들 실행 파일(`Gipin.app/Contents/MacOS/Gipin --hotkey`) 자체가 Qt·AppKit 없이 Carbon만 링크한 순수 C 리스너로 동작해, macOS 권한 화면에 `Gipin` 이름과 아이콘으로 표시되면서 대기 메모리를 최소화합니다.
- **리사이즈 & 비율 자동 스냅**: 창 테두리·모서리 드래그로 자유롭게 크기를 조절할 수 있고, 리사이즈를 마치면 이미지 원본 비율에 딱 맞게 스냅되어 상단 제목표시줄이 좌우로 삐져나가지 않습니다.
- **투명도 조절**: 상단 제목표시줄(32px)의 슬라이더 또는 투핑거 좌우 스크롤로 `15% ~ 100%` 사이에서 투명도를 부드럽게 조절할 수 있습니다.
- **캡처 즉시 클립보드 복사·자동 저장**: 영역 또는 활성 창 캡처를 완료하면 자동으로 클립보드에 복사하고 지정 폴더에 원본 PNG를 저장합니다. Wayland에서는 `wl-copy`를 사용해 포커스 없이도 복사되고 창을 닫은 뒤에도 클립보드가 유지됩니다.
- **다중 인스턴스**: 실행할 때마다 독립 프로세스로 뜨므로 플로팅 창을 여러 개 동시에 띄워 비교·참조할 수 있습니다.

## 요구사항

- C++20 컴파일러 (`g++` / `clang++` / MSVC 2022), CMake 3.20+, Ninja
- Qt 6 (`Qt6Widgets`, 테스트 시 `Qt6Test`, Linux에서는 `Qt6DBus` 추가)
- Linux Wayland 클립보드 유지 권장: `wl-clipboard` (`wl-copy`)

## 빌드 및 설치

### Linux

```bash
git clone https://github.com/zidell/gipin.git
cd gipin
./install.sh
```

`install.sh`는 `build-rel/gipin`을 Release 모드로 빌드하고 다음 경로에 설치한 뒤 KDE 서비스 캐시(`kbuildsycoca6`)를 갱신합니다.

- `~/.local/bin/gipin`
- `~/.local/share/applications/dev.zidell.Gipin.desktop`
- `~/.local/share/icons/hicolor/scalable/apps/dev.zidell.Gipin.svg`
- `~/.local/share/doc/gipin/readme.txt` (설치 안내)
- `~/.config/gipin/config.toml` (없을 때만 주석 포함 기본 파일 생성)

### macOS

```bash
cmake -S . -B build-rel -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix qtbase)"
cmake --build build-rel
ctest --test-dir build-rel --output-on-failure
```

결과 번들은 `build-rel/Gipin.app`이며 `/Applications/Gipin.app`에 설치해 사용합니다. `/Applications/Gipin.app/Contents/MacOS/Gipin --hotkey`는 Qt 없이 Carbon `RegisterEventHotKey`만 사용해 `Cmd+Shift+4`를 대기하다가 입력 시에만 번들 내부의 `GipinUI`를 띄웁니다. 단축키는 `config.toml`의 `mac_hotkey`로 바꿀 수 있습니다.

### Windows (MSVC + Qt 6)

```powershell
cmake -S . -B build-win-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="<Qt6 경로>"
cmake --build build-win-release
windeployqt --release build-win-release\gipin.exe
```

빌드하면 `readme.txt`가 `gipin.exe` 옆에 복사됩니다.

## 실행

```bash
gipin                                        # 영역 크롭 후 플로팅
gipin /path/to/image.png                     # 기존 이미지 파일 바로 플로팅
gipin --opacity 0.75                         # 이번 실행의 초기 투명도 (0.15 ~ 1.0)
gipin --geometry 640,372,820,568             # 초기 위치·크기 지정 (X,Y,W,H)
gipin --screenshots-dir ~/Pictures/gipin     # 이번 실행의 자동 저장 폴더
```

캡처 파일은 `gipin-YYYYMMDD-HHMMSS.png` 이름으로 저장되며, 이름이 겹치면 번호를 붙입니다. 기존 이미지 파일을 열 때는 자동 복사·저장하지 않습니다.

## 환경설정

[Agent Discoverable Config](https://github.com/zidell/agent-discoverable-config) 컨벤션을 따릅니다. 사람이든 AI 에이전트든 설치된 앱만으로 설정 파일을 찾아 고칠 수 있게 하는 것이 목표입니다.

| OS | 실제 사용자 설정 파일 | 설치 안내(`readme.txt`) |
| --- | --- | --- |
| Linux | `${XDG_CONFIG_HOME:-~/.config}/gipin/config.toml` | `~/.local/share/doc/gipin/readme.txt` (prefix 설치 시 `<prefix>/share/doc/gipin/`) |
| macOS | `~/Library/Application Support/gipin/config.toml` | `Gipin.app/Contents/Resources/readme.txt` |
| Windows | `%APPDATA%\gipin\config.toml` | `gipin.exe` 옆 `readme.txt` |

설정 파일은 TOML 1.0의 부분집합(최상위 `키 = 값`)입니다. 각 키 바로 위 주석에 의미·타입·허용값·기본값·적용 시점이 있습니다. 첫 캡처나 `install.sh` 실행 때 주석 포함 기본 파일이 만들어지고, 그 뒤로 gipin은 이 파일을 다시 쓰지 않습니다.

| 키 | 기본값 | 내용 |
| --- | --- | --- |
| `opacity` | `1.0` | 새 플로팅 창의 초기 투명도 (`0.15`..`1.0`) |
| `screenshots_dir` | `""` | 자동 저장 폴더 (빈 값이면 OS 기본 폴더: Linux `~/ssh-storage/screenshots`, Windows `사진\Screenshots`, macOS는 외장 `ssh-storage` → `~/ssh-storage` → `사진/Screenshots`) |
| `auto_copy` | `true` | 캡처 직후 클립보드 자동 복사 |
| `auto_save` | `true` | 캡처 직후 PNG 자동 저장 |
| `mac_hotkey` | `"Cmd+Shift+4"` | macOS 상주 리스너의 전역 단축키 |

우선순위는 명령줄 인자 > 환경변수 `GIPIN_SCREENSHOTS_DIR`(자동 저장 폴더만) > `config.toml` > 기본값입니다. gipin은 캡처할 때마다 새로 실행되므로 설정은 다음 캡처부터 반영됩니다. `mac_hotkey`만 상주 리스너를 다시 시작해야 합니다.

```bash
gipin --config-path            # 활성 설정 파일 경로 (GUI·캡처 없이 바로 종료)
gipin --init-config            # 없으면 주석 포함 기본 파일 생성 (기존 파일은 덮어쓰지 않음)
gipin --print-default-config   # 기본 파일 내용 출력
gipin --check-config           # 문법·타입·범위 검사 (문제 있으면 종료 코드 1)
gipin --show-config            # 지금 적용될 값과 출처
```

키·기본값·설명의 단일 원본은 `src/gipin_config.cpp`의 스키마 표입니다. 기본 설정 파일, 검사, 테스트가 모두 이 표에서 나옵니다. 키를 추가하거나 바꾸면 `docs/readme.txt`의 항목 목록도 함께 고칩니다. macOS 리스너(`src/mac_launcher.c`)는 Qt 없이 `mac_hotkey` 한 줄만 직접 읽으므로, 단축키 문법을 바꾸면 `validateMacHotkey`와 함께 맞춥니다.

## 조작법

| 입력 | 동작 |
| --- | --- |
| 크롭 모드에서 드래그 후 놓기 또는 두 모서리 차례로 클릭 | 처음 누른 지점에서 5px 이내에 놓으면 다음 클릭까지 선택을 유지합니다. 선택을 마치면 핀을 띄우고 클립보드에 복사한 뒤 PNG로 저장합니다. |
| 크롭 모드 `Space` (드래그 전) | 현재 활성 창 즉시 캡처·플로팅·클립보드 복사·PNG 자동 저장 |
| 크롭 모드 `Esc` / 우클릭 | 취소 |
| 본체 또는 제목표시줄 드래그 | 창 이동 |
| 테두리·모서리 드래그 | 창 리사이즈 (놓으면 원본 비율 자동 스냅) |
| 투핑거 좌우 스크롤 / `Alt`·`Shift` + 휠 / `[` `]` | 투명도 조절 (`15% ~ 100%`) |
| 투핑거 위아래 스크롤 / 마우스 휠 / `+` `-` | 부드러운 확대·축소 |
| `1:1` 버튼 / `0` / `1` / 더블클릭 | 원본 크기 복원 |
| `Ctrl+C` (macOS: `⌘C`) | 클립보드에 이미지 복사 |
| `Ctrl+S` | 다른 이름으로 저장 다이얼로그 |
| `×` 버튼 / `Esc` / `Ctrl+W` / `Q` | 현재 플로팅 창 닫기 |

## KDE Plasma 6 Wayland 참고

Wayland 프로토콜은 클라이언트가 스스로 항상 위(Keep Above)나 창 좌표를 강제하는 것을 제한합니다. KDE Plasma 6에서 최상의 사용감을 얻으려면 다음을 함께 설정하는 것을 권장합니다.

- **전역 단축키**: KDE 시스템 설정 → 단축키에서 원하는 조합키(예: `Meta+Ctrl+Alt+C`)를 `Gipin` 실행에 연결
- **KWin 창 규칙 (`kwinrulesrc`)**: `wmclass=dev.zidell.Gipin`에 대해 `Keep above: Force Yes`, `No titlebar and frame: Force Yes` 설정
- **원위치 배치**: `FloatingPinWindow`는 창 생성 직후 초기 타이틀을 `Gipin@x,y,w,h` 형식으로 250ms 동안 노출하므로, KWin 스크립트에서 `windowAdded` 시 `frameGeometry`를 1회 배치하면 크롭한 자리에 정확히 겹쳐 띄울 수 있습니다.

## 테스트

```bash
ctest --test-dir build-rel --output-on-failure
```

## 라이선스

[GNU General Public License v3.0](LICENSE)
