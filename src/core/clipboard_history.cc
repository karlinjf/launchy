#include "core/clipboard_history.h"

#include <algorithm>

namespace launchy {
namespace {

constexpr qsizetype kMaxRecordedChars = 65536;
constexpr qsizetype kMaxTitleChars = 90;
constexpr qsizetype kMaxTitleScanChars = 256;

QString SafeLeft(const QString& s, qsizetype max_chars) {
  if (s.size() <= max_chars) {
    return s;
  }
  qsizetype cut = max_chars;
  if (cut > 0 && s[cut - 1].isHighSurrogate()) {
    --cut;
  }
  return s.left(cut);
}

QString MakeSingleLineTitle(const QString& text) {
  QString single;
  single.reserve(std::min<qsizetype>(text.size(), kMaxTitleChars + 1));
  bool pending_space = false;
  const qsizetype limit = std::min<qsizetype>(text.size(), kMaxTitleScanChars);
  for (qsizetype i = 0; i < limit; ++i) {
    const QChar ch = text[i];
    if (ch.isSpace()) {
      if (!single.isEmpty()) {
        pending_space = true;
      }
      continue;
    }
    if (pending_space) {
      single.append(u' ');
      pending_space = false;
      if (single.size() > kMaxTitleChars) {
        break;
      }
    }
    single.append(ch);
    if (single.size() > kMaxTitleChars) {
      break;
    }
  }
  if (single.size() > kMaxTitleChars) {
    return SafeLeft(single, kMaxTitleChars - 1) + QStringLiteral("…");
  }
  return single;
}

bool ContainsPemPrivateKey(QStringView text) {
  constexpr QLatin1StringView kBegin("-----BEGIN ");
  constexpr QLatin1StringView kEnd(" PRIVATE KEY-----");
  qsizetype pos = 0;
  while ((pos = text.indexOf(kBegin, pos)) >= 0) {
    const qsizetype line_end = text.indexOf(u'\n', pos);
    const QStringView header =
        (line_end >= 0) ? text.mid(pos, line_end - pos) : text.mid(pos);
    if (header.contains(kEnd)) {
      return true;
    }
    pos += kBegin.size();
  }
  return false;
}

void SecureWipeString(QString& s) {
  if (s.isEmpty()) {
    return;
  }
  s.detach();
  static_assert(sizeof(QChar) == sizeof(char16_t));
  volatile char16_t* ptr = reinterpret_cast<volatile char16_t*>(s.data());
  for (qsizetype i = 0; i < s.size(); ++i) {
    ptr[i] = 0;
  }
  s.clear();
}

QString FormatRelativeTime(int64_t age_secs) {
  if (age_secs < 0) age_secs = 0;
  if (age_secs < 10) return QStringLiteral("Just now");
  if (age_secs < 60) return QString("%1s ago").arg(age_secs);
  const int64_t mins = age_secs / 60;
  if (mins < 60) return QString("%1m ago").arg(mins);
  const int64_t hrs = mins / 60;
  if (hrs < 24) return QString("%1h ago").arg(hrs);
  return QString("%1d ago").arg(hrs / 24);
}

}  // namespace

ClipboardHistory::ClipboardHistory(int max_entries)
    : max_entries_(std::clamp(max_entries, 10, 200)) {}

ClipboardHistory::~ClipboardHistory() { Clear(); }

bool ClipboardHistory::Record(QStringView text, int64_t now_epoch) {
  if (text.isEmpty() || text.size() > kMaxRecordedChars) {
    return false;
  }
  if (ContainsPemPrivateKey(text)) {
    return false;
  }
  const QString str = text.toString();
  if (str.trimmed().isEmpty()) {
    return false;
  }

  for (qsizetype i = 0; i < entries_.size(); ++i) {
    if (entries_[i].text == str) {
      ClipboardEntry existing = entries_.takeAt(i);
      existing.copied_epoch = now_epoch;
      entries_.prepend(std::move(existing));
      return true;
    }
  }

  ClipboardEntry entry;
  entry.id = QString("clip:%1").arg(next_seq_++);
  entry.text = str;
  entry.copied_epoch = now_epoch;
  entries_.prepend(std::move(entry));

  if (entries_.size() > max_entries_) {
    for (qsizetype i = max_entries_; i < entries_.size(); ++i) {
      SecureWipeString(entries_[i].text);
    }
    entries_.resize(max_entries_);
  }
  return true;
}

bool ClipboardHistory::RemoveById(const QString& item_id) {
  for (qsizetype i = 0; i < entries_.size(); ++i) {
    if (entries_[i].id == item_id) {
      SecureWipeString(entries_[i].text);
      entries_.removeAt(i);
      return true;
    }
  }
  return false;
}

void ClipboardHistory::Clear() {
  for (ClipboardEntry& e : entries_) {
    SecureWipeString(e.text);
  }
  entries_.clear();
}

void ClipboardHistory::SetMaxEntries(int max_entries) {
  max_entries_ = std::clamp(max_entries, 10, 200);
  if (entries_.size() > max_entries_) {
    for (qsizetype i = max_entries_; i < entries_.size(); ++i) {
      SecureWipeString(entries_[i].text);
    }
    entries_.resize(max_entries_);
  }
}

QList<CatalogItem> ClipboardHistory::ToCatalogItems(int64_t now_epoch) const {
  QList<CatalogItem> out;
  out.reserve(entries_.size());
  for (const ClipboardEntry& e : entries_) {
    const qsizetype line_count = e.text.count(u'\n') + 1;
    const QString age = FormatRelativeTime(now_epoch - e.copied_epoch);
    const QString stats =
        line_count > 1 ? QString("%1 · %2 lines · %3 chars")
                             .arg(age)
                             .arg(line_count)
                             .arg(e.text.size())
                       : QString("%1 · %2 chars").arg(age).arg(e.text.size());

    CatalogItem item;
    item.id = e.id;
    item.title = MakeSingleLineTitle(e.text);
    item.subtitle = stats;
    item.keywords = SafeLeft(e.text, 512);
    item.target = e.text;
    item.copy_text = e.text;
    item.icon_name = QStringLiteral("builtin:clipboard");
    item.kind = ItemKind::kClipboard;
    item.actions = {
        {"copy_clipboard", "Copy to Clipboard", "Enter", false},
        {"delete_clipboard", "Remove from History", "Shift+Del", true},
    };
    out.append(std::move(item));
  }
  return out;
}

}  // namespace launchy
