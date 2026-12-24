#ifndef LAUNCHY_UI_ICON_CACHE_H_
#define LAUNCHY_UI_ICON_CACHE_H_

#include <QHash>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QString>
#include <QThreadPool>
#include <QTimer>
#include <atomic>
#include <memory>

namespace launchy {

class IconCache : public QObject {
  Q_OBJECT

 public:
  explicit IconCache(QObject* parent = nullptr);
  ~IconCache() override;

  QPixmap GetPixmap(const QString& icon_name, const QString& fallback_title,
                    int size_px);
  void Clear();
  void TrimForIdle();

 signals:
  void IconLoaded();

 private:
  QPixmap RenderIcon(const QString& name, const QString& fallback_title,
                     int size_px) const;
  void EnqueueAsyncLoad(const QString& icon_name);

  QHash<QString, QPixmap> base_cache_;
  QHash<QString, QPixmap> scaled_cache_;
  QSet<QString> in_flight_;
  QThreadPool icon_pool_;
  QTimer emit_timer_;
  std::shared_ptr<std::atomic<bool>> alive_ =
      std::make_shared<std::atomic<bool>>(true);
};

}  // namespace launchy

#endif  // LAUNCHY_UI_ICON_CACHE_H_
