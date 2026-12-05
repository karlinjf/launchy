#include "app/config_store.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <algorithm>

#include "core/quicklinks.h"

namespace launchy {

QString ThemeModeToString(ThemeMode mode) {
  switch (mode) {
    case ThemeMode::kSystem:
      return QStringLiteral("system");
    case ThemeMode::kLight:
      return QStringLiteral("light");
    case ThemeMode::kDark:
      return QStringLiteral("dark");
  }
  return QStringLiteral("system");
}

ThemeMode ThemeModeFromString(QStringView value) {
  QString lower = value.trimmed().toString().toLower();
  if (lower == "light") return ThemeMode::kLight;
  if (lower == "dark") return ThemeMode::kDark;
  return ThemeMode::kSystem;
}

QList<CatalogDirectory> DefaultCatalogDirectories() {
  return {
      {"~/Documents", 2, {}, true},
      {"~/Downloads", 1, {}, true},
      {"~/Desktop", 1, {}, true},
  };
}

QString ConfigStore::ConfigFilePath() {
  QString base =
      QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
  if (base.isEmpty()) {
    base = QDir::homePath() + "/.config";
  }
  return base + "/launchy/config.json";
}

AppConfig ConfigStore::LoadOrCreateDefault() {
  AppConfig config;
  const QString path = ConfigFilePath();
  QFile file(path);
  if (!file.exists()) {
    Save(config);
    return config;
  }
  if (!file.open(QIODevice::ReadOnly)) {
    return config;
  }

  QJsonParseError err;
  QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
  if (err.error != QJsonParseError::NoError || !doc.isObject()) {
    return config;
  }

  QJsonObject obj = doc.object();
  if (obj.contains("hide_on_focus_lost")) {
    config.hide_on_focus_lost = obj.value("hide_on_focus_lost").toBool(true);
  }
  if (obj.contains("show_preview_pane")) {
    config.show_preview_pane = obj.value("show_preview_pane").toBool(true);
  }
  if (obj.contains("index_bookmarks")) {
    config.index_bookmarks = obj.value("index_bookmarks").toBool(true);
  }
  if (obj.contains("index_recent_files")) {
    config.index_recent_files = obj.value("index_recent_files").toBool(true);
  }
  if (obj.contains("start_on_login")) {
    config.start_on_login = obj.value("start_on_login").toBool(true);
  }
  if (obj.contains("enable_clipboard_history")) {
    config.enable_clipboard_history =
        obj.value("enable_clipboard_history").toBool(true);
  }
  if (obj.contains("clipboard_history_limit")) {
    config.clipboard_history_limit =
        std::clamp(obj.value("clipboard_history_limit").toInt(50), 10, 200);
  }
  if (obj.contains("max_visible_results")) {
    config.max_visible_results =
        std::clamp(obj.value("max_visible_results").toInt(7), 3, 12);
  }
  if (obj.contains("theme")) {
    config.theme_mode = ThemeModeFromString(obj.value("theme").toString());
  }
  if (obj.contains("global_hotkey")) {
    const QString hk = obj.value("global_hotkey").toString().trimmed();
    if (!hk.isEmpty()) config.global_hotkey = hk;
  }
  if (obj.contains("fallback_quicklink_id")) {
    config.fallback_quicklink_id =
        obj.value("fallback_quicklink_id").toString("quicklink:google");
  }
  if (obj.contains("catalog_directories") &&
      obj.value("catalog_directories").isArray()) {
    QList<CatalogDirectory> dirs;
    for (const QJsonValue& val : obj.value("catalog_directories").toArray()) {
      if (!val.isObject()) continue;
      QJsonObject d = val.toObject();
      CatalogDirectory cd;
      cd.path = d.value("path").toString().trimmed();
      cd.max_depth = std::clamp(d.value("max_depth").toInt(2), 0, 6);
      cd.include_dirs = d.value("include_dirs").toBool(true);
      for (const QJsonValue& ext : d.value("extensions").toArray()) {
        QString e = ext.toString().trimmed().toLower();
        if (!e.isEmpty()) cd.extensions.append(e);
      }
      if (!cd.path.isEmpty()) {
        dirs.append(std::move(cd));
      }
    }
    config.catalog_directories = std::move(dirs);
  }
  if (obj.contains("quicklinks") && obj.value("quicklinks").isArray()) {
    QList<Quicklink> links;
    for (const QJsonValue& val : obj.value("quicklinks").toArray()) {
      if (!val.isObject()) continue;
      QJsonObject lo = val.toObject();
      Quicklink link;
      link.id = lo.value("id").toString();
      link.name = lo.value("name").toString();
      link.keyword = lo.value("keyword").toString();
      link.url_template = lo.value("url_template").toString();
      link.icon_name = lo.value("icon_name").toString("builtin:web");
      if (!link.id.isEmpty() && !link.name.isEmpty() &&
          IsAllowedWebUrl(link.url_template)) {
        links.append(std::move(link));
      }
    }
    if (!links.isEmpty()) {
      config.quicklinks = std::move(links);
    }
  }
  return config;
}

bool ConfigStore::Save(const AppConfig& config) {
  const QString path = ConfigFilePath();
  QFileInfo info(path);
  QDir().mkpath(info.absolutePath());

  QJsonObject obj;
  obj.insert("hide_on_focus_lost", config.hide_on_focus_lost);
  obj.insert("show_preview_pane", config.show_preview_pane);
  obj.insert("index_bookmarks", config.index_bookmarks);
  obj.insert("index_recent_files", config.index_recent_files);
  obj.insert("start_on_login", config.start_on_login);
  obj.insert("enable_clipboard_history", config.enable_clipboard_history);
  obj.insert("clipboard_history_limit", config.clipboard_history_limit);
  obj.insert("max_visible_results", config.max_visible_results);
  obj.insert("theme", ThemeModeToString(config.theme_mode));
  obj.insert("global_hotkey", config.global_hotkey);
  obj.insert("fallback_quicklink_id", config.fallback_quicklink_id);

  QJsonArray dirs;
  for (const auto& cd : config.catalog_directories) {
    QJsonObject d;
    d.insert("path", cd.path);
    d.insert("max_depth", cd.max_depth);
    d.insert("include_dirs", cd.include_dirs);
    QJsonArray exts;
    for (const QString& e : cd.extensions) {
      exts.append(e);
    }
    d.insert("extensions", exts);
    dirs.append(d);
  }
  obj.insert("catalog_directories", dirs);

  QJsonArray links;
  for (const auto& link : config.quicklinks) {
    QJsonObject lo;
    lo.insert("id", link.id);
    lo.insert("name", link.name);
    lo.insert("keyword", link.keyword);
    lo.insert("url_template", link.url_template);
    lo.insert("icon_name", link.icon_name);
    links.append(lo);
  }
  obj.insert("quicklinks", links);

  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    return false;
  }
  const QByteArray json = QJsonDocument(obj).toJson(QJsonDocument::Indented);
  if (file.write(json) != json.size()) {
    file.cancelWriting();
    return false;
  }
  return file.commit();
}

}  // namespace launchy
