#ifndef LAUNCHY_UI_PREVIEW_PANE_H_
#define LAUNCHY_UI_PREVIEW_PANE_H_

#include <QLabel>
#include <QWidget>

#include "core/catalog_item.h"
#include "ui/theme.h"

namespace launchy {

class IconCache;

class PreviewPane : public QWidget {
  Q_OBJECT

 public:
  explicit PreviewPane(IconCache* icon_cache, QWidget* parent = nullptr);

  void SetPalette(const ThemePalette& palette);
  void SetResult(const SearchResult* result);

 protected:
  void paintEvent(QPaintEvent* ev) override;

 private:
  IconCache* icon_cache_;
  ThemePalette palette_;

  QLabel* hero_visual_ = nullptr;
  QLabel* text_snippet_ = nullptr;
  QLabel* title_label_ = nullptr;
  QLabel* subtitle_label_ = nullptr;
  QLabel* warning_label_ = nullptr;
  QLabel* meta_label_ = nullptr;
};

}  // namespace launchy

#endif  // LAUNCHY_UI_PREVIEW_PANE_H_
