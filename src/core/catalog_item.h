#ifndef LAUNCHY_CORE_CATALOG_ITEM_H_
#define LAUNCHY_CORE_CATALOG_ITEM_H_

#include <QList>
#include <QString>
#include <QStringList>
#include <cstdint>

namespace launchy {

enum class ItemKind {
  kApplication,
  kFile,
  kDirectory,
  kInstantAnswer,
  kQuicklink,
  kRunner,
  kWebSearch,
  kUrl,
  kBookmark,
  kClipboard,
  kEmoji,
  kCommand,
  kSystemCommand,
};

struct ItemAction {
  QString id;
  QString label;
  QString shortcut_hint;
  bool is_destructive = false;
  QStringList exec_argv = {};
};

struct CatalogItem {
  QString id;
  QString title;
  QString subtitle;
  QString keywords;
  QString target;
  QStringList exec_argv;
  QString working_dir;
  QString icon_name;
  QString copy_text;
  ItemKind kind = ItemKind::kApplication;
  bool supports_tab_chain = false;
  bool requires_confirmation = false;
  QString tab_placeholder;
  QList<ItemAction> actions;
};

struct CatalogDirectory {
  QString path;
  int max_depth = 2;
  QStringList extensions;
  bool include_dirs = true;
  bool dirs_only = false;
};

struct UsageStats {
  int launch_count = 0;
  int64_t last_used_epoch = 0;
  int demotions = 0;
};

struct SearchResult {
  CatalogItem item;
  int score = 0;
  QList<int> match_positions;
  QString section;
};

}  // namespace launchy

#endif  // LAUNCHY_CORE_CATALOG_ITEM_H_
