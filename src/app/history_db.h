#ifndef LAUNCHY_APP_HISTORY_DB_H_
#define LAUNCHY_APP_HISTORY_DB_H_

#include <QHash>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <cstdint>

#include "core/catalog_item.h"

namespace launchy {

class HistoryDb {
 public:
  HistoryDb();
  ~HistoryDb();

  HistoryDb(const HistoryDb&) = delete;
  HistoryDb& operator=(const HistoryDb&) = delete;
  HistoryDb(HistoryDb&&) = delete;
  HistoryDb& operator=(HistoryDb&&) = delete;

  bool Open();
  void Close();
  void TrimMemory();

  QHash<QString, UsageStats> LoadUsageStats() const;
  QHash<QString, QString> LoadQueryChoices() const;
  QStringList LoadRecentItemIds(int limit = 20) const;

  void RecordLaunch(QStringView query, const QString& item_id,
                    int64_t now_epoch);
  void RecordDemotion(const QString& item_id);

 private:
  QString connection_name_;
  bool is_open_ = false;
};

}  // namespace launchy

#endif  // LAUNCHY_APP_HISTORY_DB_H_
