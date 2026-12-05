#ifndef LAUNCHY_UI_THEME_H_
#define LAUNCHY_UI_THEME_H_

#include <QColor>
#include <optional>

#include "app/config_store.h"

namespace launchy {

struct ThemePalette {
  QColor window_bg;
  QColor window_border;
  QColor divider;

  QColor text_primary;
  QColor text_secondary;
  QColor text_placeholder;
  QColor text_accent;

  QColor selection_bg;
  QColor selection_border;
  QColor hover_bg;

  QColor badge_bg;
  QColor badge_border;
  QColor badge_text;

  QColor pill_bg;
  QColor pill_border;
  QColor pill_text;

  QColor row_badge_bg;
  QColor row_badge_text;

  QColor answer_card_bg;
  QColor answer_card_border;

  QColor destructive_text;
  QColor scrollbar_handle;
  QColor input_selection_bg;
};

ThemePalette MakeDarkPalette();
ThemePalette MakeLightPalette();

bool ResolveIsDarkMode(ThemeMode mode,
                       std::optional<bool> portal_dark_override = std::nullopt);

}  // namespace launchy

#endif  // LAUNCHY_UI_THEME_H_
