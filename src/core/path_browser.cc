#include "core/path_browser.h"

#include <QDir>
#include <QFileInfo>
#include <algorithm>

#include "core/fuzzy_matcher.h"

namespace launchy {
namespace {

bool IsUncPath(QStringView s) {
  return s.size() >= 2 && (s[0] == u'/' || s[0] == u'\\') &&
         (s[1] == u'/' || s[1] == u'\\');
}

bool IsWindowsDrivePath(QStringView s) {
  return s.size() >= 3 &&
         ((s[0] >= u'A' && s[0] <= u'Z') || (s[0] >= u'a' && s[0] <= u'z')) &&
         s[1] == u':' && (s[2] == u'/' || s[2] == u'\\');
}

QString ExpandHome(const QString& path) {
  if (path == u"~") {
    QString home = QDir::homePath();
    if (!home.endsWith(u'/') && !home.endsWith(u'\\')) {
      home.append(u'/');
    }
    return home;
  }
  if (path.startsWith(QLatin1StringView("~/")) ||
      path.startsWith(QLatin1StringView("~\\"))) {
    return QDir::homePath() + QLatin1Char('/') + path.mid(2);
  }
  return path;
}

CatalogItem MakePathItem(const QFileInfo& info) {
  const bool is_dir = info.isDir();
  const QString clean_target = QDir::cleanPath(info.absoluteFilePath());
  const QString name =
      info.fileName().isEmpty() ? clean_target : info.fileName();

  CatalogItem item;
  item.id = QStringLiteral("file:") + clean_target;
  item.title = name;
  item.subtitle = clean_target;
  item.target = clean_target;
  item.copy_text = clean_target;
  item.icon_name = QStringLiteral("mime:") + clean_target;
  item.kind = is_dir ? ItemKind::kDirectory : ItemKind::kFile;
  item.supports_tab_chain = true;
  item.tab_placeholder = is_dir ? ("Browse " + name + "...")
                                : QStringLiteral("Action...");
  item.actions = {
      {"open_file", is_dir ? "Open Folder" : "Open File", "Enter", false},
  };
#ifdef Q_OS_WIN
  if (!is_dir) {
    const QString ext = info.suffix().toLower();
    if (ext == QLatin1StringView("lnk") || ext == QLatin1StringView("exe") ||
        ext == QLatin1StringView("bat") || ext == QLatin1StringView("cmd") ||
        ext == QLatin1StringView("com") || ext == QLatin1StringView("msi") ||
        ext == QLatin1StringView("msc") || ext == QLatin1StringView("ps1")) {
      item.actions.append(
          {"run_as_admin", "Run as Administrator", "Ctrl+Shift+Enter", false});
    }
  }
#endif
  item.actions.append(
      {"reveal_file", "Open Containing Folder", "Ctrl+Enter", false});
#ifdef Q_OS_WIN
  if (!is_dir &&
      info.suffix().compare(QLatin1StringView("lnk"), Qt::CaseInsensitive) ==
          0) {
    item.actions.append({"reveal_shortcut", "Open Shortcut Folder", "", false});
  }
#endif
  item.actions.append({"copy_path", "Copy Path", "Ctrl+C", false});
  item.actions.append({"open_terminal", "Open in Terminal", "", false});
  item.actions.append({"move_to_trash", "Move to Trash", "", true});
  return item;
}

}  // namespace

bool IsPathQuery(QStringView query) {
  const QString trimmed = query.trimmed().toString();
  if (trimmed.isEmpty() || IsUncPath(trimmed)) {
    return false;
  }
  return trimmed == u"~" || trimmed.startsWith(QLatin1StringView("~/")) ||
         trimmed.startsWith(QLatin1StringView("~\\")) ||
         trimmed.startsWith(u'/') || IsWindowsDrivePath(trimmed);
}

QList<SearchResult> BrowsePathQuery(QStringView query, int max_results) {
  if (max_results <= 0) {
    return {};
  }
  const QString trimmed = query.trimmed().toString();
  if (trimmed.isEmpty() || IsUncPath(trimmed)) {
    return {};
  }
  QString raw = ExpandHome(trimmed);
  if (raw.isEmpty() || IsUncPath(raw)) {
    return {};
  }
  raw.replace(u'\\', u'/');

  QString dir_path;
  QString filter;
  if (raw.endsWith(u'/')) {
    dir_path = raw;
  } else {
    qsizetype slash = raw.lastIndexOf(u'/');
    if (slash < 0) {
      return {};
    }
    if (slash == 0) {
      dir_path = QStringLiteral("/");
    } else if (slash == 2 && IsWindowsDrivePath(raw)) {
      dir_path = raw.left(slash + 1);
    } else {
      dir_path = raw.left(slash);
    }
    filter = raw.mid(slash + 1);
  }

  QDir dir(dir_path);
  if (!dir.exists()) {
    return {};
  }

  QDir::Filters flags = QDir::AllEntries | QDir::NoDotAndDotDot;
#ifdef Q_OS_WIN
  flags |= QDir::System;
#endif
  if (filter.startsWith(u'.')) {
    flags |= QDir::Hidden;
  }

  const QFileInfoList entries =
      dir.entryInfoList(flags, QDir::DirsFirst | QDir::Name | QDir::IgnoreCase);

  QList<SearchResult> results;
  for (const QFileInfo& info : entries) {
    const QString name = info.fileName();
#ifdef Q_OS_WIN
    if (!filter.startsWith(u'.') &&
        (name.compare(QLatin1StringView("desktop.ini"), Qt::CaseInsensitive) ==
             0 ||
         name.compare(QLatin1StringView("thumbs.db"), Qt::CaseInsensitive) ==
             0)) {
      continue;
    }
    if (!info.isDir() && !info.exists() &&
        info.suffix().compare(QLatin1StringView("lnk"), Qt::CaseInsensitive) !=
            0) {
      continue;
    }
#endif
    if (filter.isEmpty()) {
      results.append(SearchResult{MakePathItem(info),
                                  info.isDir() ? 100 : 50,
                                  {},
                                  QStringLiteral("Filesystem")});
      if (results.size() >= max_results) {
        break;
      }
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

  if (results.size() > max_results) {
    results.resize(max_results);
  }
  return results;
}

}  // namespace launchy
