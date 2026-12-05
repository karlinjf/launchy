#ifndef LAUNCHY_CORE_TIME_DATE_H_
#define LAUNCHY_CORE_TIME_DATE_H_

#include <QString>
#include <QStringView>
#include <cstdint>
#include <optional>

namespace launchy {

struct TimeDateAnswer {
  QString title;
  QString subtitle;
  QString copy_text;
};

std::optional<TimeDateAnswer> EvaluateTimeDate(QStringView query,
                                               int64_t now_epoch);

}  // namespace launchy

#endif  // LAUNCHY_CORE_TIME_DATE_H_
