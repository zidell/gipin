#pragma once

#include <QRect>
#include <QWidget>

#include <optional>

namespace gipin {

void configureMacOverlayWindow(QWidget *widget);
void configureMacFloatingWindow(QWidget *widget);
std::optional<QRect> queryMacActiveWindowRect();

}  // namespace gipin
