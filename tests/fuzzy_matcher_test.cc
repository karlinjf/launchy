#include "core/fuzzy_matcher.h"

#include <gtest/gtest.h>

namespace launchy {
namespace {

TEST(FuzzyMatcherTest, EmptyQueryMatches) {
  auto match = FuzzyMatchString(u"", u"Firefox");
  ASSERT_TRUE(match.has_value());
  EXPECT_TRUE(match->positions.isEmpty());
}

TEST(FuzzyMatcherTest, ExactAndPrefixRankHigherThanMidMatch) {
  auto prefix = FuzzyMatchString(u"fire", u"Firefox");
  auto mid = FuzzyMatchString(u"fire", u"Aardvark Firewall");
  ASSERT_TRUE(prefix.has_value());
  ASSERT_TRUE(mid.has_value());
  EXPECT_GT(prefix->score, mid->score);
  EXPECT_EQ(prefix->positions, (QList<int>{0, 1, 2, 3}));
}

TEST(FuzzyMatcherTest, AcronymAndCamelCaseMatch) {
  auto m1 = FuzzyMatchString(u"sm", u"System Monitor");
  ASSERT_TRUE(m1.has_value());
  EXPECT_EQ(m1->positions, (QList<int>{0, 7}));

  auto m2 = FuzzyMatchString(u"vsc", u"VSCode");
  ASSERT_TRUE(m2.has_value());
  EXPECT_EQ(m2->positions, (QList<int>{0, 1, 2}));
}

TEST(FuzzyMatcherTest, UnicodeCaseFoldingAndUtf16Indices) {
  auto m1 = FuzzyMatchString(u"cf", u"Café");
  ASSERT_TRUE(m1.has_value());
  EXPECT_EQ(m1->positions, (QList<int>{0, 2}));

  auto m2 = FuzzyMatchString(u"é", u"Éclair");
  ASSERT_TRUE(m2.has_value());
  EXPECT_EQ(m2->positions, (QList<int>{0}));
}

TEST(FuzzyMatcherTest, NonSubsequenceReturnsNullopt) {
  EXPECT_FALSE(FuzzyMatchString(u"xyz", u"Firefox").has_value());
  EXPECT_FALSE(FuzzyMatchString(u"firefox2", u"Firefox").has_value());
}

TEST(FuzzyMatcherTest, OutOfOrderMultiWordTokensMatch) {
  auto in_order = FuzzyMatchString(u"sys monitor", u"System Monitor");
  auto reversed = FuzzyMatchString(u"monitor sys", u"System Monitor");
  ASSERT_TRUE(in_order.has_value());
  ASSERT_TRUE(reversed.has_value());
  EXPECT_GT(in_order->score, reversed->score);
  EXPECT_EQ(reversed->positions,
            (QList<int>{0, 1, 2, 7, 8, 9, 10, 11, 12, 13}));

  auto chrome = FuzzyMatchString(u"chrome google", u"Google Chrome");
  ASSERT_TRUE(chrome.has_value());

  // Every token must match (AND semantics).
  EXPECT_FALSE(FuzzyMatchString(u"monitor xyz", u"System Monitor").has_value());
}

TEST(FuzzyMatcherTest, TypoAndTranspositionTolerance) {
  auto exact = FuzzyMatchString(u"firefox", u"Firefox");
  auto transposed = FuzzyMatchString(u"friefox", u"Firefox");
  auto prefix_transposed = FuzzyMatchString(u"frie", u"Firefox");
  auto word_transposed = FuzzyMatchString(u"chroem", u"Google Chrome");
  ASSERT_TRUE(exact.has_value());
  ASSERT_TRUE(transposed.has_value());
  ASSERT_TRUE(prefix_transposed.has_value());
  ASSERT_TRUE(word_transposed.has_value());
  EXPECT_GT(exact->score, transposed->score);

  // Single substitution (>= 5 chars) works; 4-char substitution does not.
  EXPECT_TRUE(FuzzyMatchString(u"firefix", u"Firefox").has_value());
  EXPECT_FALSE(FuzzyMatchString(u"file", u"Firefox").has_value());

  // Single accidental extra letter (>= 5 chars) works; trailing digits do not.
  EXPECT_TRUE(FuzzyMatchString(u"fiirefox", u"Firefox").has_value());
  EXPECT_TRUE(FuzzyMatchString(u"firefoxx", u"Firefox").has_value());
  EXPECT_FALSE(FuzzyMatchString(u"firefox2", u"Firefox").has_value());
  EXPECT_FALSE(FuzzyMatchString(u"qt5", u"Qt 6 Docs").has_value());

  // Combined out-of-order multi-word + typo.
  EXPECT_TRUE(FuzzyMatchString(u"monitro sys", u"System Monitor").has_value());
}

TEST(FuzzyMatcherTest, EnforcesQueryCapsAndLinearFallbackForLongCandidates) {
  const QString too_long_query(129, u'a');
  EXPECT_FALSE(FuzzyMatchString(too_long_query, too_long_query).has_value());

  EXPECT_FALSE(
      FuzzyMatchString(u"a b c d e f g h i", u"a b c d e f g h i").has_value());

  // Candidate > 512 chars falls back to linear substring matching.
  const QString long_cand =
      QString(600, u'x') + QStringLiteral("LaunchyTarget") + QString(50, u'y');
  auto sub_match = FuzzyMatchString(u"launchytarget", long_cand);
  ASSERT_TRUE(sub_match.has_value());
  EXPECT_EQ(sub_match->positions.first(), 600);
  EXPECT_EQ(sub_match->positions.size(), 13);

  // Non-contiguous subsequence does not trigger DP on > 512 char candidates.
  EXPECT_FALSE(FuzzyMatchString(u"lt", long_cand).has_value());

  // Late matches keep earlier matches ranked higher without absurd penalties.
  const QString early_cand = QString(50, u'x') + QStringLiteral("abc") +
                             QString(400, u'y');
  const QString late_cand = QString(400, u'x') + QStringLiteral("abc") +
                            QString(50, u'y');
  auto early = FuzzyMatchString(u"abc", early_cand);
  auto late = FuzzyMatchString(u"abc", late_cand);
  ASSERT_TRUE(early.has_value());
  ASSERT_TRUE(late.has_value());
  EXPECT_GT(early->score, late->score);
  EXPECT_GT(late->score, -200);
}

TEST(FuzzyMatcherTest, DoesNotSplitUtf16SurrogatePairs) {
  // 😀 (U+1F600 = D83D DE00), 🚀 (U+1F680 = D83D DE80), 🤯 (U+1F92F = D83E DD2F)
  // Construct a candidate with D83D (from 🚀) followed by DE00 paired with D83E.
  QString split_cand;
  split_cand.append(QChar(0xD83D));
  split_cand.append(QChar(0xDE80));
  split_cand.append(u' ');
  split_cand.append(QChar(0xD83E));
  split_cand.append(QChar(0xDE00));

  QString query;
  query.append(QChar(0xD83D));
  query.append(QChar(0xDE00));

  EXPECT_FALSE(FuzzyMatchString(query, split_cand).has_value());

  const QString valid_cand = QStringLiteral("Hi 😀");
  auto m = FuzzyMatchString(query, valid_cand);
  ASSERT_TRUE(m.has_value());
  EXPECT_EQ(m->positions, (QList<int>{3, 4}));
}

}  // namespace
}  // namespace launchy
