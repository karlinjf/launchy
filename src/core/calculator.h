#ifndef LAUNCHY_CORE_CALCULATOR_H_
#define LAUNCHY_CORE_CALCULATOR_H_

#include <QString>
#include <QStringView>
#include <optional>

namespace launchy {

struct CalcAnswer {
  QString value;      // Primary formatted answer (e.g., "20 °C", "1440").
  QString subtitle;   // Explanation or alternate formats.
  QString copy_text;  // Clean value copied to clipboard on Enter.
  QString color_hex;  // Non-empty ("#rrggbb") for color answers.
};

// Evaluates arithmetic, unit conversions, base conversions, and colors safely
// without shell/eval execution. Returns std::nullopt if |query| is not a
// recognized calculation or conversion.
std::optional<CalcAnswer> EvaluateCalculator(QStringView query);

}  // namespace launchy

#endif  // LAUNCHY_CORE_CALCULATOR_H_
