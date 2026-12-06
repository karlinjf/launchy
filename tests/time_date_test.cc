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

TEST(TimeDateTest, ResolvesCitiesWithStatesCountriesAndNaturalPhrasing) {
  // kRefEpoch = 2026-12-04 19:00:00 UTC -> CST (UTC-6) is 1:00 PM Dec 4.
  for (const QString& q : {QStringLiteral("time in little rock ar"),
                           QStringLiteral("time in little rock, ar"),
                           QStringLiteral("time in little rock arkansas"),
                           QStringLiteral("time in little rock")}) {
    auto res = EvaluateTimeDate(q, kRefEpoch);
    ASSERT_TRUE(res.has_value()) << q.toStdString();
    EXPECT_TRUE(res->title.contains("1:00 PM")) << q.toStdString();
    EXPECT_TRUE(res->title.contains("Dec 4")) << q.toStdString();
    EXPECT_TRUE(res->subtitle.contains("Little Rock")) << q.toStdString();
  }

  // Arbitrary towns/cities in US states fallback to their state timezone.
  auto bentonville = EvaluateTimeDate(u"time in bentonville ar", kRefEpoch);
  ASSERT_TRUE(bentonville.has_value());
  EXPECT_TRUE(bentonville->title.contains("1:00 PM"));
  EXPECT_TRUE(bentonville->subtitle.contains("Bentonville, AR"));

  auto boulder = EvaluateTimeDate(u"time in boulder, co", kRefEpoch);
  ASSERT_TRUE(boulder.has_value());
  EXPECT_TRUE(boulder->title.contains("12:00 PM"));
  EXPECT_TRUE(boulder->subtitle.contains("Boulder, CO"));

  // Split-timezone states & same-named city disambiguation.
  auto el_paso = EvaluateTimeDate(u"time in el paso tx", kRefEpoch);
  ASSERT_TRUE(el_paso.has_value());
  EXPECT_TRUE(el_paso->title.contains("12:00 PM"));

  auto austin = EvaluateTimeDate(u"time in austin tx", kRefEpoch);
  ASSERT_TRUE(austin.has_value());
  EXPECT_TRUE(austin->title.contains("1:00 PM"));

  auto portland_me = EvaluateTimeDate(u"time in portland me", kRefEpoch);
  ASSERT_TRUE(portland_me.has_value());
  EXPECT_TRUE(portland_me->title.contains("2:00 PM"));

  auto portland_or = EvaluateTimeDate(u"time in portland or", kRefEpoch);
  ASSERT_TRUE(portland_or.has_value());
  EXPECT_TRUE(portland_or->title.contains("11:00 AM"));

  auto pensacola = EvaluateTimeDate(u"time in pensacola fl", kRefEpoch);
  ASSERT_TRUE(pensacola.has_value());
  EXPECT_TRUE(pensacola->title.contains("1:00 PM"));

  auto miami = EvaluateTimeDate(u"time in miami fl", kRefEpoch);
  ASSERT_TRUE(miami.has_value());
  EXPECT_TRUE(miami->title.contains("2:00 PM"));

  // Natural phrasings.
  auto what_time =
      EvaluateTimeDate(u"what time is it in little rock ar?", kRefEpoch);
  ASSERT_TRUE(what_time.has_value());
  EXPECT_TRUE(what_time->title.contains("1:00 PM"));

  auto whats_time = EvaluateTimeDate(u"what's the time in tokyo?", kRefEpoch);
  ASSERT_TRUE(whats_time.has_value());
  EXPECT_TRUE(whats_time->title.contains("4:00 AM"));

  auto current_london =
      EvaluateTimeDate(u"current time in london", kRefEpoch);
  ASSERT_TRUE(current_london.has_value());
  EXPECT_TRUE(current_london->title.contains("7:00 PM"));

  // International <city> <country> & multi-zone country cities.
  auto osaka = EvaluateTimeDate(u"time in osaka japan", kRefEpoch);
  ASSERT_TRUE(osaka.has_value());
  EXPECT_TRUE(osaka->title.contains("4:00 AM"));

  auto lyon = EvaluateTimeDate(u"time in lyon, france", kRefEpoch);
  ASSERT_TRUE(lyon.has_value());
  EXPECT_TRUE(lyon->title.contains("8:00 PM"));

  auto perth = EvaluateTimeDate(u"time in perth australia", kRefEpoch);
  ASSERT_TRUE(perth.has_value());
  EXPECT_TRUE(perth->title.contains("3:00 AM"));
  EXPECT_TRUE(perth->title.contains("Dec 5"));

  auto vancouver_bc = EvaluateTimeDate(u"time in vancouver bc", kRefEpoch);
  ASSERT_TRUE(vancouver_bc.has_value());
  EXPECT_TRUE(vancouver_bc->title.contains("12:00 PM"));

  auto vancouver_wa = EvaluateTimeDate(u"time in vancouver wa", kRefEpoch);
  ASSERT_TRUE(vancouver_wa.has_value());
  EXPECT_TRUE(vancouver_wa->title.contains("11:00 AM"));

  auto london_on = EvaluateTimeDate(u"time in london on", kRefEpoch);
  ASSERT_TRUE(london_on.has_value());
  EXPECT_TRUE(london_on->title.contains("2:00 PM"));

  auto london_uk = EvaluateTimeDate(u"time in london uk", kRefEpoch);
  ASSERT_TRUE(london_uk.has_value());
  EXPECT_TRUE(london_uk->title.contains("7:00 PM"));

  // Dynamic IANA city-segment lookup.
  auto reykjavik = EvaluateTimeDate(u"time in reykjavik", kRefEpoch);
  ASSERT_TRUE(reykjavik.has_value());
  EXPECT_TRUE(reykjavik->title.contains("7:00 PM"));

  auto prague = EvaluateTimeDate(u"time in prague", kRefEpoch);
  ASSERT_TRUE(prague.has_value());
  EXPECT_TRUE(prague->title.contains("8:00 PM"));

  auto manila = EvaluateTimeDate(u"time in manila", kRefEpoch);
  ASSERT_TRUE(manila.has_value());
  EXPECT_TRUE(manila->title.contains("3:00 AM"));

  // Time conversions with <city> <state> (including "in" state code).
  auto conv_lr = EvaluateTimeDate(u"3pm little rock ar in est", kRefEpoch);
  ASSERT_TRUE(conv_lr.has_value());
  EXPECT_EQ(conv_lr->copy_text, "4:00 PM");

  auto conv_to_lr = EvaluateTimeDate(u"9am est to little rock, ar", kRefEpoch);
  ASSERT_TRUE(conv_to_lr.has_value());
  EXPECT_EQ(conv_to_lr->copy_text, "8:00 AM");

  auto conv_ind = EvaluateTimeDate(u"3pm indianapolis in to pst", kRefEpoch);
  ASSERT_TRUE(conv_ind.has_value());
  EXPECT_EQ(conv_ind->copy_text, "12:00 PM");

  // Negative & collision guards.
  EXPECT_FALSE(EvaluateTimeDate(u"time in", kRefEpoch).has_value());
  EXPECT_FALSE(EvaluateTimeDate(u"time in in", kRefEpoch).has_value());
  EXPECT_FALSE(EvaluateTimeDate(u"time in or", kRefEpoch).has_value());
  EXPECT_FALSE(EvaluateTimeDate(u"time in me", kRefEpoch).has_value());
  EXPECT_FALSE(
      EvaluateTimeDate(u"time in unknowncity usa", kRefEpoch).has_value());
  EXPECT_FALSE(EvaluateTimeDate(u"time tracker", kRefEpoch).has_value());
}

TEST(TimeDateTest, HandlesDisambiguationApostrophesLeapDayAndGuards) {
  // Query length > 128 rejected early.
  const QString long_query = QStringLiteral("time in ") + QString(130, u'a');
  EXPECT_FALSE(EvaluateTimeDate(long_query, kRefEpoch).has_value());

  // Wrong-country fallback prevented for multi-zone countries.
  EXPECT_FALSE(EvaluateTimeDate(u"time in paris usa", kRefEpoch).has_value());
  EXPECT_FALSE(EvaluateTimeDate(u"time in perth canada", kRefEpoch).has_value());

  auto chicago_usa = EvaluateTimeDate(u"time in chicago usa", kRefEpoch);
  ASSERT_TRUE(chicago_usa.has_value());
  EXPECT_TRUE(chicago_usa->title.contains("1:00 PM"));
  EXPECT_TRUE(chicago_usa->subtitle.contains("Chicago, USA"));

  // London, Canada & Canadian <city> ca overrides.
  auto london_ca = EvaluateTimeDate(u"time in london canada", kRefEpoch);
  ASSERT_TRUE(london_ca.has_value());
  EXPECT_TRUE(london_ca->title.contains("2:00 PM"));
  EXPECT_TRUE(london_ca->subtitle.contains("London, Canada"));

  auto victoria_ca = EvaluateTimeDate(u"time in victoria ca", kRefEpoch);
  ASSERT_TRUE(victoria_ca.has_value());
  EXPECT_TRUE(victoria_ca->title.contains("12:00 PM"));
  EXPECT_TRUE(victoria_ca->subtitle.contains("Victoria, Canada"));

  auto hamilton_ca = EvaluateTimeDate(u"time in hamilton ca", kRefEpoch);
  ASSERT_TRUE(hamilton_ca.has_value());
  EXPECT_TRUE(hamilton_ca->title.contains("2:00 PM"));

  auto quebec_ca = EvaluateTimeDate(u"time in quebec ca", kRefEpoch);
  ASSERT_TRUE(quebec_ca.has_value());
  EXPECT_TRUE(quebec_ca->title.contains("2:00 PM"));

  auto saskatoon_ca = EvaluateTimeDate(u"time in saskatoon ca", kRefEpoch);
  ASSERT_TRUE(saskatoon_ca.has_value());
  EXPECT_TRUE(saskatoon_ca->title.contains("1:00 PM"));

  auto regina_ca = EvaluateTimeDate(u"time in regina ca", kRefEpoch);
  ASSERT_TRUE(regina_ca.has_value());
  EXPECT_TRUE(regina_ca->title.contains("1:00 PM"));

  auto st_johns_ca = EvaluateTimeDate(u"time in st. john's ca", kRefEpoch);
  ASSERT_TRUE(st_johns_ca.has_value());
  EXPECT_TRUE(st_johns_ca->title.contains("3:30 PM"));

  // Montana "mt" vs Mountain Time "mt".
  auto bozeman_mt = EvaluateTimeDate(u"time in bozeman mt", kRefEpoch);
  ASSERT_TRUE(bozeman_mt.has_value());
  EXPECT_TRUE(bozeman_mt->title.contains("12:00 PM"));
  EXPECT_TRUE(bozeman_mt->subtitle.contains("Bozeman, MT"));

  auto standalone_mt = EvaluateTimeDate(u"time in mt", kRefEpoch);
  ASSERT_TRUE(standalone_mt.has_value());
  EXPECT_TRUE(standalone_mt->subtitle.contains("Mountain Time"));

  // UK display label and no duplicated UTC suffix.
  auto uk = EvaluateTimeDate(u"time in uk", kRefEpoch);
  ASSERT_TRUE(uk.has_value());
  EXPECT_TRUE(uk->subtitle.contains("United Kingdom"));

  auto pst = EvaluateTimeDate(u"time in pst", kRefEpoch);
  ASSERT_TRUE(pst.has_value());
  EXPECT_EQ(pst->subtitle, "PST (UTC-8)");

  // Apostrophes, Washington D.C., and 3-word regions.
  auto coeur = EvaluateTimeDate(u"time in coeur d'alene id", kRefEpoch);
  ASSERT_TRUE(coeur.has_value());
  EXPECT_TRUE(coeur->title.contains("11:00 AM"));

  auto st_johns = EvaluateTimeDate(u"time in st. john's", kRefEpoch);
  ASSERT_TRUE(st_johns.has_value());
  EXPECT_TRUE(st_johns->title.contains("3:30 PM"));

  auto dc = EvaluateTimeDate(u"time in washington d.c.", kRefEpoch);
  ASSERT_TRUE(dc.has_value());
  EXPECT_TRUE(dc->title.contains("2:00 PM"));
  EXPECT_TRUE(dc->subtitle.contains("Washington, DC"));

  auto nsw =
      EvaluateTimeDate(u"time in newcastle new south wales", kRefEpoch);
  ASSERT_TRUE(nsw.has_value());
  EXPECT_TRUE(nsw->title.contains("6:00 AM"));
  EXPECT_TRUE(nsw->title.contains("Dec 5"));

  auto uae =
      EvaluateTimeDate(u"time in abu dhabi united arab emirates", kRefEpoch);
  ASSERT_TRUE(uae.has_value());
  EXPECT_TRUE(uae->title.contains("11:00 PM"));

  // Leap day target in non-leap year.
  const QDate local_today =
      QDateTime::fromSecsSinceEpoch(kRefEpoch, QTimeZone::systemTimeZone())
          .date();
  auto until_feb29 = EvaluateTimeDate(u"days until feb 29", kRefEpoch);
  ASSERT_TRUE(until_feb29.has_value());
  EXPECT_EQ(until_feb29->copy_text,
            QString::number(local_today.daysTo(QDate(2028, 2, 29))));
  EXPECT_TRUE(until_feb29->subtitle.contains("2028-02-29"));

  auto since_feb29 = EvaluateTimeDate(u"days since feb 29", kRefEpoch);
  ASSERT_TRUE(since_feb29.has_value());
  EXPECT_EQ(since_feb29->copy_text,
            QString::number(QDate(2024, 2, 29).daysTo(local_today)));
  EXPECT_TRUE(since_feb29->subtitle.contains("2024-02-29"));

  // "local" / "here" label and case-insensitive IANA lookup.
  auto local_time = EvaluateTimeDate(u"time in local", kRefEpoch);
  ASSERT_TRUE(local_time.has_value());
  EXPECT_TRUE(local_time->subtitle.startsWith("Local"));

  auto lower_iana = EvaluateTimeDate(u"now in europe/paris", kRefEpoch);
  ASSERT_TRUE(lower_iana.has_value());
  EXPECT_TRUE(lower_iana->title.contains("8:00 PM"));
  EXPECT_TRUE(lower_iana->subtitle.contains("Europe/Paris"));

  // Disambiguated "pe" and "de" city-region overrides.
  auto lima_pe = EvaluateTimeDate(u"time in lima pe", kRefEpoch);
  ASSERT_TRUE(lima_pe.has_value());
  EXPECT_TRUE(lima_pe->title.contains("2:00 PM"));
  EXPECT_TRUE(lima_pe->subtitle.contains("Lima, Peru"));

  auto charlottetown_pe =
      EvaluateTimeDate(u"time in charlottetown pe", kRefEpoch);
  ASSERT_TRUE(charlottetown_pe.has_value());
  EXPECT_TRUE(charlottetown_pe->title.contains("3:00 PM"));
  EXPECT_TRUE(charlottetown_pe->subtitle.contains("Charlottetown, PE"));

  auto berlin_de = EvaluateTimeDate(u"time in berlin de", kRefEpoch);
  ASSERT_TRUE(berlin_de.has_value());
  EXPECT_TRUE(berlin_de->title.contains("8:00 PM"));
  EXPECT_TRUE(berlin_de->subtitle.contains("Berlin, Germany"));
}

}  // namespace
}  // namespace launchy
