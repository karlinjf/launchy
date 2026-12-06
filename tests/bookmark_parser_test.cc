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

TEST(BookmarkParserTest, EnforcesUrlTitleAndDepthLimits) {
  const QString long_url =
      QStringLiteral("https://example.com/") + QString(2050, u'a');
  const QString long_title(600, u'T');
  const QByteArray json =
      QStringLiteral(R"JSON({
        "roots": {
          "bookmark_bar": {
            "type": "folder",
            "name": "Bar",
            "children": [
              {"type": "url", "name": "TooLong", "url": "%1"},
              {"type": "url", "name": "%2", "url": "https://ok.example.com/"}
            ]
          }
        }
      })JSON")
          .arg(long_url, long_title)
          .toUtf8();

  auto items = ParseChromiumBookmarksJson(json, u"Default");
  ASSERT_EQ(items.size(), 1);
  EXPECT_EQ(items[0].target, "https://ok.example.com/");
  EXPECT_EQ(items[0].title.size(), 512);

  // Depth > 32 is ignored.
  QString nested = R"JSON({"type":"url","name":"Deep","url":"https://deep.example.com/"})JSON";
  for (int i = 0; i < 35; ++i) {
    nested = QStringLiteral(R"JSON({"type":"folder","name":"F","children":[%1]})JSON")
                 .arg(nested);
  }
  const QByteArray deep_json =
      QStringLiteral(R"JSON({"roots":{"bookmark_bar":%1}})JSON")
          .arg(nested)
          .toUtf8();
  EXPECT_TRUE(ParseChromiumBookmarksJson(deep_json, u"Default").isEmpty());
}

}  // namespace
}  // namespace launchy
