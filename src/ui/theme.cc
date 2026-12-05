#include "ui/theme.h"

#include <QGuiApplication>
#include <QStyleHints>

namespace launchy {

ThemePalette MakeDarkPalette() {
  return ThemePalette{
      .window_bg = QColor(22, 25, 32, 242),
      .window_border = QColor(255, 255, 255, 36),
      .divider = QColor(255, 255, 255, 28),
      .text_primary = QColor(244, 246, 250),
      .text_secondary = QColor(168, 178, 198, 214),
      .text_placeholder = QColor(148, 163, 184, 155),
      .text_accent = QColor(115, 184, 255),
      .selection_bg = QColor(59, 130, 246, 78),
      .selection_border = QColor(96, 165, 250, 145),
      .hover_bg = QColor(255, 255, 255, 18),
      .badge_bg = QColor(61, 133, 242, 46),
      .badge_border = QColor(89, 166, 255, 115),
      .badge_text = QColor(115, 184, 255),
      .pill_bg = QColor(77, 148, 250, 82),
      .pill_border = QColor(115, 184, 255, 155),
      .pill_text = QColor(242, 247, 255),
      .row_badge_bg = QColor(255, 255, 255, 20),
      .row_badge_text = QColor(168, 178, 198, 214),
      .answer_card_bg = QColor(59, 130, 246, 28),
      .answer_card_border = QColor(96, 165, 250, 75),
      .destructive_text = QColor(248, 113, 113),
      .scrollbar_handle = QColor(160, 170, 190, 90),
      .input_selection_bg = QColor(82, 148, 245, 115),
  };
}

ThemePalette MakeLightPalette() {
  return ThemePalette{
      .window_bg = QColor(248, 250, 252, 246),
      .window_border = QColor(15, 23, 42, 34),
      .divider = QColor(15, 23, 42, 24),
      .text_primary = QColor(20, 24, 33),
      .text_secondary = QColor(88, 98, 116, 230),
      .text_placeholder = QColor(110, 120, 138, 185),
      .text_accent = QColor(37, 99, 235),
      .selection_bg = QColor(59, 130, 246, 36),
      .selection_border = QColor(59, 130, 246, 135),
      .hover_bg = QColor(15, 23, 42, 12),
      .badge_bg = QColor(37, 99, 235, 28),
      .badge_border = QColor(37, 99, 235, 95),
      .badge_text = QColor(37, 99, 235),
      .pill_bg = QColor(59, 130, 246, 38),
      .pill_border = QColor(37, 99, 235, 115),
      .pill_text = QColor(30, 58, 138),
      .row_badge_bg = QColor(15, 23, 42, 16),
      .row_badge_text = QColor(88, 98, 116, 230),
      .answer_card_bg = QColor(59, 130, 246, 18),
      .answer_card_border = QColor(37, 99, 235, 65),
      .destructive_text = QColor(220, 38, 38),
      .scrollbar_handle = QColor(100, 116, 139, 95),
      .input_selection_bg = QColor(59, 130, 246, 70),
  };
}

bool ResolveIsDarkMode(ThemeMode mode,
                       std::optional<bool> portal_dark_override) {
  switch (mode) {
    case ThemeMode::kDark:
      return true;
    case ThemeMode::kLight:
      return false;
    case ThemeMode::kSystem:
      if (portal_dark_override.has_value()) {
        return *portal_dark_override;
      }
      if (const QStyleHints* hints = QGuiApplication::styleHints()) {
        if (hints->colorScheme() == Qt::ColorScheme::Light) {
          return false;
        }
        if (hints->colorScheme() == Qt::ColorScheme::Dark) {
          return true;
        }
      }
      return true;
  }
  return true;
}

}  // namespace launchy
