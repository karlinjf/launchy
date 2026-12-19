#ifndef LAUNCHY_UI_PREVIEW_PANE_H_
#define LAUNCHY_UI_PREVIEW_PANE_H_

#include <QLabel>
#include <QTimer>
#include <QWidget>
#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>

#include "core/catalog_item.h"
#include "ui/theme.h"

namespace launchy {

class IconCache;

class PreviewPane : public QWidget {
  Q_OBJECT

 public:
  explicit PreviewPane(IconCache* icon_cache, QWidget* parent = nullptr);
  ~PreviewPane() override;

  void SetPalette(const ThemePalette& palette);
  void SetResult(const SearchResult* result);
  void RefreshIcon();

 protected:
  void paintEvent(QPaintEvent* ev) override;

 private:
  void StartAsyncFilePreview();
  void UpdateFileMetaLabel(const QString& type_comment, const QString& size_str,
                           const QString& modified_str, const QString& path);

  IconCache* icon_cache_;
  ThemePalette palette_;

  QLabel* hero_visual_ = nullptr;
  QLabel* text_snippet_ = nullptr;
  QLabel* title_label_ = nullptr;
  QLabel* subtitle_label_ = nullptr;
  QLabel* warning_label_ = nullptr;
  QLabel* meta_label_ = nullptr;

  std::optional<SearchResult> current_result_;
  bool showing_rich_preview_ = false;
  uint64_t preview_gen_ = 0;
  QTimer debounce_timer_;
  QString pending_target_;
  bool pending_is_dir_ = false;
  QString pending_type_;
  std::shared_ptr<std::atomic<bool>> alive_ =
      std::make_shared<std::atomic<bool>>(true);
};

}  // namespace launchy

#endif  // LAUNCHY_UI_PREVIEW_PANE_H_
