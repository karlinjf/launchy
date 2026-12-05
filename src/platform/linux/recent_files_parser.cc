#include "platform/linux/recent_files_parser.h"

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
    item.supports_tab_chain = is_dir;
    item.tab_placeholder = is_dir ? ("Browse " + title + "...") : QString();
    item.actions = {
        {"open_file", is_dir ? "Open Folder" : "Open File", "Enter", false},
        {"reveal_file", "Reveal in Files", "Ctrl+Enter", false},
        {"copy_path", "Copy Path", "Ctrl+C", false},
        {"open_terminal", "Open in Terminal", "", false},
        {"move_to_trash", "Move to Trash", "", true},
    };
    out.append(std::move(item));
  }
  return out;
}

QList<CatalogItem> ParseRecentlyUsedXbelFile(const QString& file_path,
                                             int max_items) {
  QFile file(file_path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    return {};
  }
  QString content = QString::fromUtf8(file.readAll());
  return ParseRecentlyUsedXbel(
      content, [](const QString& path) { return QFileInfo::exists(path); },
      max_items);
}

}  // namespace launchy
