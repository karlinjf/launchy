#ifndef LAUNCHY_CORE_WINDOW_POSITION_H_
#define LAUNCHY_CORE_WINDOW_POSITION_H_

#include <QList>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <optional>

namespace launchy {

QPoint ComputeLauncherPosition(
    const QSize& window_size,
    const QList<QRect>& available_screens,
    const QRect& cursor_screen,
    std::optional<int> saved_x,
    std::optional<int> saved_y,
    bool always_center_horizontally,
    bool always_center_vertically);

}  // namespace launchy

#endif  // LAUNCHY_CORE_WINDOW_POSITION_H_
