#ifndef LAUNCHY_UI_RESULT_DELEGATE_H_
#define LAUNCHY_UI_RESULT_DELEGATE_H_

#include <QStyledItemDelegate>

#include "ui/theme.h"

namespace launchy {

class IconCache;

class ResultDelegate : public QStyledItemDelegate {
  Q_OBJECT

 public:
  explicit ResultDelegate(IconCache* icon_cache, QObject* parent = nullptr);

  void SetPalette(const ThemePalette& palette) { palette_ = palette; }
  void SetShowPaths(bool show) { show_paths_ = show; }

  QSize sizeHint(const QStyleOptionViewItem& option,
                 const QModelIndex& index) const override;
  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override;

 private:
  IconCache* icon_cache_;
  ThemePalette palette_;
  bool show_paths_ = true;
};

}  // namespace launchy

#endif  // LAUNCHY_UI_RESULT_DELEGATE_H_
