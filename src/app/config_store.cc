#include "app/config_store.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>
#include <algorithm>
#include <cstdio>

#include "app/history_db.h"
#include "core/quicklinks.h"

namespace launchy {
namespace {

constexpr qint64 kMaxConfigBytes = 1024 * 1024;

bool IsUncPath(QStringView s) {
  return s.size() >= 2 && (s[0] == u'/' || s[0] == u'\\') &&
         (s[1] == u'/' || s[1] == u'\\');
}

QString NormalizeCatalogDirectoryPath(const QString& raw) {
  QString p = raw.trimmed();
  if (p.isEmpty() || IsUncPath(p)) {
    return {};
  }
  if (p == u"~") {
    return QStringLiteral("~");
  }
  if (p.startsWith(QLatin1StringView("~/")) ||
      p.startsWith(QLatin1StringView("~\\"))) {
    QString sub = p.mid(2);
    sub.replace(u'\\', u'/');
    const QString cleaned = QDir::cleanPath(sub);
    if (cleaned.isEmpty() || cleaned == u".") {
      return QStringLiteral("~");
    }
    return QStringLiteral("~/") + cleaned;
  }
  QString cleaned = QDir::cleanPath(p);
  if (IsUncPath(cleaned)) {
    return {};
  }
  return cleaned;
}

std::optional<QString>& PortableDirOverrideStorage() {
  static std::optional<QString> override_dir;
  return override_dir;
}

bool SameCleanPath(const QString& a, const QString& b) {
  return QDir::cleanPath(a) == QDir::cleanPath(b);
}

QByteArray SerializeConfigJson(const AppConfig& config) {
  QJsonObject obj;
  obj.insert("hide_on_focus_lost", config.hide_on_focus_lost);
  obj.insert("remember_last_query", config.remember_last_query);
  obj.insert("show_preview_pane", config.show_preview_pane);
  obj.insert("show_result_paths", config.show_result_paths);
  obj.insert("index_applications", config.index_applications);
  obj.insert("index_bookmarks", config.index_bookmarks);
  obj.insert("index_recent_files", config.index_recent_files);
  obj.insert("start_on_login", config.start_on_login);
  obj.insert("show_tray_icon", config.show_tray_icon);
  obj.insert("enable_clipboard_history", config.enable_clipboard_history);
  obj.insert("always_center_horizontally", config.always_center_horizontally);
  obj.insert("always_center_vertically", config.always_center_vertically);
  if (config.window_pos_x.has_value() && config.window_pos_y.has_value()) {
    obj.insert("window_pos_x", *config.window_pos_x);
    obj.insert("window_pos_y", *config.window_pos_y);
  }
  obj.insert("clipboard_history_limit", config.clipboard_history_limit);
  obj.insert("max_visible_results", config.max_visible_results);
  obj.insert("theme", ThemeModeToString(config.theme_mode));
  obj.insert("language", config.language);
  obj.insert("global_hotkey", config.global_hotkey);
  obj.insert("fallback_quicklink_id", config.fallback_quicklink_id);

  QJsonArray dirs;
  for (const auto& cd : config.catalog_directories) {
    QJsonObject d;
    d.insert("path", cd.path);
    d.insert("max_depth", cd.max_depth);
    d.insert("include_dirs", cd.dirs_only ? true : cd.include_dirs);
    d.insert("dirs_only", cd.dirs_only);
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

  QJsonArray runners;
  for (const auto& cmd : config.runner_commands) {
    QJsonObject ro;
    ro.insert("id", cmd.id);
    ro.insert("name", cmd.name);
    ro.insert("keyword", cmd.keyword);
    ro.insert("program", cmd.program);
    ro.insert("arguments", cmd.arguments);
    runners.append(ro);
  }
  obj.insert("runner_commands", runners);

  return QJsonDocument(obj).toJson(QJsonDocument::Indented);
}

bool SaveToPath(const AppConfig& config, const QString& path,
                bool protect_parent_dir) {
  QFileInfo info(path);
  const QString parent_dir = info.absolutePath();
  QDir().mkpath(parent_dir);
#ifndef Q_OS_WIN
  if (protect_parent_dir) {
    QFile::setPermissions(parent_dir, QFileDevice::ReadOwner |
                                          QFileDevice::WriteOwner |
                                          QFileDevice::ExeOwner);
  }
#else
  (void)protect_parent_dir;
#endif

  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    return false;
  }
  const QByteArray json = SerializeConfigJson(config);
  if (file.write(json) != json.size()) {
    file.cancelWriting();
    return false;
  }
  if (!file.commit()) {
    return false;
  }
#ifndef Q_OS_WIN
  QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
  return true;
}

}  // namespace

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
      {"~/Documents", 2, {}, true, false},
      {"~/Downloads", 1, {}, true, false},
      {"~/Desktop", 1, {}, true, false},
  };
}

QString ConfigStore::PortableDataDir() {
  if (const auto& ov = PortableDirOverrideStorage(); ov.has_value()) {
    return ov->isEmpty() ? QString() : QDir::cleanPath(*ov);
  }
  if (!QCoreApplication::instance()) {
    return {};
  }
  const QString app_dir = QCoreApplication::applicationDirPath();
  return app_dir.isEmpty() ? QString() : QDir::cleanPath(app_dir);
}

void ConfigStore::SetPortableDirOverrideForTest(std::optional<QString> dir) {
  PortableDirOverrideStorage() = std::move(dir);
}

bool ConfigStore::IsPortableMode() {
  const QString dir = PortableDataDir();
  if (dir.isEmpty()) {
    return false;
  }
  return QFileInfo::exists(dir + QStringLiteral("/config.json")) ||
         QFileInfo::exists(dir + QStringLiteral("/portable"));
}

bool ConfigStore::IsPortableDirWritable() {
  const QString dir = PortableDataDir();
  if (dir.isEmpty() || !QDir(dir).exists()) {
    return false;
  }
  const QString probe =
      dir + QStringLiteral("/.launchy_write_probe_") +
      QUuid::createUuid().toString(QUuid::Id128).left(8);
  QFile f(probe);
  if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
    return false;
  }
  f.close();
  f.remove();
  return true;
}

QString ConfigStore::StandardConfigFilePath() {
  QString base =
      QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
  if (base.isEmpty()) {
    base = QDir::homePath() + "/.config";
  }
  return base + "/launchy/config.json";
}

QString ConfigStore::StandardHistoryDbPath() {
  QString base =
      QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  if (base.isEmpty()) {
    base = QDir::homePath() + "/.local/share/launchy";
  }
  return base + "/history.db";
}

QString ConfigStore::ConfigFilePath() {
  if (IsPortableMode()) {
    return PortableDataDir() + QStringLiteral("/config.json");
  }
  return StandardConfigFilePath();
}

QString ConfigStore::HistoryDbPath() {
  if (IsPortableMode()) {
    return PortableDataDir() + QStringLiteral("/history.db");
  }
  return StandardHistoryDbPath();
}

QString ConfigStore::ActiveDataDir() {
  return QFileInfo(ConfigFilePath()).absolutePath();
}

AppConfig ConfigStore::LoadOrCreateDefault() {
  AppConfig config;
  const QString path = ConfigFilePath();
  QFileInfo info(path);
  if (!info.exists()) {
    Save(config);
    return config;
  }
  if (!info.isFile() || info.size() > kMaxConfigBytes) {
    std::fprintf(stderr,
                 "[config] refusing to load non-regular or oversized %s\n",
                 qPrintable(path));
    return config;
  }
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return config;
  }
  const QByteArray data = file.read(kMaxConfigBytes + 1);
  file.close();
  if (data.size() > kMaxConfigBytes) {
    std::fprintf(stderr, "[config] %s exceeds 1 MB limit, using defaults\n",
                 qPrintable(path));
    return config;
  }

  QJsonParseError err;
  QJsonDocument doc = QJsonDocument::fromJson(data, &err);
  if (err.error != QJsonParseError::NoError || !doc.isObject()) {
    std::fprintf(stderr, "[config] failed to parse %s: %s\n", qPrintable(path),
                 qPrintable(err.errorString()));
    const QString corrupt_path = path + QStringLiteral(".corrupt");
    if (!QFile::exists(corrupt_path)) {
      if (QFile::copy(path, corrupt_path)) {
#ifndef Q_OS_WIN
        QFile::setPermissions(
            corrupt_path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
      }
    }
    return config;
  }

  QJsonObject obj = doc.object();
  if (obj.contains("hide_on_focus_lost")) {
    config.hide_on_focus_lost = obj.value("hide_on_focus_lost").toBool(true);
  }
  if (obj.contains("remember_last_query")) {
    config.remember_last_query =
        obj.value("remember_last_query").toBool(true);
  }
  if (obj.contains("show_preview_pane")) {
    config.show_preview_pane = obj.value("show_preview_pane").toBool(true);
  }
  if (obj.contains("show_result_paths")) {
    config.show_result_paths = obj.value("show_result_paths").toBool(true);
  }
  if (obj.contains("index_applications")) {
    config.index_applications =
        obj.value("index_applications").toBool(true);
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
  if (obj.contains("show_tray_icon")) {
    config.show_tray_icon = obj.value("show_tray_icon").toBool(true);
  }
  if (obj.contains("enable_clipboard_history")) {
    config.enable_clipboard_history =
        obj.value("enable_clipboard_history").toBool(true);
  }
  if (obj.contains("always_center_horizontally")) {
    config.always_center_horizontally =
        obj.value("always_center_horizontally").toBool(false);
  }
  if (obj.contains("always_center_vertically")) {
    config.always_center_vertically =
        obj.value("always_center_vertically").toBool(false);
  }
  if (obj.contains("window_pos_x") && obj.value("window_pos_x").isDouble() &&
      obj.contains("window_pos_y") && obj.value("window_pos_y").isDouble()) {
    const int raw_x = obj.value("window_pos_x").toInt();
    const int raw_y = obj.value("window_pos_y").toInt();
    config.window_pos_x = std::clamp(raw_x, -32768, 32768);
    config.window_pos_y = std::clamp(raw_y, -32768, 32768);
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
  if (obj.contains("language")) {
    config.language = obj.value("language").toString().trimmed();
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
      cd.path = NormalizeCatalogDirectoryPath(d.value("path").toString());
      cd.max_depth = std::clamp(d.value("max_depth").toInt(2), 0, 6);
      cd.include_dirs = d.value("include_dirs").toBool(true);
      cd.dirs_only = d.value("dirs_only").toBool(false);
      if (cd.dirs_only) {
        cd.include_dirs = true;
      }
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
      link.id = lo.value("id").toString().trimmed();
      link.name = lo.value("name").toString().trimmed();
      link.keyword = lo.value("keyword").toString().trimmed();
      link.url_template =
          SanitizeQuicklinkUrlTemplate(lo.value("url_template").toString());
      link.icon_name =
          lo.value("icon_name").toString(QStringLiteral("builtin:web")).trimmed();
      if (link.icon_name.isEmpty()) {
        link.icon_name = QStringLiteral("builtin:web");
      }
      if (!link.id.isEmpty() && !link.name.isEmpty() &&
          IsAllowedWebUrl(link.url_template)) {
        links.append(std::move(link));
      }
    }
    if (!links.isEmpty()) {
      config.quicklinks = std::move(links);
    }
  }
  if (obj.contains("runner_commands") &&
      obj.value("runner_commands").isArray()) {
    QList<RunnerCommand> runners;
    const QJsonArray arr = obj.value("runner_commands").toArray();
    for (qsizetype i = 0; i < arr.size(); ++i) {
      if (!arr[i].isObject()) continue;
      const QJsonObject ro = arr[i].toObject();
      RunnerCommand cmd;
      cmd.id = ro.value("id").toString().trimmed();
      cmd.name = ro.value("name").toString().trimmed();
      cmd.keyword = ro.value("keyword").toString().trimmed();
      cmd.program = ro.value("program").toString().trimmed();
      cmd.arguments = ro.value("arguments").toString();
      if (cmd.id.isEmpty()) {
        cmd.id = QString("runner:%1").arg(i);
      }
      if (cmd.name.isEmpty()) {
        cmd.name = cmd.keyword;
      }
      if (IsValidRunnerCommand(cmd)) {
        runners.append(std::move(cmd));
      }
    }
    config.runner_commands = std::move(runners);
  }
  return config;
}

bool ConfigStore::Save(const AppConfig& config) {
  const QString path = ConfigFilePath();
  const QString pdir = PortableDataDir();
  const bool protect_parent =
      pdir.isEmpty() || !SameCleanPath(QFileInfo(path).absolutePath(), pdir);
  return SaveToPath(config, path, protect_parent);
}

bool ConfigStore::SetPortableMode(bool enable, const AppConfig& config,
                                HistoryDb* history_db, QString* error_out) {
  const bool currently_portable = IsPortableMode();
  if (enable == currently_portable) {
    if (!Save(config)) {
      if (error_out) {
        *error_out = QStringLiteral("Failed to save settings.");
      }
      return false;
    }
    return true;
  }

  const QString pdir = PortableDataDir();
  if (enable && (pdir.isEmpty() || !IsPortableDirWritable())) {
    if (error_out) {
      *error_out =
          QString("Could not enable portable mode. Make sure Launchy has "
                  "write access to:\n%1")
              .arg(QDir::toNativeSeparators(pdir));
    }
    return false;
  }

  const QString old_cfg = ConfigFilePath();
  const QString old_db = HistoryDbPath();
  const QString new_cfg =
      enable ? (pdir + QStringLiteral("/config.json")) : StandardConfigFilePath();
  const QString new_db =
      enable ? (pdir + QStringLiteral("/history.db")) : StandardHistoryDbPath();

  if (history_db) {
    history_db->Close();
  }

  if (!SaveToPath(config, new_cfg, !enable)) {
    if (history_db) {
      history_db->Open();
    }
    if (error_out) {
      *error_out =
          QString("Could not write settings to:\n%1")
              .arg(QDir::toNativeSeparators(new_cfg));
    }
    return false;
  }

  if (QFileInfo::exists(old_db) && !SameCleanPath(old_db, new_db)) {
    QDir().mkpath(QFileInfo(new_db).absolutePath());
    const QString tmp_db = new_db + QStringLiteral(".tmp");
    QFile::remove(tmp_db);
    if (!QFile::copy(old_db, tmp_db)) {
      QFile::remove(tmp_db);
      QFile::remove(new_cfg);
      if (history_db) {
        history_db->Open();
      }
      if (error_out) {
        *error_out =
            QString("Could not copy history database to:\n%1")
                .arg(QDir::toNativeSeparators(new_db));
      }
      return false;
    }
    QFile::remove(new_db);
    if (!QFile::rename(tmp_db, new_db)) {
      QFile::remove(tmp_db);
      QFile::remove(new_cfg);
      if (history_db) {
        history_db->Open();
      }
      if (error_out) {
        *error_out =
            QString("Could not finalize history database at:\n%1")
                .arg(QDir::toNativeSeparators(new_db));
      }
      return false;
    }
#ifndef Q_OS_WIN
    QFile::setPermissions(new_db,
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
  }

  if (!SameCleanPath(old_cfg, new_cfg)) {
    QFile::remove(old_cfg);
  }
  if (!SameCleanPath(old_db, new_db)) {
    QFile::remove(old_db);
    QFile::remove(old_db + QStringLiteral("-wal"));
    QFile::remove(old_db + QStringLiteral("-shm"));
  }
  if (!enable && !pdir.isEmpty()) {
    QFile::remove(pdir + QStringLiteral("/portable"));
  }

  if (history_db) {
    history_db->Open();
  }
  return true;
}

}  // namespace launchy
