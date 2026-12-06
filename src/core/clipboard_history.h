#ifndef LAUNCHY_CORE_CLIPBOARD_HISTORY_H_
#define LAUNCHY_CORE_CLIPBOARD_HISTORY_H_

#include <QList>
#include <QString>
#include <QStringView>
#include <cstdint>

#include "core/catalog_item.h"

namespace launchy {

struct ClipboardEntry {
  QString id;
  QString text;
  int64_t copied_epoch = 0;
};

class ClipboardHistory {
 public:
  explicit ClipboardHistory(int max_entries = 50);
  ~ClipboardHistory();

  bool Record(QStringView text, int64_t now_epoch);
  bool RemoveById(const QString& item_id);
  void Clear();
  void SetMaxEntries(int max_entries);

  int max_entries() const { return max_entries_; }
  qsizetype Size() const { return entries_.size(); }
  const QList<ClipboardEntry>& entries() const { return entries_; }

  QList<CatalogItem> ToCatalogItems(int64_t now_epoch) const;

 private:
  int max_entries_;
  uint64_t next_seq_ = 1;
  QList<ClipboardEntry> entries_;
};

}  // namespace launchy

#endif  // LAUNCHY_CORE_CLIPBOARD_HISTORY_H_
