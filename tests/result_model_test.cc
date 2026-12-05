#include "ui/result_model.h"

#include <gtest/gtest.h>

namespace launchy {
namespace {

SearchResult MakeResult(QString id, QString title, QString section,
                        ItemKind kind = ItemKind::kApplication) {
  CatalogItem item;
  item.id = std::move(id);
  item.title = std::move(title);
  item.kind = kind;
  item.actions = {
      {"launch", "Open", "Enter", false},
      {"copy_path", "Copy", "Ctrl+C", false},
  };
  return SearchResult{std::move(item), 100, {}, std::move(section)};
}

TEST(ResultModelTest, WrapsPrevAndNextSkippingSectionHeaders) {
  ResultModel model;
  model.SetSearchResults({
      MakeResult("1", "Alpha", "Section A"),
      MakeResult("2", "Beta", "Section A"),
      MakeResult("3", "Gamma", "Section B"),
  });

  // Rows: 0=HeaderA, 1=Alpha, 2=Beta, 3=HeaderB, 4=Gamma.
  ASSERT_EQ(model.rowCount(), 5);
  EXPECT_EQ(model.FirstSelectableRow(), 1);
  EXPECT_EQ(model.PrevSelectableRow(-1), 4);
  EXPECT_EQ(model.PrevSelectableRow(1), 4);
  EXPECT_EQ(model.PrevSelectableRow(4), 2);
  EXPECT_EQ(model.NextSelectableRow(2), 4);
  EXPECT_EQ(model.NextSelectableRow(4), 1);

  EXPECT_FALSE(
      model.data(model.index(0, 0), ResultModel::kItemKindRole).isValid());
  EXPECT_TRUE(
      model.data(model.index(1, 0), ResultModel::kItemKindRole).isValid());
}

TEST(ResultModelTest, ActionModeClearsItemKindRoleOnActionRows) {
  ResultModel model;
  auto res = MakeResult("1", "Alpha", "Top Hit");
  model.SetActions(res.item);

  ASSERT_EQ(model.rowCount(), 3);
  EXPECT_TRUE(model.IsActionMode());
  EXPECT_FALSE(
      model.data(model.index(0, 0), ResultModel::kItemKindRole).isValid());
  EXPECT_FALSE(
      model.data(model.index(1, 0), ResultModel::kItemKindRole).isValid());
  EXPECT_EQ(model.PrevSelectableRow(-1), 2);
}

}  // namespace
}  // namespace launchy
