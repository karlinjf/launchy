#include "core/bookmark_parser.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace launchy {
namespace {

void WalkBookmarkNode(const QJsonObject& node, const QString& breadcrumb,
                      QStringView profile_name, QSet<QString>* seen_urls,
                      QList<CatalogItem>* out) {
  const QString type = node.value("type").toString();
  const QString name = node.value("name").toString().trimmed();

  if (type == "url") {
    const QString url = node.value("url").toString().trimmed();
    if (url.isEmpty() || (!url.startsWith("http://", Qt::CaseInsensitive) &&
                          !url.startsWith("https://", Qt::CaseInsensitive))) {
      return;
    }
    if (seen_urls->contains(url)) {
      return;
    }
    seen_urls->insert(url);

    QString subtitle = breadcrumb;
    if (!profile_name.isEmpty() && profile_name != u"Default") {
      subtitle = profile_name.toString() + " · " + subtitle;
    }

    CatalogItem item;
    item.id = "bookmark:" + url;
    item.title = name.isEmpty() ? url : name;
    item.subtitle = subtitle + "  ·  " + url;
    item.keywords = breadcrumb + " " + url;
    item.target = url;
    item.copy_text = url;
    item.icon_name = QStringLiteral("builtin:bookmark");
    item.kind = ItemKind::kBookmark;
    item.actions = {
        {"open_url", "Open Bookmark", "Enter", false},
        {"copy_target", "Copy URL", "Ctrl+C", false},
    };
    out->append(std::move(item));
    return;
  }

  if (type == "folder" || node.contains("children")) {
    QString next_crumb = breadcrumb;
    if (!name.isEmpty()) {
      next_crumb = next_crumb.isEmpty() ? name : (next_crumb + " / " + name);
    }
    const QJsonArray children = node.value("children").toArray();
    for (const QJsonValue& child : children) {
      if (child.isObject()) {
        WalkBookmarkNode(child.toObject(), next_crumb, profile_name, seen_urls,
                         out);
      }
    }
  }
}

}  // namespace

QList<CatalogItem> ParseChromiumBookmarksJson(const QByteArray& json_data,
                                              QStringView profile_name) {
  QList<CatalogItem> out;
  QJsonParseError err;
  QJsonDocument doc = QJsonDocument::fromJson(json_data, &err);
  if (err.error != QJsonParseError::NoError || !doc.isObject()) {
    return out;
  }

  QJsonObject roots = doc.object().value("roots").toObject();
  QSet<QString> seen_urls;
  for (const char* key : {"bookmark_bar", "other", "synced"}) {
    if (roots.contains(key) && roots.value(key).isObject()) {
      WalkBookmarkNode(roots.value(key).toObject(), QString(), profile_name,
                       &seen_urls, &out);
    }
  }
  return out;
}

QList<CatalogItem> ParseChromiumBookmarksFile(const QString& file_path,
                                              QStringView profile_name) {
  QFile file(file_path);
  if (!file.open(QIODevice::ReadOnly)) {
    return {};
  }
  return ParseChromiumBookmarksJson(file.readAll(), profile_name);
}

}  // namespace launchy
