#include "core/window_position.h"

#include <algorithm>

namespace launchy {

QPoint ComputeLauncherPosition(const QSize& window_size,
                               const QList<QRect>& available_screens,
                               const QRect& cursor_screen,
                               std::optional<int> saved_x,
                               std::optional<int> saved_y,
                               bool always_center_horizontally,
                               bool always_center_vertically) {
  QRect target_screen = cursor_screen;
  if (!target_screen.isValid() && !available_screens.isEmpty()) {
    target_screen = available_screens.first();
  }
  if (!target_screen.isValid()) {
    return QPoint(0, 0);
  }

  bool has_valid_saved = false;
  if (saved_x.has_value() && saved_y.has_value() &&
      !(always_center_horizontally && always_center_vertically)) {
    const QRect saved_rect(*saved_x, *saved_y, window_size.width(),
                           window_size.height());
    const QPoint saved_center = saved_rect.center();

    if (!available_screens.isEmpty()) {
      for (const QRect& scr : available_screens) {
        if (scr.isValid() && scr.contains(saved_center)) {
          target_screen = scr;
          has_valid_saved = true;
          break;
        }
      }
      if (!has_valid_saved) {
        for (const QRect& scr : available_screens) {
          if (scr.isValid() && scr.intersects(saved_rect)) {
            target_screen = scr;
            has_valid_saved = true;
            break;
          }
        }
      }
    } else if (target_screen.contains(saved_center) ||
               target_screen.intersects(saved_rect)) {
      has_valid_saved = true;
    }
  }

  int x = 0;
  if (always_center_horizontally || !has_valid_saved) {
    x = target_screen.x() + (target_screen.width() - window_size.width()) / 2;
  } else {
    x = *saved_x;
  }

  int y = 0;
  if (always_center_vertically) {
    y = target_screen.y() +
        (target_screen.height() - window_size.height()) / 2;
  } else if (has_valid_saved) {
    y = *saved_y;
  } else {
    y = target_screen.y() +
        std::max(40, static_cast<int>(target_screen.height() * 0.20));
  }

  const int min_x = target_screen.x();
  const int max_x = std::max(
      min_x, target_screen.x() + target_screen.width() - window_size.width());
  const int min_y = target_screen.y();
  const int max_y = std::max(
      min_y, target_screen.y() + target_screen.height() - window_size.height());
  return QPoint(std::clamp(x, min_x, max_x), std::clamp(y, min_y, max_y));
}

}  // namespace launchy
