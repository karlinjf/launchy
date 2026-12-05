#include "platform/linux/recent_files_parser.h"

#include <gtest/gtest.h>

namespace launchy {
namespace {

TEST(RecentFilesParserTest, ParsesAndSortsNewestFirstAndFiltersMissing) {
  const QString xml = QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8"?>
<xbel version="1.0">
  <bookmark href="file:///home/user/older.txt" visited="2026-12-01T10:00:00Z"/>
  <bookmark href="file:///home/user/missing.txt" visited="2026-12-04T12:00:00Z"/>
  <bookmark href="file:///home/user/newer%20doc.pdf" visited="2026-12-04T11:00:00Z"/>
  <bookmark href="https://example.com/ignored" visited="2026-12-04T13:00:00Z"/>
</xbel>)");

  auto items = ParseRecentlyUsedXbel(
      xml, [](const QString& p) { return p != "/home/user/missing.txt"; }, 20);
  ASSERT_EQ(items.size(), 2);
  EXPECT_EQ(items[0].title, "newer doc.pdf");
  EXPECT_EQ(items[0].target, "/home/user/newer doc.pdf");
  EXPECT_EQ(items[1].title, "older.txt");
}

TEST(RecentFilesParserTest, DeduplicatesAndRespectsMaxItems) {
  const QString xml = QStringLiteral(R"(<?xml version="1.0" encoding="UTF-8"?>
<xbel version="1.0">
  <bookmark href="file:///home/user/a.txt" visited="2026-12-01T10:00:00Z"/>
  <bookmark href="file:///home/user/a.txt" visited="2026-12-02T10:00:00Z"/>
  <bookmark href="file:///home/user/b.txt" visited="2026-12-03T10:00:00Z"/>
  <bookmark href="file:///home/user/c.txt" visited="2026-12-04T10:00:00Z"/>
</xbel>)");

  auto items = ParseRecentlyUsedXbel(xml, nullptr, 2);
  ASSERT_EQ(items.size(), 2);
  EXPECT_EQ(items[0].target, "/home/user/c.txt");
  EXPECT_EQ(items[1].target, "/home/user/b.txt");
}

}  // namespace
}  // namespace launchy
