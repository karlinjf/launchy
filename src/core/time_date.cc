#include "core/time_date.h"

#include <QDate>
#include <QDateTime>
#include <QLocale>
#include <QRegularExpression>
#include <QTime>
#include <QTimeZone>
#include <array>

namespace launchy {
namespace {

struct ZoneAlias {
  const char* key;
  const char* iana_id;
  int fixed_offset_secs;  // Used only when iana_id == nullptr.
  const char* label;
};

constexpr int kNoFixed = 0;

constexpr ZoneAlias kZoneAliases[] = {
    // Standard / fixed abbreviations & generic US/EU zones
    {"utc", "UTC", kNoFixed, "UTC"},
    {"gmt", "UTC", kNoFixed, "GMT"},
    {"z", "UTC", kNoFixed, "UTC"},
    {"et", "America/New_York", kNoFixed, "Eastern Time"},
    {"eastern", "America/New_York", kNoFixed, "Eastern Time"},
    {"est", nullptr, -5 * 3600, "EST (UTC-5)"},
    {"edt", nullptr, -4 * 3600, "EDT (UTC-4)"},
    {"ct", "America/Chicago", kNoFixed, "Central Time"},
    {"central", "America/Chicago", kNoFixed, "Central Time"},
    {"cst", nullptr, -6 * 3600, "CST (UTC-6)"},
    {"cdt", nullptr, -5 * 3600, "CDT (UTC-5)"},
    {"mt", "America/Denver", kNoFixed, "Mountain Time"},
    {"mountain", "America/Denver", kNoFixed, "Mountain Time"},
    {"mst", nullptr, -7 * 3600, "MST (UTC-7)"},
    {"mdt", nullptr, -6 * 3600, "MDT (UTC-6)"},
    {"pt", "America/Los_Angeles", kNoFixed, "Pacific Time"},
    {"pacific", "America/Los_Angeles", kNoFixed, "Pacific Time"},
    {"pst", nullptr, -8 * 3600, "PST (UTC-8)"},
    {"pdt", nullptr, -7 * 3600, "PDT (UTC-7)"},
    {"bst", nullptr, 1 * 3600, "BST (UTC+1)"},
    {"cet", nullptr, 1 * 3600, "CET (UTC+1)"},
    {"cest", nullptr, 2 * 3600, "CEST (UTC+2)"},
    {"ist", "Asia/Kolkata", kNoFixed, "IST (India)"},
    {"jst", "Asia/Tokyo", kNoFixed, "JST (Japan)"},
    {"kst", "Asia/Seoul", kNoFixed, "KST (Korea)"},
    {"aest", nullptr, 10 * 3600, "AEST (UTC+10)"},
    {"aedt", nullptr, 11 * 3600, "AEDT (UTC+11)"},

    // Major cities / countries
    {"new york", "America/New_York", kNoFixed, "New York"},
    {"nyc", "America/New_York", kNoFixed, "New York"},
    {"ny", "America/New_York", kNoFixed, "New York"},
    {"boston", "America/New_York", kNoFixed, "Boston"},
    {"miami", "America/New_York", kNoFixed, "Miami"},
    {"toronto", "America/Toronto", kNoFixed, "Toronto"},
    {"montreal", "America/Toronto", kNoFixed, "Montreal"},
    {"chicago", "America/Chicago", kNoFixed, "Chicago"},
    {"austin", "America/Chicago", kNoFixed, "Austin"},
    {"dallas", "America/Chicago", kNoFixed, "Dallas"},
    {"denver", "America/Denver", kNoFixed, "Denver"},
    {"phoenix", "America/Phoenix", kNoFixed, "Phoenix"},
    {"san francisco", "America/Los_Angeles", kNoFixed, "San Francisco"},
    {"sf", "America/Los_Angeles", kNoFixed, "San Francisco"},
    {"los angeles", "America/Los_Angeles", kNoFixed, "Los Angeles"},
    {"la", "America/Los_Angeles", kNoFixed, "Los Angeles"},
    {"seattle", "America/Los_Angeles", kNoFixed, "Seattle"},
    {"vancouver", "America/Vancouver", kNoFixed, "Vancouver"},
    {"honolulu", "Pacific/Honolulu", kNoFixed, "Honolulu"},
    {"hawaii", "Pacific/Honolulu", kNoFixed, "Hawaii"},
    {"anchorage", "America/Anchorage", kNoFixed, "Anchorage"},
    {"mexico city", "America/Mexico_City", kNoFixed, "Mexico City"},
    {"sao paulo", "America/Sao_Paulo", kNoFixed, "São Paulo"},
    {"buenos aires", "America/Argentina/Buenos_Aires", kNoFixed,
     "Buenos Aires"},

    {"london", "Europe/London", kNoFixed, "London"},
    {"uk", "Europe/London", kNoFixed, "London"},
    {"dublin", "Europe/Dublin", kNoFixed, "Dublin"},
    {"lisbon", "Europe/Lisbon", kNoFixed, "Lisbon"},
    {"paris", "Europe/Paris", kNoFixed, "Paris"},
    {"berlin", "Europe/Berlin", kNoFixed, "Berlin"},
    {"munich", "Europe/Berlin", kNoFixed, "Munich"},
    {"amsterdam", "Europe/Amsterdam", kNoFixed, "Amsterdam"},
    {"madrid", "Europe/Madrid", kNoFixed, "Madrid"},
    {"rome", "Europe/Rome", kNoFixed, "Rome"},
    {"zurich", "Europe/Zurich", kNoFixed, "Zurich"},
    {"stockholm", "Europe/Stockholm", kNoFixed, "Stockholm"},
    {"warsaw", "Europe/Warsaw", kNoFixed, "Warsaw"},
    {"athens", "Europe/Athens", kNoFixed, "Athens"},
    {"istanbul", "Europe/Istanbul", kNoFixed, "Istanbul"},

    {"dubai", "Asia/Dubai", kNoFixed, "Dubai"},
    {"mumbai", "Asia/Kolkata", kNoFixed, "Mumbai"},
    {"delhi", "Asia/Kolkata", kNoFixed, "Delhi"},
    {"bangalore", "Asia/Kolkata", kNoFixed, "Bangalore"},
    {"india", "Asia/Kolkata", kNoFixed, "India"},
    {"bangkok", "Asia/Bangkok", kNoFixed, "Bangkok"},
    {"singapore", "Asia/Singapore", kNoFixed, "Singapore"},
    {"hong kong", "Asia/Hong_Kong", kNoFixed, "Hong Kong"},
    {"shanghai", "Asia/Shanghai", kNoFixed, "Shanghai"},
    {"beijing", "Asia/Shanghai", kNoFixed, "Beijing"},
    {"china", "Asia/Shanghai", kNoFixed, "China"},
    {"taipei", "Asia/Taipei", kNoFixed, "Taipei"},
    {"seoul", "Asia/Seoul", kNoFixed, "Seoul"},
    {"tokyo", "Asia/Tokyo", kNoFixed, "Tokyo"},
    {"japan", "Asia/Tokyo", kNoFixed, "Japan"},
    {"sydney", "Australia/Sydney", kNoFixed, "Sydney"},
    {"melbourne", "Australia/Melbourne", kNoFixed, "Melbourne"},
    {"auckland", "Pacific/Auckland", kNoFixed, "Auckland"},
};

struct ResolvedZone {
  QTimeZone tz;
  QString label;
};

std::optional<ResolvedZone> ResolveZone(QStringView raw) {
  const QString cleaned = raw.trimmed().toString();
  if (cleaned.isEmpty()) return std::nullopt;
  const QString lower = cleaned.toLower();

  if (lower == QLatin1StringView("local") ||
      lower == QLatin1StringView("here")) {
    QTimeZone local = QTimeZone::systemTimeZone();
    return ResolvedZone{local,
                        local.abbreviation(QDateTime::currentDateTimeUtc())};
  }

  for (const auto& alias : kZoneAliases) {
    if (lower == QLatin1StringView(alias.key)) {
      QTimeZone tz =
          alias.iana_id
              ? QTimeZone(QByteArray(alias.iana_id))
              : QTimeZone::fromSecondsAheadOfUtc(alias.fixed_offset_secs);
      if (tz.isValid()) {
        return ResolvedZone{tz, QString::fromUtf8(alias.label)};
      }
    }
  }

  // Allow direct IANA IDs like "America/New_York" or "Europe/Paris"
  // (case-insensitive search over available IDs when '/' is present).
  if (cleaned.contains(u'/')) {
    QTimeZone direct(cleaned.toUtf8());
    if (direct.isValid() &&
        QTimeZone::availableTimeZoneIds().contains(cleaned.toUtf8())) {
      return ResolvedZone{direct, cleaned};
    }
    const QList<QByteArray> all_ids = QTimeZone::availableTimeZoneIds();
    for (const QByteArray& id : all_ids) {
      if (QString::fromLatin1(id).compare(cleaned, Qt::CaseInsensitive) == 0) {
        QTimeZone tz(id);
        if (tz.isValid()) {
          return ResolvedZone{tz, QString::fromLatin1(id)};
        }
      }
    }
  }
  return std::nullopt;
}

QString FormatZoneSuffix(const QDateTime& dt, const ResolvedZone& z) {
  const QString abbr = dt.timeZoneAbbreviation();
  const int off_mins = dt.offsetFromUtc() / 60;
  const int abs_mins = std::abs(off_mins);
  const QString sign =
      off_mins >= 0 ? QStringLiteral("+") : QStringLiteral("-");
  const QString utc_off = (abs_mins % 60 == 0)
                              ? QString("UTC%1%2").arg(sign).arg(abs_mins / 60)
                              : QString("UTC%1%2:%3")
                                    .arg(sign)
                                    .arg(abs_mins / 60)
                                    .arg(abs_mins % 60, 2, 10, QChar('0'));
  if (!abbr.isEmpty() && !abbr.startsWith(QStringLiteral("UTC"))) {
    return QString("%1 · %2 (%3)").arg(z.label, abbr, utc_off);
  }
  return QString("%1 (%2)").arg(z.label, utc_off);
}

std::optional<int> ParseMonthName(const QString& token) {
  const QString lower = token.trimmed().toLower();
  static constexpr std::array<const char*, 12> kShort = {
      "jan", "feb", "mar", "apr", "may", "jun",
      "jul", "aug", "sep", "oct", "nov", "dec"};
  static constexpr std::array<const char*, 12> kFull = {
      "january", "february", "march",     "april",   "may",      "june",
      "july",    "august",   "september", "october", "november", "december"};
  for (int i = 0; i < 12; ++i) {
    if (lower == QLatin1StringView(kShort[i]) ||
        lower == QLatin1StringView(kFull[i])) {
      return i + 1;
    }
  }
  if (lower == QLatin1StringView("sept")) return 9;
  return std::nullopt;
}

std::optional<QDate> ParseTargetDate(const QString& text, const QDate& ref,
                                     bool future_bias) {
  const QString s = text.trimmed();
  const QString lower = s.toLower();
  if (lower == QLatin1StringView("today")) return ref;
  if (lower == QLatin1StringView("tomorrow")) return ref.addDays(1);
  if (lower == QLatin1StringView("yesterday")) return ref.addDays(-1);

  static const QRegularExpression iso_re(
      QStringLiteral("^(\\d{4})-(\\d{1,2})-(\\d{1,2})$"));
  if (auto m = iso_re.match(s); m.hasMatch()) {
    QDate d(m.captured(1).toInt(), m.captured(2).toInt(),
            m.captured(3).toInt());
    if (d.isValid()) return d;
    return std::nullopt;
  }

  static const QRegularExpression mdy_re(
      QStringLiteral("^([a-zA-Z]+)\\s+(\\d{1,2})(?:,?\\s*(\\d{4}))?$"));
  if (auto m = mdy_re.match(s); m.hasMatch()) {
    std::optional<int> month = ParseMonthName(m.captured(1));
    if (!month.has_value()) return std::nullopt;
    const int day = m.captured(2).toInt();
    if (!m.captured(3).isEmpty()) {
      QDate d(m.captured(3).toInt(), *month, day);
      return d.isValid() ? std::optional<QDate>(d) : std::nullopt;
    }
    int year = ref.year();
    QDate d(year, *month, day);
    if (!d.isValid()) return std::nullopt;
    if (future_bias && d < ref) {
      d = QDate(year + 1, *month, day);
    } else if (!future_bias && d > ref) {
      d = QDate(year - 1, *month, day);
    }
    return d.isValid() ? std::optional<QDate>(d) : std::nullopt;
  }

  return std::nullopt;
}

std::optional<TimeDateAnswer> TryUnixTimestamp(const QString& trimmed,
                                               int64_t now_epoch) {
  const QString lower = trimmed.toLower();
  if (lower == QLatin1StringView("unix") ||
      lower == QLatin1StringView("epoch") ||
      lower == QLatin1StringView("timestamp")) {
    const QDateTime utc =
        QDateTime::fromSecsSinceEpoch(now_epoch, QTimeZone::utc());
    const QDateTime local =
        QDateTime::fromSecsSinceEpoch(now_epoch, QTimeZone::systemTimeZone());
    const QString sec_str = QString::number(now_epoch);
    return TimeDateAnswer{
        sec_str,
        QString("Unix epoch (seconds) · %1 UTC · %2 Local")
            .arg(utc.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                 local.toString(QStringLiteral("HH:mm:ss"))),
        sec_str};
  }

  int64_t raw_val = 0;
  bool is_ms = false;
  bool matched = false;

  static const QRegularExpression kw_ts_re(
      QStringLiteral("^(?:unix|epoch|timestamp|ts)\\s+(-?\\d{1,16})$"),
      QRegularExpression::CaseInsensitiveOption);
  if (auto m = kw_ts_re.match(trimmed); m.hasMatch()) {
    bool ok = false;
    raw_val = m.captured(1).toLongLong(&ok);
    if (ok) {
      matched = true;
      is_ms = std::abs(raw_val) >= 100000000000LL;
    }
  } else {
    static const QRegularExpression bare_10_re(QStringLiteral("^(\\d{10})$"));
    if (auto m2 = bare_10_re.match(trimmed); m2.hasMatch()) {
      bool ok = false;
      raw_val = m2.captured(1).toLongLong(&ok);
      if (ok && raw_val >= 1000000000LL && raw_val <= 2200000000LL) {
        matched = true;
      }
    }
  }

  if (!matched) return std::nullopt;

  const int64_t secs = is_ms ? (raw_val / 1000) : raw_val;
  const QDateTime utc = QDateTime::fromSecsSinceEpoch(secs, QTimeZone::utc());
  const QDateTime local =
      QDateTime::fromSecsSinceEpoch(secs, QTimeZone::systemTimeZone());
  if (!utc.isValid()) return std::nullopt;

  const QString iso = utc.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss'Z'"));
  const QString title = QLocale::c().toString(
      local, QStringLiteral("ddd, MMM d, yyyy h:mm:ss AP"));
  const QString sub =
      QString("%1%2 · %3")
          .arg(iso, is_ms ? QStringLiteral(" (ms)") : QString(),
               QString("Local %1").arg(local.timeZoneAbbreviation()));
  return TimeDateAnswer{title, sub, iso};
}

std::optional<TimeDateAnswer> TryDateMath(const QString& trimmed,
                                          int64_t now_epoch) {
  const QDate today =
      QDateTime::fromSecsSinceEpoch(now_epoch, QTimeZone::systemTimeZone())
          .date();
  const QString lower = trimmed.toLower();

  auto format_date_answer = [](const QDate& d, const QString& prefix) {
    const QString pretty =
        QLocale::c().toString(d, QStringLiteral("ddd, MMM d, yyyy"));
    const QString iso = d.toString(Qt::ISODate);
    const QString sub = prefix.isEmpty() ? QString("%1 · Day %2 of %3")
                                               .arg(iso)
                                               .arg(d.dayOfYear())
                                               .arg(d.year())
                                         : QString("%1 · %2").arg(prefix, iso);
    return TimeDateAnswer{pretty, sub, iso};
  };

  if (lower == QLatin1StringView("today")) {
    return format_date_answer(today, QString());
  }
  if (lower == QLatin1StringView("tomorrow")) {
    return format_date_answer(today.addDays(1), QStringLiteral("Tomorrow"));
  }
  if (lower == QLatin1StringView("yesterday")) {
    return format_date_answer(today.addDays(-1), QStringLiteral("Yesterday"));
  }

  static const QRegularExpression offset_re(
      QStringLiteral(
          "^(?:(in)\\s+)?(\\d{1,5})\\s+(day|days|week|weeks|month|months|year|"
          "years)(?:\\s+(from\\s+now|ago))?$"),
      QRegularExpression::CaseInsensitiveOption);
  if (auto m = offset_re.match(trimmed); m.hasMatch()) {
    const bool has_in = !m.captured(1).isEmpty();
    const QString tail = m.captured(4).toLower();
    if (!has_in && tail.isEmpty()) {
      return std::nullopt;
    }
    if (has_in && tail == QLatin1StringView("ago")) {
      return std::nullopt;
    }
    const int sign = (tail == QLatin1StringView("ago")) ? -1 : 1;
    const int n = m.captured(2).toInt();
    const QString unit = m.captured(3).toLower();
    QDate target = today;
    if (unit.startsWith(u'd')) {
      target = today.addDays(static_cast<qint64>(sign) * n);
    } else if (unit.startsWith(u'w')) {
      target = today.addDays(static_cast<qint64>(sign) * n * 7);
    } else if (unit.startsWith(u'm')) {
      if (n > 1200) return std::nullopt;
      target = today.addMonths(sign * n);
    } else if (unit.startsWith(u'y')) {
      if (n > 1000) return std::nullopt;
      target = today.addYears(sign * n);
    }
    if (!target.isValid()) return std::nullopt;
    return format_date_answer(target, trimmed);
  }

  static const QRegularExpression until_since_re(
      QStringLiteral("^days\\s+(until|since)\\s+(.+)$"),
      QRegularExpression::CaseInsensitiveOption);
  if (auto m = until_since_re.match(trimmed); m.hasMatch()) {
    const bool is_until = m.captured(1).compare(QLatin1StringView("until"),
                                                Qt::CaseInsensitive) == 0;
    std::optional<QDate> target =
        ParseTargetDate(m.captured(2), today, is_until);
    if (!target.has_value()) return std::nullopt;

    const qint64 diff =
        is_until ? today.daysTo(*target) : target->daysTo(today);
    const QString num = QString::number(diff);
    const QString unit =
        (std::abs(diff) == 1) ? QStringLiteral("day") : QStringLiteral("days");
    return TimeDateAnswer{
        QString("%1 %2").arg(num, unit),
        QString("%1 %2 (%3)")
            .arg(is_until ? QStringLiteral("Until") : QStringLiteral("Since"),
                 QLocale::c().toString(*target, QStringLiteral("MMM d, yyyy")),
                 target->toString(Qt::ISODate)),
        num};
  }

  return std::nullopt;
}

std::optional<TimeDateAnswer> TryCurrentTimeInZone(const QString& trimmed,
                                                   int64_t now_epoch) {
  static const QRegularExpression time_in_re(
      QStringLiteral("^(?:time|now)\\s+(?:in\\s+)?(.+)$"),
      QRegularExpression::CaseInsensitiveOption);
  auto m = time_in_re.match(trimmed);
  if (!m.hasMatch()) return std::nullopt;

  std::optional<ResolvedZone> zone = ResolveZone(m.captured(1));
  if (!zone.has_value()) return std::nullopt;

  const QDateTime dt = QDateTime::fromSecsSinceEpoch(now_epoch, zone->tz);
  if (!dt.isValid()) return std::nullopt;

  const QString time_str =
      QLocale::c().toString(dt.time(), QStringLiteral("h:mm AP"));
  const QString date_str =
      QLocale::c().toString(dt.date(), QStringLiteral("ddd, MMM d"));
  const QString title = QString("%1 · %2").arg(time_str, date_str);
  const QString sub = FormatZoneSuffix(dt, *zone);
  return TimeDateAnswer{title, sub, time_str};
}

std::optional<TimeDateAnswer> TryTimeConversion(const QString& trimmed,
                                                int64_t now_epoch) {
  static const QRegularExpression conv_re(
      QStringLiteral("^(\\d{1,2})(?::(\\d{2}))?\\s*(am|pm)?\\s+(.+?)\\s+"
                     "(?:in|to)\\s+(.+)$"),
      QRegularExpression::CaseInsensitiveOption);
  auto m = conv_re.match(trimmed);
  if (!m.hasMatch()) return std::nullopt;

  int hour = m.captured(1).toInt();
  const int minute = m.captured(2).isEmpty() ? 0 : m.captured(2).toInt();
  const QString ampm = m.captured(3).toLower();
  if (minute < 0 || minute > 59) return std::nullopt;

  if (!ampm.isEmpty()) {
    if (hour < 1 || hour > 12) return std::nullopt;
    if (ampm == QLatin1StringView("pm") && hour != 12) hour += 12;
    if (ampm == QLatin1StringView("am") && hour == 12) hour = 0;
  } else {
    if (hour < 0 || hour > 23) return std::nullopt;
  }

  std::optional<ResolvedZone> src = ResolveZone(m.captured(4));
  std::optional<ResolvedZone> dst = ResolveZone(m.captured(5));
  if (!src.has_value() || !dst.has_value()) return std::nullopt;

  const QDate src_today =
      QDateTime::fromSecsSinceEpoch(now_epoch, src->tz).date();
  const QDateTime src_dt(src_today, QTime(hour, minute, 0), src->tz);
  if (!src_dt.isValid()) return std::nullopt;

  const QDateTime dst_dt = src_dt.toTimeZone(dst->tz);
  const QString dst_time =
      QLocale::c().toString(dst_dt.time(), QStringLiteral("h:mm AP"));
  const QString src_time =
      QLocale::c().toString(src_dt.time(), QStringLiteral("h:mm AP"));

  const qint64 day_delta = src_dt.date().daysTo(dst_dt.date());
  QString day_note;
  if (day_delta == 1) {
    day_note = QStringLiteral(" (+1 day)");
  } else if (day_delta == -1) {
    day_note = QStringLiteral(" (-1 day)");
  } else if (day_delta != 0) {
    day_note = QString(" (%1%2 days)")
                   .arg(day_delta > 0 ? QStringLiteral("+") : QString())
                   .arg(day_delta);
  }

  const QString title = QString("%1 %2%3").arg(dst_time, dst->label, day_note);
  const QString sub =
      QString("%1 %2 → %3")
          .arg(src_time, src->label, FormatZoneSuffix(dst_dt, *dst));
  return TimeDateAnswer{title, sub, dst_time};
}

}  // namespace

std::optional<TimeDateAnswer> EvaluateTimeDate(QStringView query,
                                               int64_t now_epoch) {
  const QString trimmed = query.trimmed().toString();
  if (trimmed.isEmpty()) return std::nullopt;

  if (auto ts = TryUnixTimestamp(trimmed, now_epoch)) {
    return ts;
  }
  if (auto dm = TryDateMath(trimmed, now_epoch)) {
    return dm;
  }
  if (auto conv = TryTimeConversion(trimmed, now_epoch)) {
    return conv;
  }
  if (auto cur = TryCurrentTimeInZone(trimmed, now_epoch)) {
    return cur;
  }
  return std::nullopt;
}

}  // namespace launchy
