#include "platform/linux/recent_files_parser.h"

#ifndef Q_OS_WIN
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#endif

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QUrl>
#include <QXmlStreamReader>
#include <algorithm>

namespace launchy {
namespace {

struct RecentEntry {
  QString path;
  qint64 timestamp = 0;
};

const QList<ItemAction>& SharedRecentFileActions(bool is_dir) {
  static const QList<ItemAction> dir_actions = {
      {"open_file", "Open Folder", "Enter", false},
      {"reveal_file", "Open Containing Folder", "Ctrl+Enter", false},
      {"copy_path", "Copy Path", "Ctrl+C", false},
      {"open_terminal", "Open in Terminal", "", false},
      {"move_to_trash", "Move to Trash", "", true},
  };
  static const QList<ItemAction> file_actions = {
      {"open_file", "Open File", "Enter", false},
      {"reveal_file", "Open Containing Folder", "Ctrl+Enter", false},
      {"copy_path", "Copy Path", "Ctrl+C", false},
      {"open_terminal", "Open in Terminal", "", false},
      {"move_to_trash", "Move to Trash", "", true},
  };
  return is_dir ? dir_actions : file_actions;
}

const QString& SharedActionPlaceholder() {
  static const QString placeholder = QStringLiteral("Action...");
  return placeholder;
}

qint64 ParseIsoEpoch(const QString& iso) {
  if (iso.isEmpty()) return 0;
  QDateTime dt = QDateTime::fromString(iso, Qt::ISODate);
  return dt.isValid() ? dt.toSecsSinceEpoch() : 0;
}

}  // namespace

QList<CatalogItem> ParseRecentlyUsedXbel(
    QStringView xml_content,
    const std::function<bool(const QString&)>& exists_fn, int max_items) {
  QList<RecentEntry> entries;
  QSet<QString> seen_paths;

  QXmlStreamReader xml(xml_content);
  while (!xml.atEnd()) {
    xml.readNext();
    if (xml.isStartElement() && xml.name() == QLatin1StringView("bookmark")) {
      const QXmlStreamAttributes attrs = xml.attributes();
      const QString href = attrs.value("href").toString();
      if (!href.startsWith("file://")) {
        continue;
      }
      QString local_path = QUrl(href).toLocalFile();
      if (local_path.isEmpty() || seen_paths.contains(local_path)) {
        continue;
      }
      if (exists_fn && !exists_fn(local_path)) {
        continue;
      }
      seen_paths.insert(local_path);

      qint64 ts = std::max(ParseIsoEpoch(attrs.value("visited").toString()),
                           ParseIsoEpoch(attrs.value("modified").toString()));
      if (ts == 0) {
        ts = ParseIsoEpoch(attrs.value("added").toString());
      }
      entries.append(RecentEntry{local_path, ts});
    }
  }

  std::sort(entries.begin(), entries.end(),
            [](const RecentEntry& a, const RecentEntry& b) {
              return a.timestamp > b.timestamp;
            });

  if (max_items > 0 && entries.size() > max_items) {
    entries.resize(max_items);
  }

  QList<CatalogItem> out;
  out.reserve(entries.size());
  for (const RecentEntry& entry : entries) {
    QFileInfo info(entry.path);
    const bool is_dir = info.exists() && info.isDir();
    QString title = info.fileName();
    if (title.isEmpty()) title = entry.path;

    CatalogItem item;
    item.id = "recent:" + entry.path;
    item.title = title;
    item.subtitle = entry.path;
    item.keywords = info.absolutePath();
    item.target = entry.path;
    item.copy_text = entry.path;
    item.icon_name = "mime:" + entry.path;
    item.kind = is_dir ? ItemKind::kDirectory : ItemKind::kFile;
    item.supports_tab_chain = true;
    item.tab_placeholder = is_dir ? ("Browse " + title + "...")
                                  : SharedActionPlaceholder();
    item.actions = SharedRecentFileActions(is_dir);
    out.append(std::move(item));
  }
  return out;
}

QList<CatalogItem> ParseRecentlyUsedXbelFile(const QString& file_path,
                                             int max_items) {
  constexpr qint64 kMaxXbelBytes = 10LL * 1024 * 1024;
  QByteArray raw;
#ifdef Q_OS_WIN
  const QFileInfo info(file_path);
  if (!info.isFile() || info.size() > kMaxXbelBytes) {
    return {};
  }
  QFile file(file_path);
  if (!file.open(QIODevice::ReadOnly)) {
    return {};
  }
  raw = file.read(kMaxXbelBytes + 1);
  if (raw.size() > kMaxXbelBytes) {
    return {};
  }
#else
  const QByteArray encoded = QFile::encodeName(file_path);
  const int fd = ::open(encoded.constData(), O_RDONLY | O_NONBLOCK);
  if (fd < 0) {
    return {};
  }
  struct stat st {};
  if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
      st.st_size > kMaxXbelBytes) {
    ::close(fd);
    return {};
  }
  char buf[16384];
  while (raw.size() <= kMaxXbelBytes) {
    const ssize_t n = ::read(fd, buf, sizeof(buf));
    if (n > 0) {
      raw.append(buf, static_cast<qsizetype>(n));
    } else if (n == 0) {
      break;
    } else if (errno == EINTR) {
      continue;
    } else {
      ::close(fd);
      return {};
    }
  }
  ::close(fd);
  if (raw.size() > kMaxXbelBytes) {
    return {};
  }
#endif
  QString content = QString::fromUtf8(raw);
  return ParseRecentlyUsedXbel(
      content, [](const QString& path) { return QFileInfo::exists(path); },
      max_items);
}

}  // namespace launchy
