#ifndef LAUNCHY_PLATFORM_LINUX_LINUX_PLATFORM_H_
#define LAUNCHY_PLATFORM_LINUX_LINUX_PLATFORM_H_

#include <QList>
#include <QString>
#include <QStringList>
#include <QStringView>

#include "platform/platform.h"

namespace launchy {

class LinuxPlatform final : public Platform {
 public:
  LinuxPlatform();

  QList<CatalogItem> ScanApplications() const override;
  QList<CatalogItem> ScanUserCatalog(const QList<CatalogDirectory>& dirs,
                                     int max_items = 4000) const override;
  QList<CatalogItem> ScanRecentFiles(int max_items = 80) const override;
  QList<CatalogItem> ScanBookmarks() const override;

  QStringList GetApplicationWatchDirectories() const override;
  QString RecentFilesWatchPath() const override;
  QStringList GetBookmarkWatchPaths() const override;

  bool LaunchItem(const CatalogItem& item,
                  QStringView action_id) const override;
  bool OpenUrl(QStringView url) const override;
  bool RevealInFileManager(QStringView path) const override;
  bool OpenInTerminal(QStringView dir_path) const override;
  bool MoveToTrash(QStringView path) const override;
  bool ExecuteSystemCommand(QStringView command_id) const override;
  void CopyToClipboard(QStringView text) const override;
  bool IsAutostartEnabled() const override;
  bool SetAutostartEnabled(bool enabled) const override;

 private:
  QString current_desktop_;
};

}  // namespace launchy

#endif  // LAUNCHY_PLATFORM_LINUX_LINUX_PLATFORM_H_
