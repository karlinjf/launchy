#include "ui/result_model.h"

namespace launchy {
namespace {

QString BadgeForKind(ItemKind kind) {
  switch (kind) {
    case ItemKind::kApplication:
      return QStringLiteral("App");
    case ItemKind::kFile:
      return QStringLiteral("File");
    case ItemKind::kDirectory:
      return QStringLiteral("Folder");
    case ItemKind::kInstantAnswer:
      return QStringLiteral("Enter to copy");
    case ItemKind::kQuicklink:
      return QStringLiteral("Tab ▸");
    case ItemKind::kRunner:
      return QStringLiteral("Runner");
    case ItemKind::kWebSearch:
      return QStringLiteral("Web");
    case ItemKind::kUrl:
      return QStringLiteral("URL");
    case ItemKind::kBookmark:
      return QStringLiteral("Bookmark");
    case ItemKind::kClipboard:
      return QStringLiteral("Clip");
    case ItemKind::kEmoji:
      return QStringLiteral("Emoji");
    case ItemKind::kCommand:
      return QStringLiteral("Command");
    case ItemKind::kSystemCommand:
      return QStringLiteral("System");
  }
  return {};
}

}  // namespace

ResultModel::ResultModel(QObject* parent) : QAbstractListModel(parent) {}

void ResultModel::SetSearchResults(QList<SearchResult> results) {
  beginResetModel();
  action_mode_ = false;
  action_target_.reset();
  rows_.clear();

  QString current_section;
  for (auto& res : results) {
    if (!res.section.isEmpty() && res.section != current_section) {
      current_section = res.section;
      RowEntry header;
      header.kind = RowKind::kSectionHeader;
      header.section_title = current_section;
      rows_.append(std::move(header));
    }
    RowEntry entry;
    entry.kind = RowKind::kResult;
    entry.result = std::move(res);
    rows_.append(std::move(entry));
  }
  endResetModel();
}

void ResultModel::SetActions(const CatalogItem& target_item) {
  beginResetModel();
  action_mode_ = true;
  action_target_ = target_item;
  rows_.clear();

  RowEntry header;
  header.kind = RowKind::kSectionHeader;
  header.section_title = "Actions for " + target_item.title;
  rows_.append(std::move(header));

  QList<ItemAction> actions = target_item.actions;
  if (actions.isEmpty()) {
    actions.append({"launch", "Open", "Enter", false});
  }
  for (auto& act : actions) {
    RowEntry entry;
    entry.kind = RowKind::kAction;
    entry.action = std::move(act);
    rows_.append(std::move(entry));
  }
  endResetModel();
}

void ResultModel::Clear() {
  beginResetModel();
  action_mode_ = false;
  action_target_.reset();
  rows_.clear();
  endResetModel();
}

int ResultModel::rowCount(const QModelIndex& parent) const {
  if (parent.isValid()) return 0;
  return static_cast<int>(rows_.size());
}

QVariant ResultModel::data(const QModelIndex& index, int role) const {
  if (!index.isValid() || index.row() < 0 ||
      index.row() >= static_cast<int>(rows_.size())) {
    return {};
  }
  const RowEntry& row = rows_[index.row()];

  switch (role) {
    case kRowKindRole:
      return static_cast<int>(row.kind);
    case kSectionTitleRole:
      return row.section_title;
    case kTitleRole:
    case Qt::DisplayRole:
      if (row.kind == RowKind::kAction) {
        return row.action.label;
      }
      if (row.kind == RowKind::kSectionHeader) {
        return row.section_title;
      }
      return row.result.item.title;
    case kSubtitleRole:
      return row.kind == RowKind::kResult ? row.result.item.subtitle
                                          : QString();
    case kIconNameRole:
      return row.kind == RowKind::kResult ? row.result.item.icon_name
                                          : QString();
    case kBadgeTextRole:
      return row.kind == RowKind::kResult ? BadgeForKind(row.result.item.kind)
                                          : QString();
    case kMatchPositionsRole:
      return row.kind == RowKind::kResult
                 ? QVariant::fromValue(row.result.match_positions)
                 : QVariant();
    case kItemKindRole:
      return row.kind == RowKind::kResult
                 ? static_cast<int>(row.result.item.kind)
                 : QVariant();
    case kShortcutHintRole:
      return row.kind == RowKind::kAction ? row.action.shortcut_hint
                                          : QString();
    case kIsDestructiveRole:
      return row.kind == RowKind::kAction ? row.action.is_destructive : false;
    default:
      return {};
  }
}

Qt::ItemFlags ResultModel::flags(const QModelIndex& index) const {
  if (!index.isValid() || !IsSelectable(index.row())) {
    return Qt::NoItemFlags;
  }
  return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

bool ResultModel::IsSelectable(int row) const {
  if (row < 0 || row >= static_cast<int>(rows_.size())) {
    return false;
  }
  return rows_[row].kind != RowKind::kSectionHeader;
}

int ResultModel::FirstSelectableRow() const {
  for (int i = 0; i < static_cast<int>(rows_.size()); ++i) {
    if (IsSelectable(i)) return i;
  }
  return -1;
}

int ResultModel::NextSelectableRow(int current_row) const {
  const int n = static_cast<int>(rows_.size());
  if (n == 0) return -1;
  for (int step = 1; step <= n; ++step) {
    int candidate = (current_row + step) % n;
    if (candidate < 0) candidate += n;
    if (IsSelectable(candidate)) return candidate;
  }
  return -1;
}

int ResultModel::PrevSelectableRow(int current_row) const {
  const int n = static_cast<int>(rows_.size());
  if (n == 0) return -1;
  if (current_row < 0 || current_row >= n) {
    current_row = 0;
  }
  for (int step = 1; step <= n; ++step) {
    int candidate = (current_row - step + n) % n;
    if (IsSelectable(candidate)) return candidate;
  }
  return -1;
}

const SearchResult* ResultModel::ResultAt(int row) const {
  if (row < 0 || row >= static_cast<int>(rows_.size())) return nullptr;
  const RowEntry& entry = rows_[row];
  if (entry.kind != RowKind::kResult) return nullptr;
  return &entry.result;
}

const ItemAction* ResultModel::ActionAt(int row) const {
  if (row < 0 || row >= static_cast<int>(rows_.size())) return nullptr;
  const RowEntry& entry = rows_[row];
  if (entry.kind != RowKind::kAction) return nullptr;
  return &entry.action;
}

int ResultModel::TotalContentHeight() const {
  int total = 0;
  for (const auto& r : rows_) {
    if (r.kind == RowKind::kSectionHeader) {
      total += 24;
    } else if (r.kind == RowKind::kAction) {
      total += 42;
    } else if (r.result.item.kind == ItemKind::kInstantAnswer) {
      total += 60;
    } else {
      total += compact_rows_ ? 40 : 50;
    }
  }
  return total;
}

}  // namespace launchy
