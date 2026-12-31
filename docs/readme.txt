Gipin — 설치 사용자·AI 에이전트용 안내
========================================

Gipin은 화면 영역을 드래그해 크롭하고, 그 영역을 리사이즈·투명도 조절이 가능한
플로팅 창으로 띄우는 앱이다(Linux KDE Plasma 6 Wayland · macOS · Windows).
영역을 드래그하거나 양쪽 모서리를 차례로 클릭해 선택한다. 처음 누른 곳에서
5px 이내에 놓으면 버튼을 누르지 않고도 다음 클릭까지 영역을 조절할 수 있다.
핀은 기본 2초 뒤부터 1초간 서서히 사라진다(fade_after_seconds).
가로 또는 세로로 처음 너비 또는 높이의 5% 이상 옮기거나 크기를 5% 이상 바꾸면
사라지는 도중에도 원래 투명도로 돌아와 직접 닫을 때까지 유지된다.
이 파일은 설치된 앱과 함께 배포되며, 환경설정을 찾아 바꾸는 방법을 설명한다.
소스: https://github.com/zidell/gipin


1. 실제 사용자 설정 파일
------------------------

앱이 실제로 읽는 파일은 하나다. 경로는 실행 파일에 물어보는 것이 가장 정확하다.

    gipin --config-path
    (macOS: /Applications/Gipin.app/Contents/MacOS/Gipin --config-path
     Windows: gipin.exe --config-path)

일반적인 위치:

    Linux    ${XDG_CONFIG_HOME:-~/.config}/gipin/config.toml
    macOS    ~/Library/Application Support/gipin/config.toml
    Windows  %APPDATA%\gipin\config.toml

설치 폴더·소스 저장소에는 예제 설정 파일이 없다. 기본값과 항목 설명의 원본은
앱 안에 있고, 위 사용자 파일만 고치면 된다.


2. 파일이 없을 때
-----------------

캡처를 한 번 실행하면 주석 포함 기본 파일이 자동으로 만들어진다. 바로 만들려면:

    gipin --init-config            # 없을 때만 생성, 기존 파일은 덮어쓰지 않음
    gipin --print-default-config   # 기본 파일 내용을 stdout으로 출력만 함


3. 형식과 항목
--------------

TOML 1.0의 부분집합이다. UTF-8, 최상위 `키 = 값`만 쓰며 값은 문자열("..." 또는
'...'), 숫자, true/false다. 테이블([섹션])·배열·여러 줄 문자열은 지원하지 않는다.
`#` 뒤는 주석이다. 각 키 바로 위 주석에 의미·타입·허용값·기본값·적용 시점이 있으므로
설정 파일만 읽어도 고칠 수 있다.

    opacity          새 플로팅 창의 초기 투명도, 0.15..1.0 (기본 1.0)
    screenshots_dir  캡처 PNG 자동 저장 폴더 ("" = OS 기본 폴더)
    auto_copy        캡처 직후 클립보드 자동 복사 (기본 true)
    auto_save        캡처 직후 PNG 자동 저장 (기본 true)
    hotkey           트레이의 전역 캡처 단축키 ("" = macOS Cmd+Shift+4, 그 외 Ctrl+Shift+4,
                     "none" = 끔)
    fade_after_seconds  핀이 사라지기 시작할 때까지의 초 (기본 2.0, 0 = 사라지지 않음)

우선순위:
  opacity          --opacity 인자 > config.toml > 기본값
  screenshots_dir  --screenshots-dir 인자 > 환경변수 GIPIN_SCREENSHOTS_DIR > config.toml > OS 기본

Gipin은 처음 생성할 때와 설정 창에서 저장할 때만 이 파일을 쓴다. 설정 창은 바꾼
값의 줄만 고치고 주석은 그대로 둔다. 키를 지우면 그 키는 기본값으로 돌아간다.

비밀 값(API 키·토큰·비밀번호)은 없다. 설정 파일 전체를 읽어도 안전하다.


4. 고치고 적용하기
------------------

1) gipin --config-path 로 활성 파일을 확인한다.
2) 요청과 관련된 키만 고치고 나머지 줄·주석은 그대로 둔다.
3) gipin --check-config 로 검사한다. 문제가 있으면 줄 번호·키·허용값을 stderr에
   출력하고 종료 코드 1을 돌려준다.
4) 적용:
   - 저장하면 다음 캡처부터 반영된다. 실행 중인 트레이는 단축키를 바로 다시 등록하므로
     재시작이 필요 없다. 이미 떠 있는 플로팅 창에는 반영되지 않는다.
5) 검증: gipin --show-config 로 지금 실행하면 적용될 값과 출처(기본값·config.toml·
   환경변수)를 확인한다. 이어 실제로 캡처해 동작(저장 폴더의 새 PNG, 클립보드 등)을
   확인한다.

잘못된 값이 있으면 앱은 그 키만 기본값을 쓰고 나머지는 적용하며 stderr에 경고한다.
알 수 없는 키도 경고만 하고 무시한다.


5. 단축키
---------

트레이(gipin --tray, macOS는 앱 실행)가 hotkey 값을 전역 단축키로 등록한다.
Linux는 KDE에서만 지원한다. 등록에 실패하면 알림과 설정 창에 이유가 나온다.
사용자가 고른 키는 Gipin이 우선한다. 다른 프로그램의 단축키를 직접 지울 필요가 없다.
(KDE: 기존 동작에서 가져오고 종료·변경 시 돌려줌 / Windows: 키보드 훅 /
 macOS: 겹치는 시스템 단축키를 실행 중에만 끔)
트레이 없이 OS·AutoHotkey 등에서 gipin --capture를 단축키에 연결해도 된다.
로그인 시 자동 실행은 설정 창에서 켠다(처음 설정할 때 체크돼 있다).


6. 그 밖의 명령
---------------

    gipin                         영역 크롭 후 플로팅 (크롭 중 Space: 활성 창 캡처, Esc: 취소)
                                  macOS 앱은 인자 없이 실행하면 메뉴바에 상주한다
    gipin --tray                  트레이·메뉴바 상주 (전역 단축키)
    gipin --capture               영역 크롭 후 플로팅
    gipin --settings              설정 창
    gipin 이미지경로               기존 이미지 파일 바로 플로팅 (자동 복사·저장 안 함)
    gipin --opacity 0.75          이번 실행의 초기 투명도
    gipin --geometry X,Y,W,H      이번 실행의 초기 창 위치·크기
    gipin --screenshots-dir 폴더   이번 실행의 자동 저장 폴더
    gipin --help                  전체 도움말 (설정 파일 경로 포함)
