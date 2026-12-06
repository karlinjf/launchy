#include "core/calculator.h"

#include <gtest/gtest.h>

namespace launchy {
namespace {

TEST(CalculatorTest, BasicArithmeticAndPrecedence) {
  auto res = EvaluateCalculator(u"2 + 3 * 4^2");
  ASSERT_TRUE(res.has_value());
  EXPECT_EQ(res->value, "50");

  auto parens = EvaluateCalculator(u"(24 * 60) / 2");
  ASSERT_TRUE(parens.has_value());
  EXPECT_EQ(parens->value, "720");
}

TEST(CalculatorTest, FunctionsAndConstants) {
  auto res = EvaluateCalculator(u"sqrt(144) + max(3, 8)");
  ASSERT_TRUE(res.has_value());
  EXPECT_EQ(res->value, "20");

  auto log_res = EvaluateCalculator(u"log10(100)");
  ASSERT_TRUE(log_res.has_value());
  EXPECT_EQ(log_res->value, "2");

  EXPECT_FALSE(EvaluateCalculator(u"log10(0)").has_value());
}

TEST(CalculatorTest, UnitConversions) {
  auto temp = EvaluateCalculator(u"68 f to c");
  ASSERT_TRUE(temp.has_value());
  EXPECT_EQ(temp->value, QString::fromUtf8("20 °C"));

  auto dist = EvaluateCalculator(u"10 km in mi");
  ASSERT_TRUE(dist.has_value());
  EXPECT_TRUE(dist->value.startsWith("6.21371"));

  auto data = EvaluateCalculator(u"2 gb to mb");
  ASSERT_TRUE(data.has_value());
  EXPECT_EQ(data->value, "2048 MB");
}

TEST(CalculatorTest, RadixConversionsAndColors) {
  auto hex = EvaluateCalculator(u"255 in hex");
  ASSERT_TRUE(hex.has_value());
  EXPECT_EQ(hex->value, "0xff");

  auto bin = EvaluateCalculator(u"0xff");
  ASSERT_TRUE(bin.has_value());
  EXPECT_EQ(bin->value, "255");

  auto color = EvaluateCalculator(u"#3b82f6");
  ASSERT_TRUE(color.has_value());
  EXPECT_EQ(color->color_hex, "#3b82f6");
  EXPECT_TRUE(color->subtitle.contains("rgb(59, 130, 246)"));

  auto rgb = EvaluateCalculator(u"rgb(255, 0, 128)");
  ASSERT_TRUE(rgb.has_value());
  EXPECT_EQ(rgb->value, "#ff0080");
}

TEST(CalculatorTest, DoesNotFalseTriggerOnPlainTextOrPlainNumber) {
  EXPECT_FALSE(EvaluateCalculator(u"firefox").has_value());
  EXPECT_FALSE(EvaluateCalculator(u"42").has_value());
  EXPECT_TRUE(EvaluateCalculator(u"=42").has_value());
}

TEST(CalculatorTest, HandlesCommasInNumbersAndFunctions) {
  auto commas = EvaluateCalculator(u"1,000 + 250");
  ASSERT_TRUE(commas.has_value());
  EXPECT_EQ(commas->value, "1250");

  auto fn_args = EvaluateCalculator(u"min(1,200)");
  ASSERT_TRUE(fn_args.has_value());
  EXPECT_EQ(fn_args->value, "1");

  EXPECT_FALSE(EvaluateCalculator(u"1,2345 + 1").has_value());
}

TEST(CalculatorTest, EnforcesRecursionDepthRadixLimitsAndUint64Range) {
  QString deep = QString(80, u'(') + "1" + QString(80, u')');
  EXPECT_FALSE(EvaluateCalculator(deep).has_value());

  EXPECT_FALSE(EvaluateCalculator(u"0x1ffffffffffffffff").has_value());
  EXPECT_FALSE(
      EvaluateCalculator(QStringLiteral("0b") + QString(65, u'1')).has_value());
  EXPECT_FALSE(EvaluateCalculator(u"0x_").has_value());

  auto max_u64 = EvaluateCalculator(u"0xffffffffffffffff in dec");
  ASSERT_TRUE(max_u64.has_value());
  EXPECT_EQ(max_u64->value, "18446744073709551615");

  auto high_bit = EvaluateCalculator(u"0x8000000000000000 in dec");
  ASSERT_TRUE(high_bit.has_value());
  EXPECT_EQ(high_bit->value, "9223372036854775808");

  EXPECT_FALSE(EvaluateCalculator(u"2^64 in hex").has_value());
}

}  // namespace
}  // namespace launchy
