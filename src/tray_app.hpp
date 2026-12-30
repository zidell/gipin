#pragma once

class QApplication;

namespace gipin {

// 트레이·메뉴바 상주 모드. 핀과 크롭 화면은 캡처마다 별도 프로세스(--capture)로 띄운다.
int runTray(QApplication &app);
// 설정 창만 띄운다. 저장한 값은 실행 중인 트레이가 파일 변화를 보고 반영한다.
int runSettings(QApplication &app);

}  // namespace gipin
