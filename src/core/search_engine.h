#ifndef LAUNCHY_CORE_SEARCH_ENGINE_H_
#define LAUNCHY_CORE_SEARCH_ENGINE_H_

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <cstdint>
#include <optional>

#include "core/catalog_item.h"
#include "core/quicklinks.h"
#include "core/runner_commands.h"

namespace launchy {

class SearchEngine {
 public:
  SearchEngine();

  void SetApplications(QList<CatalogItem> apps);
  void SetCatalogFiles(QList<CatalogItem> files);
  void SetRecentFiles(QList<CatalogItem> recent_files);
  void SetBookmarks(QList<CatalogItem> bookmarks);
  void SetClipboardItems(QList<CatalogItem> items);
  void SetClipboardHistoryEnabled(bool enabled);
  void SetQuicklinks(QList<Quicklink> quicklinks);
  void SetRunnerCommands(QList<RunnerCommand> commands);
  void SetFallbackQuicklinkId(QString id);

  void SetUsageStats(QHash<QString, UsageStats> stats);
  void SetQueryChoices(QHash<QString, QString> choices);
  void SetRecentIds(QStringList recent_ids);

  void RecordLaunch(QStringView query, const CatalogItem& item,
                    int64_t now_epoch);
  void RecordDemotion(const QString& item_id);

  QList<SearchResult> Search(QStringView query,
                             const std::optional<CatalogItem>& chained_item,
                             bool show_recent_on_empty,
                             int64_t now_epoch) const;

  qsizetype ApplicationCount() const { return applications_.size(); }
  qsizetype CatalogFileCount() const { return catalog_files_.size(); }
  qsizetype RecentFileCount() const { return recent_files_.size(); }
  qsizetype BookmarkCount() const { return bookmarks_.size(); }
  qsizetype ClipboardCount() const { return clipboard_items_.size(); }

 private:
  QList<SearchResult> SearchClipboard(QStringView filter) const;
  QList<CatalogItem> BuildQuicklinkItems() const;
  QList<CatalogItem> BuildRunnerItems() const;
  QList<CatalogItem> BuildBuiltinCommands() const;
  QList<CatalogItem> BuildSystemCommands() const;
  int ComputeBoost(const QString& item_id, const QString& lower_query,
                   int64_t now_epoch) const;

  QList<CatalogItem> applications_;
  QList<CatalogItem> catalog_files_;
  QList<CatalogItem> recent_files_;
  QList<CatalogItem> bookmarks_;
  QList<CatalogItem> clipboard_items_;
  bool clipboard_history_enabled_ = true;
  QList<Quicklink> quicklinks_;
  QList<CatalogItem> quicklink_items_;
  QList<RunnerCommand> runner_commands_;
  QList<CatalogItem> runner_items_;
  QList<CatalogItem> commands_;
  QList<CatalogItem> system_commands_;
  QString fallback_quicklink_id_ = QStringLiteral("quicklink:google");
  QHash<QString, UsageStats> usage_stats_;
  QHash<QString, QString> query_choices_;
  QStringList recent_ids_;
};

}  // namespace launchy

#endif  // LAUNCHY_CORE_SEARCH_ENGINE_H_
