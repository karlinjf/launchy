#include "core/calculator.h"

#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace launchy {
namespace {

constexpr int kMaxRecursionDepth = 64;

bool IsAsciiDigit(QChar ch) {
  return ch.unicode() >= u'0' && ch.unicode() <= u'9';
}

std::optional<quint64> TryParseExactUint64(QStringView raw) {
  QStringView s = raw.trimmed();
  if (s.isEmpty()) {
    return std::nullopt;
  }
  if (s.size() > 2 && s[0] == u'0' && (s[1] == u'x' || s[1] == u'X')) {
    quint64 val = 0;
    int digits = 0;
    for (qsizetype i = 2; i < s.size(); ++i) {
      char16_t c = s[i].unicode();
      if (c == u'_') continue;
      int digit = -1;
      if (c >= u'0' && c <= u'9') {
        digit = static_cast<int>(c - u'0');
      } else if (c >= u'a' && c <= u'f') {
        digit = 10 + static_cast<int>(c - u'a');
      } else if (c >= u'A' && c <= u'F') {
        digit = 10 + static_cast<int>(c - u'A');
      } else {
        return std::nullopt;
      }
      ++digits;
      if (digits > 16) return std::nullopt;
      val = val * 16 + static_cast<quint64>(digit);
    }
    return digits > 0 ? std::optional<quint64>(val) : std::nullopt;
  }
  if (s.size() > 2 && s[0] == u'0' && (s[1] == u'b' || s[1] == u'B')) {
    quint64 val = 0;
    int digits = 0;
    for (qsizetype i = 2; i < s.size(); ++i) {
      char16_t c = s[i].unicode();
      if (c == u'_') continue;
      if (c != u'0' && c != u'1') return std::nullopt;
      ++digits;
      if (digits > 64) return std::nullopt;
      val = val * 2 + static_cast<quint64>(c - u'0');
    }
    return digits > 0 ? std::optional<quint64>(val) : std::nullopt;
  }
  quint64 val = 0;
  for (QChar ch : s) {
    if (!IsAsciiDigit(ch)) return std::nullopt;
    const quint64 d = static_cast<quint64>(ch.unicode() - u'0');
    if (val > (UINT64_MAX - d) / 10) return std::nullopt;
    val = val * 10 + d;
  }
  return val;
}

QString FormatNumber(double val) {
  if (!std::isfinite(val)) {
    return {};
  }
  if (std::abs(val) < 1e-12) {
    val = 0.0;
  }
  const double rounded = std::round(val);
  if (std::abs(val - rounded) < 1e-9 && std::abs(rounded) < 1e15) {
    return QString::number(static_cast<qint64>(rounded));
  }
  QString s = QString::number(val, 'g', 10);
  if (s.contains(u'.') && !s.contains(u'e') && !s.contains(u'E')) {
    while (s.endsWith(u'0')) {
      s.chop(1);
    }
    if (s.endsWith(u'.')) {
      s.chop(1);
    }
  }
  return s;
}

class ExprParser {
 public:
  explicit ExprParser(QStringView input) : input_(input) {}

  bool Parse(double* out) {
    pos_ = 0;
    depth_ = 0;
    arg_depth_ = 0;
    saw_operator_or_func_ = false;
    saw_radix_literal_ = false;
    double val = 0.0;
    if (!ParseAddSub(&val)) {
      return false;
    }
    SkipWhitespace();
    if (pos_ != input_.size() || !std::isfinite(val)) {
      return false;
    }
    *out = val;
    return true;
  }

  bool saw_operator_or_func() const { return saw_operator_or_func_; }
  bool saw_radix_literal() const { return saw_radix_literal_; }

 private:
  struct ScopedDepth {
    int& depth;
    bool ok;
    explicit ScopedDepth(int& d) : depth(d), ok(d < kMaxRecursionDepth) {
      if (ok) ++depth;
    }
    ~ScopedDepth() {
      if (ok) --depth;
    }
  };

  struct ScopedIncrement {
    int& value;
    explicit ScopedIncrement(int& v) : value(v) { ++value; }
    ~ScopedIncrement() { --value; }
  };

  void SkipWhitespace() {
    while (pos_ < input_.size() && input_[pos_].isSpace()) {
      ++pos_;
    }
  }

  bool MatchChar(char16_t ch) {
    SkipWhitespace();
    if (pos_ < input_.size() && input_[pos_] == QChar(ch)) {
      ++pos_;
      return true;
    }
    return false;
  }

  bool ParseAddSub(double* out) {
    ScopedDepth guard(depth_);
    if (!guard.ok) return false;
    if (!ParseMulDiv(out)) {
      return false;
    }
    while (true) {
      if (MatchChar(u'+')) {
        saw_operator_or_func_ = true;
        double rhs = 0.0;
        if (!ParseMulDiv(&rhs)) return false;
        *out += rhs;
      } else if (MatchChar(u'-')) {
        saw_operator_or_func_ = true;
        double rhs = 0.0;
        if (!ParseMulDiv(&rhs)) return false;
        *out -= rhs;
      } else {
        break;
      }
    }
    return true;
  }

  bool ParseMulDiv(double* out) {
    if (!ParsePower(out)) {
      return false;
    }
    while (true) {
      if (MatchChar(u'*')) {
        saw_operator_or_func_ = true;
        double rhs = 0.0;
        if (!ParsePower(&rhs)) return false;
        *out *= rhs;
      } else if (MatchChar(u'/')) {
        saw_operator_or_func_ = true;
        double rhs = 0.0;
        if (!ParsePower(&rhs) || rhs == 0.0) return false;
        *out /= rhs;
      } else if (MatchChar(u'%')) {
        saw_operator_or_func_ = true;
        double rhs = 0.0;
        if (!ParsePower(&rhs) || rhs == 0.0) return false;
        *out = std::fmod(*out, rhs);
      } else {
        break;
      }
    }
    return true;
  }

  bool ParsePower(double* out) {
    ScopedDepth guard(depth_);
    if (!guard.ok) return false;
    if (!ParseUnary(out)) {
      return false;
    }
    if (MatchChar(u'^')) {
      saw_operator_or_func_ = true;
      double exp = 0.0;
      if (!ParsePower(&exp)) return false;
      *out = std::pow(*out, exp);
    }
    return true;
  }

  bool ParseUnary(double* out) {
    ScopedDepth guard(depth_);
    if (!guard.ok) return false;
    if (MatchChar(u'+')) {
      saw_operator_or_func_ = true;
      return ParseUnary(out);
    }
    if (MatchChar(u'-')) {
      saw_operator_or_func_ = true;
      if (!ParseUnary(out)) return false;
      *out = -*out;
      return true;
    }
    return ParsePrimary(out);
  }

  bool ParsePrimary(double* out) {
    SkipWhitespace();
    if (pos_ >= input_.size()) {
      return false;
    }
    if (MatchChar(u'(')) {
      if (!ParseAddSub(out)) return false;
      return MatchChar(u')');
    }
    if (input_[pos_].isLetter()) {
      return ParseIdentifier(out);
    }
    return ParseNumber(out);
  }

  bool ParseIdentifier(double* out) {
    ScopedDepth guard(depth_);
    if (!guard.ok) return false;
    qsizetype start = pos_;
    while (pos_ < input_.size() && input_[pos_].isLetterOrNumber()) {
      ++pos_;
    }
    QString ident = input_.sliced(start, pos_ - start).toString().toLower();
    if (ident == "pi") {
      *out = 3.14159265358979323846;
      return true;
    }
    if (ident == "e") {
      *out = 2.71828182845904523536;
      return true;
    }

    if (!MatchChar(u'(')) {
      return false;
    }
    saw_operator_or_func_ = true;
    std::vector<double> args;
    {
      ScopedIncrement arg_guard(arg_depth_);
      double first = 0.0;
      if (!ParseAddSub(&first)) return false;
      args.push_back(first);
      while (MatchChar(u',')) {
        double next = 0.0;
        if (!ParseAddSub(&next)) return false;
        args.push_back(next);
      }
    }
    if (!MatchChar(u')')) return false;

    if (args.size() == 1) {
      double x = args[0];
      if (ident == "sqrt") {
        if (x < 0.0) return false;
        *out = std::sqrt(x);
        return true;
      }
      if (ident == "abs") {
        *out = std::abs(x);
        return true;
      }
      if (ident == "sin") {
        *out = std::sin(x);
        return true;
      }
      if (ident == "cos") {
        *out = std::cos(x);
        return true;
      }
      if (ident == "tan") {
        *out = std::tan(x);
        return true;
      }
      if (ident == "log" || ident == "log10") {
        if (x <= 0.0) return false;
        *out = std::log10(x);
        return true;
      }
      if (ident == "ln") {
        if (x <= 0.0) return false;
        *out = std::log(x);
        return true;
      }
      if (ident == "floor") {
        *out = std::floor(x);
        return true;
      }
      if (ident == "ceil") {
        *out = std::ceil(x);
        return true;
      }
      if (ident == "round") {
        *out = std::round(x);
        return true;
      }
      return false;
    }
    if (args.size() == 2) {
      if (ident == "min") {
        *out = std::min(args[0], args[1]);
        return true;
      }
      if (ident == "max") {
        *out = std::max(args[0], args[1]);
        return true;
      }
      return false;
    }
    return false;
  }

  bool ParseNumber(double* out) {
    SkipWhitespace();
    if (pos_ + 2 < input_.size() && input_[pos_] == u'0' &&
        (input_[pos_ + 1] == u'x' || input_[pos_ + 1] == u'X')) {
      pos_ += 2;
      int digits = 0;
      uint64_t val = 0;
      while (pos_ < input_.size()) {
        char16_t c = input_[pos_].unicode();
        if (c == u'_') {
          ++pos_;
          continue;
        }
        int digit = -1;
        if (c >= u'0' && c <= u'9') {
          digit = static_cast<int>(c - u'0');
        } else if (c >= u'a' && c <= u'f') {
          digit = 10 + static_cast<int>(c - u'a');
        } else if (c >= u'A' && c <= u'F') {
          digit = 10 + static_cast<int>(c - u'A');
        } else {
          break;
        }
        ++digits;
        if (digits > 16) return false;
        val = val * 16 + static_cast<uint64_t>(digit);
        ++pos_;
      }
      if (digits == 0) return false;
      saw_radix_literal_ = true;
      *out = static_cast<double>(val);
      return true;
    }

    if (pos_ + 2 < input_.size() && input_[pos_] == u'0' &&
        (input_[pos_ + 1] == u'b' || input_[pos_ + 1] == u'B')) {
      pos_ += 2;
      int digits = 0;
      uint64_t val = 0;
      while (pos_ < input_.size() &&
             (input_[pos_] == u'0' || input_[pos_] == u'1' ||
              input_[pos_] == u'_')) {
        if (input_[pos_] != u'_') {
          ++digits;
          if (digits > 64) return false;
          val = val * 2 + static_cast<uint64_t>(input_[pos_].unicode() - u'0');
        }
        ++pos_;
      }
      if (digits == 0) return false;
      saw_radix_literal_ = true;
      *out = static_cast<double>(val);
      return true;
    }

    QString num_str;
    bool has_digit = false;
    bool has_dot = false;
    while (pos_ < input_.size()) {
      QChar ch = input_[pos_];
      if (IsAsciiDigit(ch)) {
        has_digit = true;
        num_str.append(ch);
        ++pos_;
      } else if (ch == u'.' && !has_dot) {
        has_dot = true;
        num_str.append(ch);
        ++pos_;
      } else if (ch == u',' && arg_depth_ == 0 && has_digit && !has_dot &&
                 pos_ + 3 < input_.size() && IsAsciiDigit(input_[pos_ + 1]) &&
                 IsAsciiDigit(input_[pos_ + 2]) &&
                 IsAsciiDigit(input_[pos_ + 3]) &&
                 !(pos_ + 4 < input_.size() &&
                   IsAsciiDigit(input_[pos_ + 4]))) {
        ++pos_;
      } else {
        break;
      }
    }
    if (!has_digit) {
      return false;
    }
    bool ok = false;
    double parsed = num_str.toDouble(&ok);
    if (!ok) {
      return false;
    }
    *out = parsed;
    return true;
  }

  QStringView input_;
  qsizetype pos_ = 0;
  int depth_ = 0;
  int arg_depth_ = 0;
  bool saw_operator_or_func_ = false;
  bool saw_radix_literal_ = false;
};

enum class UnitCategory {
  kTemp,
  kLength,
  kMass,
  kData,
  kVolume,
  kTime,
};

struct UnitSpec {
  const char* name;
  const char* display;
  UnitCategory category;
  double factor_to_base;
};

constexpr UnitSpec kUnits[] = {
    {"c", "°C", UnitCategory::kTemp, 1.0},
    {"celsius", "°C", UnitCategory::kTemp, 1.0},
    {"f", "°F", UnitCategory::kTemp, 1.0},
    {"fahrenheit", "°F", UnitCategory::kTemp, 1.0},
    {"k", "K", UnitCategory::kTemp, 1.0},
    {"kelvin", "K", UnitCategory::kTemp, 1.0},
    {"mm", "mm", UnitCategory::kLength, 0.001},
    {"cm", "cm", UnitCategory::kLength, 0.01},
    {"m", "m", UnitCategory::kLength, 1.0},
    {"meter", "m", UnitCategory::kLength, 1.0},
    {"meters", "m", UnitCategory::kLength, 1.0},
    {"km", "km", UnitCategory::kLength, 1000.0},
    {"in", "in", UnitCategory::kLength, 0.0254},
    {"inch", "in", UnitCategory::kLength, 0.0254},
    {"inches", "in", UnitCategory::kLength, 0.0254},
    {"ft", "ft", UnitCategory::kLength, 0.3048},
    {"foot", "ft", UnitCategory::kLength, 0.3048},
    {"feet", "ft", UnitCategory::kLength, 0.3048},
    {"yd", "yd", UnitCategory::kLength, 0.9144},
    {"yard", "yd", UnitCategory::kLength, 0.9144},
    {"yards", "yd", UnitCategory::kLength, 0.9144},
    {"mi", "mi", UnitCategory::kLength, 1609.344},
    {"mile", "mi", UnitCategory::kLength, 1609.344},
    {"miles", "mi", UnitCategory::kLength, 1609.344},
    {"g", "g", UnitCategory::kMass, 1.0},
    {"gram", "g", UnitCategory::kMass, 1.0},
    {"grams", "g", UnitCategory::kMass, 1.0},
    {"kg", "kg", UnitCategory::kMass, 1000.0},
    {"oz", "oz", UnitCategory::kMass, 28.349523125},
    {"lb", "lb", UnitCategory::kMass, 453.59237},
    {"lbs", "lb", UnitCategory::kMass, 453.59237},
    {"pound", "lb", UnitCategory::kMass, 453.59237},
    {"pounds", "lb", UnitCategory::kMass, 453.59237},
    {"b", "B", UnitCategory::kData, 1.0},
    {"byte", "B", UnitCategory::kData, 1.0},
    {"bytes", "B", UnitCategory::kData, 1.0},
    {"kb", "KB", UnitCategory::kData, 1024.0},
    {"mb", "MB", UnitCategory::kData, 1024.0 * 1024.0},
    {"gb", "GB", UnitCategory::kData, 1024.0 * 1024.0 * 1024.0},
    {"tb", "TB", UnitCategory::kData, 1024.0 * 1024.0 * 1024.0 * 1024.0},
    {"ml", "mL", UnitCategory::kVolume, 1.0},
    {"l", "L", UnitCategory::kVolume, 1000.0},
    {"liter", "L", UnitCategory::kVolume, 1000.0},
    {"liters", "L", UnitCategory::kVolume, 1000.0},
    {"floz", "fl oz", UnitCategory::kVolume, 29.5735295625},
    {"cup", "cup", UnitCategory::kVolume, 236.5882365},
    {"cups", "cups", UnitCategory::kVolume, 236.5882365},
    {"gal", "gal", UnitCategory::kVolume, 3785.411784},
    {"gallon", "gal", UnitCategory::kVolume, 3785.411784},
    {"gallons", "gal", UnitCategory::kVolume, 3785.411784},
    {"s", "s", UnitCategory::kTime, 1.0},
    {"sec", "s", UnitCategory::kTime, 1.0},
    {"secs", "s", UnitCategory::kTime, 1.0},
    {"second", "s", UnitCategory::kTime, 1.0},
    {"seconds", "s", UnitCategory::kTime, 1.0},
    {"min", "min", UnitCategory::kTime, 60.0},
    {"mins", "min", UnitCategory::kTime, 60.0},
    {"minute", "min", UnitCategory::kTime, 60.0},
    {"minutes", "min", UnitCategory::kTime, 60.0},
    {"h", "h", UnitCategory::kTime, 3600.0},
    {"hr", "h", UnitCategory::kTime, 3600.0},
    {"hrs", "h", UnitCategory::kTime, 3600.0},
    {"hour", "h", UnitCategory::kTime, 3600.0},
    {"hours", "h", UnitCategory::kTime, 3600.0},
    {"d", "d", UnitCategory::kTime, 86400.0},
    {"day", "d", UnitCategory::kTime, 86400.0},
    {"days", "d", UnitCategory::kTime, 86400.0},
};

const UnitSpec* FindUnit(const QString& name) {
  QString lower = name.toLower();
  for (const auto& spec : kUnits) {
    if (lower == QLatin1StringView(spec.name)) {
      return &spec;
    }
  }
  return nullptr;
}

double ConvertTemp(double value, QStringView from_name, QStringView to_name) {
  auto to_celsius = [](double v, QChar u) {
    if (u == u'c') return v;
    if (u == u'f') return (v - 32.0) * 5.0 / 9.0;
    return v - 273.15;
  };
  double c = to_celsius(value, from_name[0].toLower());
  QChar t = to_name[0].toLower();
  if (t == u'c') return c;
  if (t == u'f') return c * 9.0 / 5.0 + 32.0;
  return c + 273.15;
}

std::optional<CalcAnswer> TryParseColor(const QString& raw) {
  QString s = raw.trimmed();
  if (s.isEmpty()) return std::nullopt;

  int r = 0, g = 0, b = 0;
  bool matched = false;

  if (s.startsWith(u'#')) {
    QString hex = s.mid(1);
    auto is_hex = [](QChar c) {
      char16_t u = c.unicode();
      return (u >= u'0' && u <= u'9') || (u >= u'a' && u <= u'f') ||
             (u >= u'A' && u <= u'F');
    };
    if (std::all_of(hex.begin(), hex.end(), is_hex)) {
      if (hex.size() == 3) {
        r = QString(2, hex[0]).toInt(nullptr, 16);
        g = QString(2, hex[1]).toInt(nullptr, 16);
        b = QString(2, hex[2]).toInt(nullptr, 16);
        matched = true;
      } else if (hex.size() == 6) {
        r = hex.mid(0, 2).toInt(nullptr, 16);
        g = hex.mid(2, 2).toInt(nullptr, 16);
        b = hex.mid(4, 2).toInt(nullptr, 16);
        matched = true;
      }
    }
  } else {
    static const QRegularExpression rgb_re(
        R"(^rgb\(\s*(\d{1,3})\s*,\s*(\d{1,3})\s*,\s*(\d{1,3})\s*\)$)",
        QRegularExpression::CaseInsensitiveOption);
    QRegularExpressionMatch m = rgb_re.match(s);
    if (m.hasMatch()) {
      int pr = m.captured(1).toInt();
      int pg = m.captured(2).toInt();
      int pb = m.captured(3).toInt();
      if (pr <= 255 && pg <= 255 && pb <= 255) {
        r = pr;
        g = pg;
        b = pb;
        matched = true;
      }
    }
  }

  if (!matched) {
    return std::nullopt;
  }

  QString hex_out = QString("#%1%2%3")
                        .arg(r, 2, 16, QLatin1Char('0'))
                        .arg(g, 2, 16, QLatin1Char('0'))
                        .arg(b, 2, 16, QLatin1Char('0'));

  double rf = r / 255.0;
  double gf = g / 255.0;
  double bf = b / 255.0;
  double cmax = std::max({rf, gf, bf});
  double cmin = std::min({rf, gf, bf});
  double delta = cmax - cmin;
  double l = (cmax + cmin) / 2.0;
  double sat = (delta > 1e-6) ? delta / (1.0 - std::abs(2.0 * l - 1.0)) : 0.0;
  double hue = 0.0;
  if (delta > 1e-6) {
    if (cmax == rf) {
      hue = 60.0 * std::fmod((gf - bf) / delta + 6.0, 6.0);
    } else if (cmax == gf) {
      hue = 60.0 * ((bf - rf) / delta + 2.0);
    } else {
      hue = 60.0 * ((rf - gf) / delta + 4.0);
    }
  }

  QString sub = QString("rgb(%1, %2, %3)  ·  hsl(%4, %5%, %6%)")
                    .arg(r)
                    .arg(g)
                    .arg(b)
                    .arg(qRound(hue))
                    .arg(qRound(sat * 100.0))
                    .arg(qRound(l * 100.0));

  return CalcAnswer{hex_out, sub, hex_out, hex_out};
}

std::optional<CalcAnswer> TryConversion(const QString& raw) {
  QString lower = raw.toLower();
  qsizetype split_pos = -1;
  qsizetype sep_len = 0;

  for (const QString& sep : {QStringLiteral(" to "), QStringLiteral(" in ")}) {
    qsizetype pos = lower.lastIndexOf(sep);
    if (pos >= 0) {
      split_pos = pos;
      sep_len = sep.size();
      break;
    }
  }
  if (split_pos < 0) {
    return std::nullopt;
  }

  QString lhs = raw.left(split_pos).trimmed();
  QString rhs = lower.mid(split_pos + sep_len).trimmed();
  if (lhs.isEmpty() || rhs.isEmpty()) {
    return std::nullopt;
  }

  if (rhs == "hex" || rhs == "bin" || rhs == "dec") {
    quint64 ival = 0;
    if (std::optional<quint64> exact = TryParseExactUint64(lhs)) {
      ival = *exact;
    } else {
      double val = 0.0;
      ExprParser parser(lhs);
      if (!parser.Parse(&val)) {
        return std::nullopt;
      }
      const double rounded = std::round(val);
      if (rounded < 0.0 || rounded >= 18446744073709551616.0) {
        return std::nullopt;
      }
      ival = static_cast<quint64>(rounded);
    }
    QString out;
    if (rhs == "hex") {
      out = "0x" + QString::number(ival, 16);
    } else if (rhs == "bin") {
      out = "0b" + QString::number(ival, 2);
    } else {
      out = QString::number(ival);
    }
    return CalcAnswer{out, lhs + " in " + rhs, out, {}};
  }

  const UnitSpec* to_unit = FindUnit(rhs);
  if (!to_unit) {
    return std::nullopt;
  }

  qsizetype unit_start = lhs.size();
  while (unit_start > 0 && lhs[unit_start - 1].isLetter()) {
    --unit_start;
  }
  if (unit_start == lhs.size()) {
    return std::nullopt;
  }
  const QString from_unit_str = lhs.mid(unit_start);
  const UnitSpec* from_unit = FindUnit(from_unit_str);
  if (!from_unit || from_unit->category != to_unit->category) {
    return std::nullopt;
  }

  QString expr_str = lhs.left(unit_start).trimmed();
  if (expr_str.isEmpty()) {
    return std::nullopt;
  }
  double val = 0.0;
  ExprParser parser(expr_str);
  if (!parser.Parse(&val)) {
    return std::nullopt;
  }

  double converted = 0.0;
  if (from_unit->category == UnitCategory::kTemp) {
    converted = ConvertTemp(val, QString::fromLatin1(from_unit->name),
                            QString::fromLatin1(to_unit->name));
  } else {
    converted = (val * from_unit->factor_to_base) / to_unit->factor_to_base;
  }

  QString formatted = FormatNumber(converted);
  if (formatted.isEmpty()) {
    return std::nullopt;
  }

  QString display = formatted + " " + QString::fromUtf8(to_unit->display);
  QString subtitle = FormatNumber(val) + " " +
                     QString::fromUtf8(from_unit->display) + " = " + display;
  return CalcAnswer{display, subtitle, display, {}};
}

}  // namespace

std::optional<CalcAnswer> EvaluateCalculator(QStringView query) {
  QString trimmed = query.trimmed().toString();
  if (trimmed.isEmpty()) {
    return std::nullopt;
  }

  bool forced_calc = false;
  if (trimmed.startsWith(u'=')) {
    forced_calc = true;
    trimmed = trimmed.mid(1).trimmed();
    if (trimmed.isEmpty()) {
      return std::nullopt;
    }
  }

  if (auto color = TryParseColor(trimmed)) {
    return color;
  }
  if (auto conv = TryConversion(trimmed)) {
    return conv;
  }

  double val = 0.0;
  ExprParser parser(trimmed);
  if (!parser.Parse(&val)) {
    return std::nullopt;
  }

  if (!forced_calc && !parser.saw_operator_or_func() &&
      !parser.saw_radix_literal()) {
    return std::nullopt;
  }

  QString formatted = FormatNumber(val);
  if (formatted.isEmpty()) {
    return std::nullopt;
  }

  QString subtitle = trimmed + " = " + formatted;
  if (parser.saw_radix_literal()) {
    if (std::optional<quint64> exact = TryParseExactUint64(trimmed)) {
      formatted = QString::number(*exact);
      subtitle = QString("dec %1  ·  0x%2")
                     .arg(*exact)
                     .arg(QString::number(*exact, 16));
    } else {
      const double rounded = std::round(val);
      if (rounded >= 0.0 && rounded < 18446744073709551616.0 &&
          std::abs(val - rounded) < 1e-9) {
        quint64 ival = static_cast<quint64>(rounded);
        subtitle =
            QString("dec %1  ·  0x%2").arg(ival).arg(QString::number(ival, 16));
      }
    }
  }

  return CalcAnswer{formatted, subtitle, formatted, {}};
}

}  // namespace launchy
