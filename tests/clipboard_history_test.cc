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

TEST(ClipboardHistoryTest, SkipsPemPrivateKeysAndKeepsUtf16TitleValid) {
  ClipboardHistory hist(10);
  EXPECT_FALSE(hist.Record(
      u"-----BEGIN RSA PRIVATE KEY-----\nMIIEowIBAAKCAQEA...\n-----END RSA PRIVATE KEY-----",
      1000));
  EXPECT_FALSE(hist.Record(
      u"-----BEGIN PRIVATE KEY-----\nMIIEvQIBADANBg...\n-----END PRIVATE KEY-----",
      1001));
  EXPECT_FALSE(hist.Record(
      u"-----BEGIN OPENSSH PRIVATE KEY-----\nb3BlbnNzaC...\n-----END OPENSSH PRIVATE KEY-----",
      1002));
  EXPECT_EQ(hist.Size(), 0);

  // Public certs/normal snippets still record.
  EXPECT_TRUE(hist.Record(u"-----BEGIN CERTIFICATE-----\nMIID...", 1003));
  EXPECT_EQ(hist.Size(), 1);

  // Truncation at kMaxTitleChars (90) must not leave a trailing high surrogate.
  QString long_with_astral = QString(88, u'a') + QStringLiteral("🚀tail");
  EXPECT_TRUE(hist.Record(long_with_astral, 1004));
  const QList<CatalogItem> items = hist.ToCatalogItems(1005);
  ASSERT_EQ(items.size(), 2);
  const QString& title = items[0].title;
  EXPECT_TRUE(title.endsWith(QStringLiteral("…")));
  // Code unit right before "…" must not be an unpaired high surrogate.
  ASSERT_GE(title.size(), 2);
  EXPECT_FALSE(title[title.size() - 2].isHighSurrogate());
}

}  // namespace
}  // namespace launchy
