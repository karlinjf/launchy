#include "core/bookmark_parser.h"

#include <gtest/gtest.h>

namespace launchy {
namespace {

TEST(BookmarkParserTest, ParsesNestedChromiumBookmarksAndDeduplicates) {
  const QByteArray json = R"JSON({
    "roots": {
      "bookmark_bar": {
        "type": "folder",
        "name": "Bookmarks Bar",
        "children": [
          {
            "type": "folder",
            "name": "Dev",
            "children": [
              {
                "type": "url",
                "name": "Chromium Code Search",
                "url": "https://source.chromium.org/"
              },
              {
                "type": "url",
                "name": "Bookmarklet",
                "url": "javascript:alert(1)"
              }
            ]
}
        ]
        }
        , "other" : {
          "type" : "folder", "name" : "Other Bookmarks", "children" : [ {
            "type" : "url",
            "name" : "Duplicate CS",
            "url" : "https://source.chromium.org/"
          } ]
        }
        }
        })JSON";

  auto items = ParseChromiumBookmarksJson(json, u"Default");
  ASSERT_EQ(items.size(), 1);
  EXPECT_EQ(items[0].kind, ItemKind::kBookmark);
  EXPECT_EQ(items[0].title, "Chromium Code Search");
  EXPECT_EQ(items[0].target, "https://source.chromium.org/");
  EXPECT_TRUE(items[0].subtitle.contains("Bookmarks Bar / Dev"));
}

TEST(BookmarkParserTest, HandlesInvalidJsonAndIncludesProfileInSubtitle) {
  EXPECT_TRUE(ParseChromiumBookmarksJson("{not json", u"Default").isEmpty());

  const QByteArray json = R"JSON({
    "roots": {
      "bookmark_bar": {
        "type": "folder",
        "name": "Bar",
        "children": [
          {"type": "url", "name": "Data", "url": "data:text/plain,hi"},
          {"type": "url", "name": "Site", "url": "http://example.com"}
        ]
      }
    }
  })JSON";
  auto items = ParseChromiumBookmarksJson(json, u"Profile 1");
  ASSERT_EQ(items.size(), 1);
  EXPECT_TRUE(items[0].subtitle.contains("Profile 1"));
  EXPECT_EQ(items[0].target, "http://example.com");
}

}  // namespace
}  // namespace launchy
