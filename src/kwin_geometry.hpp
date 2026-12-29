#pragma once

#include <QString>

#include <functional>

class QObject;

namespace gipin {

// 이 프로세스 핀 창의 위치·크기를 KWin에 물어 "x,y,w,h" 문자열로 done에 넘긴다.
// KWin이 아니거나 응답이 없으면 빈 문자열이다. owner가 사라지면 done은 호출하지 않는다.
void queryPinGeometry(QObject *owner, std::function<void(const QString &)> done);

}  // namespace gipin
