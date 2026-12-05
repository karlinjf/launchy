#include "core/path_browser.h"

#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

namespace launchy {
namespace {

TEST(PathBrowserTest, DetectsPathQueries) {
  EXPECT_TRUE(IsPathQuery(u"~"));
  EXPECT_TRUE(IsPathQuery(u"~/dev"));
  EXPECT_TRUE(IsPathQuery(u"/usr/bin"));
  EXPECT_FALSE(IsPathQuery(u"firefox"));
  EXPECT_FALSE(IsPathQuery(u"68 f to c"));
}

TEST(PathBrowserTest, BrowsesAndFiltersTemporaryDirectory) {
  QTemporaryDir temp;
  ASSERT_TRUE(temp.isValid());
  ASSERT_TRUE(QDir(temp.path()).mkdir("SubFolder"));
  {
    QFile f1(temp.path() + "/notes.txt");
    ASSERT_TRUE(f1.open(QIODevice::WriteOnly));
  }
  {
    QFile f2(temp.path() + "/.hidden");
    ASSERT_TRUE(f2.open(QIODevice::WriteOnly));
  }

  auto all = BrowsePathQuery(temp.path() + "/");
  ASSERT_EQ(all.size(), 2);
  EXPECT_EQ(all[0].item.title, "SubFolder");
  EXPECT_EQ(all[0].item.kind, ItemKind::kDirectory);
  EXPECT_EQ(all[1].item.title, "notes.txt");
  EXPECT_EQ(all[1].item.kind, ItemKind::kFile);

  auto filtered = BrowsePathQuery(temp.path() + "/not");
  ASSERT_EQ(filtered.size(), 1);
  EXPECT_EQ(filtered[0].item.title, "notes.txt");

  auto dot = BrowsePathQuery(temp.path() + "/.hid");
  ASSERT_EQ(dot.size(), 1);
  EXPECT_EQ(dot[0].item.title, ".hidden");
}

TEST(PathBrowserTest, HandlesNonexistentDirectoryGracefully) {
  auto missing = BrowsePathQuery(u"/nonexistent_launchy_dir_xyz/");
  EXPECT_TRUE(missing.isEmpty());
}

}  // namespace
}  // namespace launchy
