#include "core/bookmark_parser.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include "core/quicklinks.h"

namespace launchy {
namespace {

constexpr qint64 kMaxBookmarkFileBytes = 16 * 1024 * 1024;
constexpr int kMaxBookmarkDepth = 32;
constexpr qsizetype kMaxBookmarks = 5000;
constexpr qsizetype kMaxBookmarkUrlChars = 2048;
constexpr qsizetype kMaxBookmarkTitleChars = 512;

const QList<ItemAction>& SharedBookmarkActions() {
  static const QList<ItemAction> actions = {
      {"open_url", "Open Bookmark", "Enter", false},
      {"copy_target", "Copy URL", "Ctrl+C", false},
  };
  return actions;
}

void WalkBookmarkNode(const QJsonObject& node, const QString& breadcrumb,
                      QStringView profile_name, int depth,
                      QSet<QString>* seen_urls, QList<CatalogItem>* out) {
  if (depth > kMaxBookmarkDepth || out->size() >= kMaxBookmarks) {
    return;
  }
  const QString type = node.value("type").toString();
  const QString name = node.value("name").toString().trimmed();

  if (type == "url") {
    const QString url = node.value("url").toString().trimmed();
    if (url.isEmpty() || url.size() > kMaxBookmarkUrlChars ||
        !IsAllowedWebUrl(url)) {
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

    const QString raw_title = name.isEmpty() ? url : name;
    const QString capped_title = raw_title.left(kMaxBookmarkTitleChars);

    CatalogItem item;
    item.id = "bookmark:" + url;
    item.title = capped_title;
    item.subtitle = subtitle + "  ·  " + url;
    item.keywords = breadcrumb;
    item.target = url;
    item.copy_text = url;
    item.icon_name = QStringLiteral("builtin:bookmark");
    item.kind = ItemKind::kBookmark;
    item.actions = SharedBookmarkActions();
    out->append(std::move(item));
    return;
  }

  if (type == "folder" || node.contains("children")) {
    QString next_crumb = breadcrumb;
    if (!name.isEmpty()) {
      const QString capped_name = name.left(kMaxBookmarkTitleChars);
      next_crumb =
          next_crumb.isEmpty() ? capped_name : (next_crumb + " / " + capped_name);
    }
    const QJsonArray children = node.value("children").toArray();
    for (const QJsonValue& child : children) {
      if (out->size() >= kMaxBookmarks) {
        break;
      }
      if (child.isObject()) {
        WalkBookmarkNode(child.toObject(), next_crumb, profile_name, depth + 1,
                         seen_urls, out);
      }
    }
  }
}

}  // namespace

QList<CatalogItem> ParseChromiumBookmarksJson(const QByteArray& json_data,
                                              QStringView profile_name) {
  QList<CatalogItem> out;
  if (json_data.size() > kMaxBookmarkFileBytes) {
    return out;
  }
  QJsonParseError err;
  QJsonDocument doc = QJsonDocument::fromJson(json_data, &err);
  if (err.error != QJsonParseError::NoError || !doc.isObject()) {
    return out;
  }

  QJsonObject roots = doc.object().value("roots").toObject();
  QSet<QString> seen_urls;
  for (const char* key : {"bookmark_bar", "other", "synced"}) {
    if (out.size() >= kMaxBookmarks) {
      break;
    }
    if (roots.contains(key) && roots.value(key).isObject()) {
      WalkBookmarkNode(roots.value(key).toObject(), QString(), profile_name, 0,
                       &seen_urls, &out);
    }
  }
  return out;
}

QList<CatalogItem> ParseChromiumBookmarksFile(const QString& file_path,
                                              QStringView profile_name) {
  QFileInfo info(file_path);
  if (!info.exists() || !info.isFile() || info.size() > kMaxBookmarkFileBytes) {
    return {};
  }
  QFile file(file_path);
  if (!file.open(QIODevice::ReadOnly)) {
    return {};
  }
  const QByteArray data = file.read(kMaxBookmarkFileBytes + 1);
  if (data.size() > kMaxBookmarkFileBytes) {
    return {};
  }
  return ParseChromiumBookmarksJson(data, profile_name);
}

}  // namespace launchy
