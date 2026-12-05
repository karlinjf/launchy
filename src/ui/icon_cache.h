#ifndef LAUNCHY_UI_ICON_CACHE_H_
#define LAUNCHY_UI_ICON_CACHE_H_

#include <QHash>
#include <QPixmap>
#include <QString>

namespace launchy {

class IconCache {
 public:
  QPixmap GetPixmap(const QString& icon_name, const QString& fallback_title,
                    int size_px);
  void Clear();

 private:
  QPixmap RenderIcon(const QString& name, const QString& fallback_title,
                     int size_px) const;

  QHash<QString, QPixmap> cache_;
};

}  // namespace launchy

#endif  // LAUNCHY_UI_ICON_CACHE_H_
