#ifndef LAUNCHY_PLATFORM_PLATFORM_H_
#define LAUNCHY_PLATFORM_PLATFORM_H_

#include <QList>
#include <QString>
#include <QStringList>
#include <QStringView>

#include "core/catalog_item.h"

namespace launchy {

class Platform {
 public:
  Platform() = default;
  virtual ~Platform() = default;

  Platform(const Platform&) = delete;
  Platform& operator=(const Platform&) = delete;
  Platform(Platform&&) = delete;
  Platform& operator=(Platform&&) = delete;

  virtual QList<CatalogItem> ScanApplications() const = 0;
  virtual QList<CatalogItem> ScanUserCatalog(
      const QList<CatalogDirectory>& dirs, int max_items = 4000) const = 0;
  virtual QList<CatalogItem> ScanRecentFiles(int max_items = 80) const = 0;
  virtual QList<CatalogItem> ScanBookmarks() const = 0;

  virtual QStringList GetApplicationWatchDirectories() const = 0;
  virtual QString RecentFilesWatchPath() const = 0;
  virtual QStringList GetBookmarkWatchPaths() const = 0;

  virtual bool LaunchItem(const CatalogItem& item,
                          QStringView action_id) const = 0;
  virtual bool OpenUrl(QStringView url) const = 0;
  virtual bool RevealInFileManager(QStringView path) const = 0;
  virtual bool OpenInTerminal(QStringView dir_path) const = 0;
  virtual bool MoveToTrash(QStringView path) const = 0;
  virtual bool ExecuteSystemCommand(QStringView command_id) const = 0;
  virtual void CopyToClipboard(QStringView text) const = 0;
  virtual bool IsAutostartEnabled() const = 0;
  virtual bool SetAutostartEnabled(bool enabled) const = 0;
};

}  // namespace launchy

#endif  // LAUNCHY_PLATFORM_PLATFORM_H_
