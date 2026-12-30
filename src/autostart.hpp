#pragma once

#include <QString>

namespace gipin {

// 로그인 시 트레이 실행. 사용자가 켠 경우에만 등록한다.
bool autostartEnabled();
bool setAutostartEnabled(bool enabled, QString *error = nullptr);
// 예전 macOS 상주 리스너(--hotkey) 등록을 트레이 등록으로 바꾼다. 다른 OS에서는 아무것도 하지 않는다.
void migrateAutostart();

}  // namespace gipin
