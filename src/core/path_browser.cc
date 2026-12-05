#include "core/path_browser.h"

#include <QDir>
#include <QFileInfo>
#include <algorithm>

#include "core/fuzzy_matcher.h"

namespace launchy {
namespace {

QString ExpandHome(QString path) {
  if (path == "~") {
    return QDir::homePath();
  }
  if (path.startsWith("~/")) {
    return QDir::homePath() + path.mid(1);
  }
  return path;
}

CatalogItem MakePathItem(const QFileInfo& info) {
  const bool is_dir = info.isDir();
  const QString full_path = info.absoluteFilePath();
  const QString name = info.fileName().isEmpty() ? full_path : info.fileName();

  CatalogItem item;
  item.id = "path:" + full_path;
  item.title = name;
  item.subtitle = full_path;
  item.target = full_path;
  item.copy_text = full_path;
  item.icon_name = "mime:" + full_path;
  item.kind = is_dir ? ItemKind::kDirectory : ItemKind::kFile;
  item.supports_tab_chain = is_dir;
  item.tab_placeholder = is_dir ? ("Browse " + name + "...") : QString();
  item.actions = {
      {"open_file", is_dir ? "Open Folder" : "Open File", "Enter", false},
      {"reveal_file", "Reveal in Files", "Ctrl+Enter", false},
      {"copy_path", "Copy Path", "Ctrl+C", false},
      {"open_terminal", "Open in Terminal", "", false},
      {"move_to_trash", "Move to Trash", "", true},
  };
  return item;
}

}  // namespace

bool IsPathQuery(QStringView query) {
  QString trimmed = query.trimmed().toString();
  return trimmed == "~" || trimmed.startsWith("~/") || trimmed.startsWith('/');
}

QList<SearchResult> BrowsePathQuery(QStringView query, int max_results) {
  QString raw = ExpandHome(query.trimmed().toString());
  if (raw.isEmpty()) {
    return {};
  }

  QString dir_path;
  QString filter;
  if (raw.endsWith('/')) {
    dir_path = raw;
  } else {
    qsizetype slash = raw.lastIndexOf('/');
    if (slash < 0) {
      return {};
    }
    dir_path = (slash == 0) ? QStringLiteral("/") : raw.left(slash);
    filter = raw.mid(slash + 1);
  }

  QDir dir(dir_path);
  if (!dir.exists()) {
    return {};
  }

  QDir::Filters flags = QDir::AllEntries | QDir::NoDotAndDotDot;
  if (filter.startsWith('.')) {
    flags |= QDir::Hidden;
  }

  const QFileInfoList entries =
      dir.entryInfoList(flags, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);

  QList<SearchResult> results;
  for (const QFileInfo& info : entries) {
    const QString name = info.fileName();
    if (filter.isEmpty()) {
      results.append(SearchResult{MakePathItem(info),
                                  info.isDir() ? 100 : 50,
                                  {},
                                  QStringLiteral("Filesystem")});
    } else if (auto match = FuzzyMatchString(filter, name)) {
      int score = match->score + (info.isDir() ? 15 : 0);
      results.append(SearchResult{MakePathItem(info), score,
                                  std::move(match->positions),
                                  QStringLiteral("Filesystem")});
    }
  }

  if (!filter.isEmpty()) {
    std::sort(results.begin(), results.end(),
              [](const SearchResult& a, const SearchResult& b) {
                if (a.score != b.score) return a.score > b.score;
                return a.item.title < b.item.title;
              });
  }

  if (max_results > 0 && results.size() > max_results) {
    results.resize(max_results);
  }
  return results;
}

}  // namespace launchy
