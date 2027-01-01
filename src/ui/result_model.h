#ifndef LAUNCHY_UI_RESULT_MODEL_H_
#define LAUNCHY_UI_RESULT_MODEL_H_

#include <QAbstractListModel>
#include <QList>
#include <QString>
#include <optional>

#include "core/catalog_item.h"

namespace launchy {

class ResultModel : public QAbstractListModel {
  Q_OBJECT

 public:
  enum class RowKind {
    kSectionHeader,
    kResult,
    kAction,
  };

  enum Role {
    kRowKindRole = Qt::UserRole + 1,
    kSectionTitleRole,
    kTitleRole,
    kSubtitleRole,
    kIconNameRole,
    kBadgeTextRole,
    kMatchPositionsRole,
    kItemKindRole,
    kShortcutHintRole,
    kIsDestructiveRole,
  };

  struct RowEntry {
    RowKind kind = RowKind::kResult;
    QString section_title;
    SearchResult result;
    ItemAction action;
  };

  explicit ResultModel(QObject* parent = nullptr);

  void SetSearchResults(QList<SearchResult> results);
  void SetActions(const CatalogItem& target_item);
  void Clear();

  bool IsActionMode() const { return action_mode_; }
  const std::optional<CatalogItem>& ActionTargetItem() const {
    return action_target_;
  }

  int rowCount(const QModelIndex& parent = QModelIndex()) const override;
  QVariant data(const QModelIndex& index,
                int role = Qt::DisplayRole) const override;
  Qt::ItemFlags flags(const QModelIndex& index) const override;

  bool IsSelectable(int row) const;
  int FirstSelectableRow() const;
  int NextSelectableRow(int current_row) const;
  int PrevSelectableRow(int current_row) const;

  const SearchResult* ResultAt(int row) const;
  const ItemAction* ActionAt(int row) const;

  int TotalContentHeight() const;
  void SetCompactRows(bool compact) { compact_rows_ = compact; }

 private:
  QList<RowEntry> rows_;
  bool action_mode_ = false;
  bool compact_rows_ = false;
  std::optional<CatalogItem> action_target_;
};

}  // namespace launchy

#endif  // LAUNCHY_UI_RESULT_MODEL_H_
