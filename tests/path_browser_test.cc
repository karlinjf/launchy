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
  EXPECT_TRUE(IsPathQuery(u"~\\dev"));
  EXPECT_TRUE(IsPathQuery(u"/usr/bin"));
  EXPECT_TRUE(IsPathQuery(u"C:/Users"));
  EXPECT_TRUE(IsPathQuery(u"C:\\Users"));
  EXPECT_FALSE(IsPathQuery(u"//server/share"));
  EXPECT_FALSE(IsPathQuery(u"\\\\server\\share"));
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
  EXPECT_TRUE(all[0].item.id.startsWith("file:"));
  EXPECT_EQ(all[1].item.title, "notes.txt");
  EXPECT_EQ(all[1].item.kind, ItemKind::kFile);
  EXPECT_EQ(all[1].item.id, "file:" + all[1].item.target);
  EXPECT_TRUE(all[1].item.supports_tab_chain);
  ASSERT_GE(all[1].item.actions.size(), 2);
  EXPECT_EQ(all[1].item.actions[1].id, "reveal_file");
  EXPECT_EQ(all[1].item.actions[1].label, "Open Containing Folder");

  auto filtered = BrowsePathQuery(temp.path() + "/not");
  ASSERT_EQ(filtered.size(), 1);
  EXPECT_EQ(filtered[0].item.title, "notes.txt");

  auto dot = BrowsePathQuery(temp.path() + "/.hid");
  ASSERT_EQ(dot.size(), 1);
  EXPECT_EQ(dot[0].item.title, ".hidden");

  EXPECT_TRUE(BrowsePathQuery(temp.path() + "/", 0).isEmpty());
  EXPECT_TRUE(BrowsePathQuery(temp.path() + "/", -1).isEmpty());
  EXPECT_TRUE(BrowsePathQuery(u"//server/share").isEmpty());
  EXPECT_TRUE(BrowsePathQuery(u"\\\\server\\share").isEmpty());
}

TEST(PathBrowserTest, ExpandsBareTildeToHomeDirectoryContents) {
  const QString home = QDir::cleanPath(QDir::homePath());
  const auto home_entries = BrowsePathQuery(u"~", 5);
  for (const auto& res : home_entries) {
    EXPECT_TRUE(res.item.target.startsWith(home))
        << res.item.target.toStdString();
  }
}

TEST(PathBrowserTest, HandlesNonexistentDirectoryGracefully) {
  auto missing = BrowsePathQuery(u"/nonexistent_launchy_dir_xyz/");
  EXPECT_TRUE(missing.isEmpty());
}

}  // namespace
}  // namespace launchy
