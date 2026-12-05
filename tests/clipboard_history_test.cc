#include "core/clipboard_history.h"

#include <gtest/gtest.h>

namespace launchy {
namespace {

TEST(ClipboardHistoryTest, RecordsDeduplicatesAndEnforcesLimit) {
  ClipboardHistory hist(10);
  EXPECT_FALSE(hist.Record(u"", 1000));
  EXPECT_FALSE(hist.Record(u"   \t\n ", 1000));
  EXPECT_FALSE(hist.Record(QString(70000, u'a'), 1000));

  EXPECT_TRUE(hist.Record(u"first snippet", 1000));
  EXPECT_TRUE(hist.Record(u"second snippet", 1010));
  EXPECT_EQ(hist.Size(), 2);
  EXPECT_EQ(hist.entries()[0].text, "second snippet");

  // Re-copying an earlier item moves it to the top instead of duplicating.
  EXPECT_TRUE(hist.Record(u"first snippet", 1020));
  EXPECT_EQ(hist.Size(), 2);
  EXPECT_EQ(hist.entries()[0].text, "first snippet");
  EXPECT_EQ(hist.entries()[0].copied_epoch, 1020);

  for (int i = 0; i < 15; ++i) {
    EXPECT_TRUE(hist.Record(QString("item %1").arg(i), 2000 + i));
  }
  EXPECT_EQ(hist.Size(), 10);
}

TEST(ClipboardHistoryTest, RemovesClearsAndFormatsCatalogItems) {
  ClipboardHistory hist(10);
  hist.Record(u"line1\nline2\n  line3", 1000);
  const QList<CatalogItem> items = hist.ToCatalogItems(1065);
  ASSERT_EQ(items.size(), 1);
  EXPECT_EQ(items[0].kind, ItemKind::kClipboard);
  EXPECT_EQ(items[0].title, "line1 line2 line3");
  EXPECT_TRUE(items[0].subtitle.contains("1m ago"));
  EXPECT_TRUE(items[0].subtitle.contains("3 lines"));
  EXPECT_EQ(items[0].copy_text, "line1\nline2\n  line3");

  EXPECT_TRUE(hist.RemoveById(items[0].id));
  EXPECT_EQ(hist.Size(), 0);
  EXPECT_FALSE(hist.RemoveById("clip:999"));

  hist.Record(u"temp", 1100);
  hist.Clear();
  EXPECT_EQ(hist.Size(), 0);
}

}  // namespace
}  // namespace launchy
