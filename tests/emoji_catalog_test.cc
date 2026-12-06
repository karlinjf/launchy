#include "core/emoji_catalog.h"

#include <gtest/gtest.h>

namespace launchy {
namespace {

TEST(EmojiCatalogTest, DetectsPrefixQueriesWithoutFalsePositives) {
  QString filter;
  EXPECT_TRUE(IsEmojiQuery(u":", &filter));
  EXPECT_TRUE(filter.isEmpty());

  EXPECT_TRUE(IsEmojiQuery(u":fire", &filter));
  EXPECT_EQ(filter, "fire");

  EXPECT_TRUE(IsEmojiQuery(u"emoji check", &filter));
  EXPECT_EQ(filter, "check");

  EXPECT_TRUE(IsEmojiQuery(u"sym arrow", &filter));
  EXPECT_EQ(filter, "arrow");

  // Words starting with "em" / "sym" without space must not trigger.
  EXPECT_FALSE(IsEmojiQuery(u"emacs", &filter));
  EXPECT_FALSE(IsEmojiQuery(u"systemd", &filter));
  EXPECT_FALSE(IsEmojiQuery(u"firefox", &filter));
}

TEST(EmojiCatalogTest, FindsEmojisAndSymbols) {
  auto fire = SearchEmojiCatalog(u":fire", 10);
  ASSERT_FALSE(fire.isEmpty());
  EXPECT_EQ(fire[0].item.kind, ItemKind::kEmoji);
  EXPECT_EQ(fire[0].item.copy_text, "🔥");

  auto shrug = SearchEmojiCatalog(u":shrug", 10);
  ASSERT_FALSE(shrug.isEmpty());

  auto arrow = SearchEmojiCatalog(u"sym ->", 10);
  ASSERT_FALSE(arrow.isEmpty());
  EXPECT_EQ(arrow[0].item.copy_text, "→");

  auto popular = SearchEmojiCatalog(u":", 5);
  EXPECT_EQ(popular.size(), 5);

  // Late matches with negative fuzzy scores must not be dropped.
  auto late_q = SearchEmojiCatalog(u":q", 20);
  bool has_negative = false;
  for (const auto& r : late_q) {
    if (r.score < 0) {
      has_negative = true;
      break;
    }
  }
  EXPECT_TRUE(has_negative);
}

}  // namespace
}  // namespace launchy
