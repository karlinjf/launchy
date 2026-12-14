#include <gtest/gtest.h>

#include <QDir>
#include <QFile>
#include <QSet>
#include <QTemporaryDir>

#include "platform/linux/linux_platform.h"

namespace launchy {
namespace {

void WriteEmptyFile(const QString& path) {
  QFile f(path);
  ASSERT_TRUE(f.open(QIODevice::WriteOnly));
}

QSet<QString> CollectTitles(const QList<CatalogItem>& items) {
  QSet<QString> titles;
  for (const CatalogItem& item : items) {
    titles.insert(item.title);
  }
  return titles;
}

class CatalogScanTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(root_.isValid());
    const QDir base(root_.path());
    ASSERT_TRUE(base.mkpath(QStringLiteral("alpha/sub_a/deep_a")));
    ASSERT_TRUE(base.mkpath(QStringLiteral("beta")));
    ASSERT_TRUE(base.mkpath(QStringLiteral("node_modules/ignored_sub")));

    WriteEmptyFile(base.filePath(QStringLiteral("top.txt")));
    WriteEmptyFile(base.filePath(QStringLiteral("alpha/inside.txt")));
    WriteEmptyFile(base.filePath(QStringLiteral("alpha/notes.md")));
    WriteEmptyFile(base.filePath(QStringLiteral("alpha/sub_a/nested.txt")));
    WriteEmptyFile(
        base.filePath(QStringLiteral("alpha/sub_a/deep_a/too_deep.txt")));
    WriteEmptyFile(base.filePath(QStringLiteral("node_modules/ignored.txt")));
  }

  QTemporaryDir root_;
};

TEST_F(CatalogScanTest, IndexesDirectoriesOnlyAndIgnoresExtensionsAndFiles) {
  LinuxPlatform platform;
  const CatalogDirectory spec{
      root_.path(),
      /*max_depth=*/1,
      /*extensions=*/{QStringLiteral("txt")},
      /*include_dirs=*/false,
      /*dirs_only=*/true,
  };

  const QList<CatalogItem> items = platform.ScanUserCatalog({spec});
  const QSet<QString> titles = CollectTitles(items);

  EXPECT_EQ(titles, (QSet<QString>{QStringLiteral("alpha"),
                                   QStringLiteral("sub_a"),
                                   QStringLiteral("beta")}));
  for (const CatalogItem& item : items) {
    EXPECT_EQ(item.kind, ItemKind::kDirectory);
  }
}

TEST_F(CatalogScanTest, IndexesFilesOnlyWhenIncludeDirsIsFalse) {
  LinuxPlatform platform;
  const CatalogDirectory spec{
      root_.path(),
      /*max_depth=*/1,
      /*extensions=*/{QStringLiteral("txt")},
      /*include_dirs=*/false,
      /*dirs_only=*/false,
  };

  const QList<CatalogItem> items = platform.ScanUserCatalog({spec});
  const QSet<QString> titles = CollectTitles(items);

  EXPECT_EQ(titles, (QSet<QString>{QStringLiteral("top.txt"),
                                   QStringLiteral("inside.txt")}));
  for (const CatalogItem& item : items) {
    EXPECT_EQ(item.kind, ItemKind::kFile);
    EXPECT_TRUE(item.supports_tab_chain);
    ASSERT_GE(item.actions.size(), 2);
    EXPECT_EQ(item.actions[1].id, "reveal_file");
    EXPECT_EQ(item.actions[1].label, "Open Containing Folder");
  }
}

TEST_F(CatalogScanTest, IndexesFilesAndDirectoriesByDefault) {
  LinuxPlatform platform;
  const CatalogDirectory spec{
      root_.path(),
      /*max_depth=*/1,
      /*extensions=*/{QStringLiteral("txt")},
      /*include_dirs=*/true,
      /*dirs_only=*/false,
  };

  const QList<CatalogItem> items = platform.ScanUserCatalog({spec});
  const QSet<QString> titles = CollectTitles(items);

  EXPECT_EQ(titles, (QSet<QString>{
                        QStringLiteral("alpha"),
                        QStringLiteral("sub_a"),
                        QStringLiteral("beta"),
                        QStringLiteral("top.txt"),
                        QStringLiteral("inside.txt"),
                    }));
}

}  // namespace
}  // namespace launchy
