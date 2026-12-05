#include "core/time_date.h"

#include <gtest/gtest.h>

#include <QDate>
#include <QDateTime>
#include <QTimeZone>

namespace launchy {
namespace {

// 2026-12-04 19:00:00 UTC (14:00 EST / 11:00 PST / Dec 5 04:00 JST)
constexpr int64_t kRefEpoch = 1796410800LL;

TEST(TimeDateTest, CurrentTimeInCityAndIanaZones) {
  auto tokyo = EvaluateTimeDate(u"time in tokyo", kRefEpoch);
  ASSERT_TRUE(tokyo.has_value());
  EXPECT_TRUE(tokyo->title.contains("4:00 AM"));
  EXPECT_TRUE(tokyo->title.contains("Dec 5"));
  EXPECT_TRUE(tokyo->subtitle.contains("Tokyo"));

  auto nyc = EvaluateTimeDate(u"time nyc", kRefEpoch);
  ASSERT_TRUE(nyc.has_value());
  EXPECT_TRUE(nyc->title.contains("2:00 PM"));
  EXPECT_TRUE(nyc->title.contains("Dec 4"));

  auto direct = EvaluateTimeDate(u"now in Europe/Paris", kRefEpoch);
  ASSERT_TRUE(direct.has_value());
  EXPECT_TRUE(direct->title.contains("8:00 PM"));
}

TEST(TimeDateTest, ConvertsBetweenTimezonesWithDayRollover) {
  auto conv = EvaluateTimeDate(u"3pm pst in est", kRefEpoch);
  ASSERT_TRUE(conv.has_value());
  EXPECT_TRUE(conv->title.contains("6:00 PM"));
  EXPECT_EQ(conv->copy_text, "6:00 PM");

  auto rollover = EvaluateTimeDate(u"14:30 utc to tokyo", kRefEpoch);
  ASSERT_TRUE(rollover.has_value());
  EXPECT_TRUE(rollover->title.contains("11:30 PM"));
  EXPECT_EQ(rollover->copy_text, "11:30 PM");

  auto next_day = EvaluateTimeDate(u"11pm nyc in tokyo", kRefEpoch);
  ASSERT_TRUE(next_day.has_value());
  EXPECT_TRUE(next_day->title.contains("(+1 day)"));
}

TEST(TimeDateTest, EvaluatesDateMathAndUnixTimestamps) {
  auto now_ts = EvaluateTimeDate(u"unix", kRefEpoch);
  ASSERT_TRUE(now_ts.has_value());
  EXPECT_EQ(now_ts->title, QString::number(kRefEpoch));
  EXPECT_TRUE(now_ts->subtitle.contains("2026-12-04 19:00:00 UTC"));

  auto decoded = EvaluateTimeDate(u"unix 1700000000", kRefEpoch);
  ASSERT_TRUE(decoded.has_value());
  EXPECT_EQ(decoded->copy_text, "2023-11-14T22:13:20Z");

  auto bare = EvaluateTimeDate(u"1700000000", kRefEpoch);
  ASSERT_TRUE(bare.has_value());
  EXPECT_EQ(bare->copy_text, "2023-11-14T22:13:20Z");

  auto millis = EvaluateTimeDate(u"epoch 1700000000123", kRefEpoch);
  ASSERT_TRUE(millis.has_value());
  EXPECT_EQ(millis->copy_text, "2023-11-14T22:13:20Z");

  auto until = EvaluateTimeDate(u"days until 2026-12-25", kRefEpoch);
  ASSERT_TRUE(until.has_value());
  EXPECT_TRUE(until->title == "21 days" || until->title == "20 days");
}

TEST(TimeDateTest, IgnoresUnrelatedQueries) {
  EXPECT_FALSE(EvaluateTimeDate(u"firefox", kRefEpoch).has_value());
  EXPECT_FALSE(EvaluateTimeDate(u"3pm xyz in est", kRefEpoch).has_value());
  EXPECT_FALSE(EvaluateTimeDate(u"12345", kRefEpoch).has_value());
  EXPECT_FALSE(EvaluateTimeDate(u"3 weeks", kRefEpoch).has_value());
  EXPECT_FALSE(EvaluateTimeDate(u"9999 years from now", kRefEpoch).has_value());
}

TEST(TimeDateTest, EvaluatesRelativeDatesAndMonthDayTargets) {
  const QDate local_today =
      QDateTime::fromSecsSinceEpoch(kRefEpoch, QTimeZone::systemTimeZone())
          .date();

  auto today = EvaluateTimeDate(u"today", kRefEpoch);
  ASSERT_TRUE(today.has_value());
  EXPECT_EQ(today->copy_text, local_today.toString(Qt::ISODate));

  auto tomorrow = EvaluateTimeDate(u"tomorrow", kRefEpoch);
  ASSERT_TRUE(tomorrow.has_value());
  EXPECT_EQ(tomorrow->copy_text, local_today.addDays(1).toString(Qt::ISODate));

  auto yesterday = EvaluateTimeDate(u"yesterday", kRefEpoch);
  ASSERT_TRUE(yesterday.has_value());
  EXPECT_EQ(yesterday->copy_text,
            local_today.addDays(-1).toString(Qt::ISODate));

  auto plus_90 = EvaluateTimeDate(u"90 days from now", kRefEpoch);
  ASSERT_TRUE(plus_90.has_value());
  EXPECT_EQ(plus_90->copy_text, local_today.addDays(90).toString(Qt::ISODate));

  auto in_3_weeks = EvaluateTimeDate(u"in 3 weeks", kRefEpoch);
  ASSERT_TRUE(in_3_weeks.has_value());
  EXPECT_EQ(in_3_weeks->copy_text,
            local_today.addDays(21).toString(Qt::ISODate));

  auto two_months_ago = EvaluateTimeDate(u"2 months ago", kRefEpoch);
  ASSERT_TRUE(two_months_ago.has_value());
  EXPECT_EQ(two_months_ago->copy_text,
            local_today.addMonths(-2).toString(Qt::ISODate));

  auto one_year_ago = EvaluateTimeDate(u"1 year ago", kRefEpoch);
  ASSERT_TRUE(one_year_ago.has_value());
  EXPECT_EQ(one_year_ago->copy_text,
            local_today.addYears(-1).toString(Qt::ISODate));

  auto since = EvaluateTimeDate(u"days since 2026-01-01", kRefEpoch);
  ASSERT_TRUE(since.has_value());
  EXPECT_EQ(since->copy_text,
            QString::number(QDate(2026, 1, 1).daysTo(local_today)));

  auto until_dec = EvaluateTimeDate(u"days until dec 25", kRefEpoch);
  ASSERT_TRUE(until_dec.has_value());
  EXPECT_GE(until_dec->copy_text.toInt(), 0);

  auto until_jan = EvaluateTimeDate(u"days until jan 1", kRefEpoch);
  ASSERT_TRUE(until_jan.has_value());
  EXPECT_EQ(until_jan->copy_text,
            QString::number(local_today.daysTo(QDate(2027, 1, 1))));
}

}  // namespace
}  // namespace launchy
