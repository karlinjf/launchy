#include "app/config_store.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>

#include "app/history_db.h"

namespace launchy {
namespace {

class ScopedEnvVar {
 public:
  ScopedEnvVar(const char* name, const QString& val)
      : name_(name),
        had_prev_(qEnvironmentVariableIsSet(name)),
        prev_(qEnvironmentVariable(name)) {
    qputenv(name_, val.toUtf8());
  }
  ~ScopedEnvVar() {
    if (had_prev_) {
      qputenv(name_, prev_.toUtf8());
    } else {
      qunsetenv(name_);
    }
  }

 private:
  const char* name_;
  bool had_prev_;
  QString prev_;
};

TEST(ConfigStoreTest, ThemeModeStringRoundTrip) {
  EXPECT_EQ(ThemeModeToString(ThemeMode::kSystem), "system");
  EXPECT_EQ(ThemeModeToString(ThemeMode::kLight), "light");
  EXPECT_EQ(ThemeModeToString(ThemeMode::kDark), "dark");

  EXPECT_EQ(ThemeModeFromString(u"LIGHT"), ThemeMode::kLight);
  EXPECT_EQ(ThemeModeFromString(u" dark "), ThemeMode::kDark);
  EXPECT_EQ(ThemeModeFromString(u"unknown"), ThemeMode::kSystem);
}

TEST(ConfigStoreTest, SaveAndLoadRoundTripPreservesAllFields) {
  QTemporaryDir tmp;
  ASSERT_TRUE(tmp.isValid());
  ScopedEnvVar env("XDG_CONFIG_HOME", tmp.path());

  AppConfig cfg;
  cfg.hide_on_focus_lost = false;
  cfg.remember_last_query = false;
  cfg.show_preview_pane = false;
  cfg.show_result_paths = false;
  cfg.index_applications = false;
  cfg.index_bookmarks = false;
  cfg.index_recent_files = false;
  cfg.start_on_login = false;
  cfg.show_tray_icon = false;
  cfg.enable_clipboard_history = false;
  cfg.always_center_horizontally = true;
  cfg.always_center_vertically = true;
  cfg.window_pos_x = -640;
  cfg.window_pos_y = 220;
  cfg.clipboard_history_limit = 120;
  cfg.max_visible_results = 10;
  cfg.theme_mode = ThemeMode::kDark;
  cfg.language = QStringLiteral("ja");
  cfg.fallback_quicklink_id = QStringLiteral("quicklink:ddg");
  cfg.catalog_directories = {
      {QStringLiteral("~/Projects"), 4, {QStringLiteral("md")}, false, false},
      {QStringLiteral("~/Shares"), 2, {}, true, true},
  };
  cfg.quicklinks = {
      {QStringLiteral("quicklink:ddg"), QStringLiteral("DuckDuckGo"),
       QStringLiteral("ddg"),
       QStringLiteral("https://duckduckgo.com/?q={query}"),
       QStringLiteral("builtin:web")},
  };
  cfg.runner_commands = {
      {QStringLiteral("runner:ping"), QStringLiteral("ping"),
       QStringLiteral("ping"), QStringLiteral("/bin/ping"),
       QStringLiteral("-c 2 $$")},
  };

  ASSERT_TRUE(ConfigStore::Save(cfg));
  EXPECT_TRUE(QFile::exists(ConfigStore::ConfigFilePath()));

  const AppConfig loaded = ConfigStore::LoadOrCreateDefault();
  EXPECT_FALSE(loaded.hide_on_focus_lost);
  EXPECT_FALSE(loaded.remember_last_query);
  EXPECT_FALSE(loaded.show_preview_pane);
  EXPECT_FALSE(loaded.show_result_paths);
  EXPECT_FALSE(loaded.index_applications);
  EXPECT_FALSE(loaded.index_bookmarks);
  EXPECT_FALSE(loaded.index_recent_files);
  EXPECT_FALSE(loaded.start_on_login);
  EXPECT_FALSE(loaded.show_tray_icon);
  EXPECT_FALSE(loaded.enable_clipboard_history);
  EXPECT_TRUE(loaded.always_center_horizontally);
  EXPECT_TRUE(loaded.always_center_vertically);
  EXPECT_EQ(loaded.window_pos_x, std::optional<int>(-640));
  EXPECT_EQ(loaded.window_pos_y, std::optional<int>(220));
  EXPECT_EQ(loaded.clipboard_history_limit, 120);
  EXPECT_EQ(loaded.max_visible_results, 10);
  EXPECT_EQ(loaded.theme_mode, ThemeMode::kDark);
  EXPECT_EQ(loaded.language, "ja");
  EXPECT_EQ(loaded.fallback_quicklink_id, "quicklink:ddg");
  ASSERT_EQ(loaded.catalog_directories.size(), 2);
  EXPECT_EQ(loaded.catalog_directories[0].path, "~/Projects");
  EXPECT_EQ(loaded.catalog_directories[0].max_depth, 4);
  EXPECT_EQ(loaded.catalog_directories[0].extensions, (QStringList{"md"}));
  EXPECT_FALSE(loaded.catalog_directories[0].include_dirs);
  EXPECT_FALSE(loaded.catalog_directories[0].dirs_only);
  EXPECT_EQ(loaded.catalog_directories[1].path, "~/Shares");
  EXPECT_EQ(loaded.catalog_directories[1].max_depth, 2);
  EXPECT_TRUE(loaded.catalog_directories[1].extensions.isEmpty());
  EXPECT_TRUE(loaded.catalog_directories[1].include_dirs);
  EXPECT_TRUE(loaded.catalog_directories[1].dirs_only);
  ASSERT_EQ(loaded.quicklinks.size(), 1);
  EXPECT_EQ(loaded.quicklinks[0].keyword, "ddg");
  ASSERT_EQ(loaded.runner_commands.size(), 1);
  EXPECT_EQ(loaded.runner_commands[0].keyword, "ping");
  EXPECT_EQ(loaded.runner_commands[0].program, "/bin/ping");
  EXPECT_EQ(loaded.runner_commands[0].arguments, "-c 2 $$");
}

TEST(ConfigStoreTest,
     ClampsOutOfRangeValuesAndRejectsUnsafeUrlsAndCorruptJson) {
  QTemporaryDir tmp;
  ASSERT_TRUE(tmp.isValid());
  ScopedEnvVar env("XDG_CONFIG_HOME", tmp.path());

  const QString path = ConfigStore::ConfigFilePath();
  QDir().mkpath(QFileInfo(path).absolutePath());
  {
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Text));
    const char* raw_json = R"JSON({
      "max_visible_results": 999,
      "clipboard_history_limit": 2,
      "window_pos_x": 999999,
      "window_pos_y": -999999,
      "catalog_directories": [
        {"path": "//evil/share", "max_depth": 2},
        {"path": "\\\\evil\\share", "max_depth": 2},
        {"path": "~/Docs/../Notes", "max_depth": 50, "extensions": ["TXT", ""], "include_dirs": true},
        {"path": "~/NAS", "max_depth": 2, "include_dirs": false, "dirs_only": true}
      ],
      "quicklinks": [
        {"id": "q:bad", "name": "Bad", "keyword": "bad", "url_template": "javascript:alert(1)"},
        {"id": " q:good ", "name": " Good ", "keyword": " good ", "url_template": " https://example.com/?q={query} "}
      ],
      "runner_commands": [
        {"id": "r:badkw", "keyword": "two words", "program": "/bin/echo", "arguments": "$$"},
        {"id": "r:badprog", "keyword": "badp", "program": "", "arguments": "$$"},
        {"keyword": "myrun", "program": "/usr/bin/env", "arguments": "echo $$"}
      ]
    })JSON";
    f.write(raw_json);
  }

  const AppConfig clamped = ConfigStore::LoadOrCreateDefault();
  EXPECT_EQ(clamped.max_visible_results, 12);
  EXPECT_EQ(clamped.clipboard_history_limit, 10);
  EXPECT_EQ(clamped.window_pos_x, std::optional<int>(32768));
  EXPECT_EQ(clamped.window_pos_y, std::optional<int>(-32768));
  ASSERT_EQ(clamped.catalog_directories.size(), 2);
  EXPECT_EQ(clamped.catalog_directories[0].path, "~/Notes");
  EXPECT_EQ(clamped.catalog_directories[0].max_depth, 6);
  EXPECT_EQ(clamped.catalog_directories[0].extensions, (QStringList{"txt"}));
  EXPECT_TRUE(clamped.catalog_directories[0].include_dirs);
  EXPECT_FALSE(clamped.catalog_directories[0].dirs_only);
  EXPECT_EQ(clamped.catalog_directories[1].path, "~/NAS");
  EXPECT_EQ(clamped.catalog_directories[1].max_depth, 2);
  EXPECT_TRUE(clamped.catalog_directories[1].include_dirs);
  EXPECT_TRUE(clamped.catalog_directories[1].dirs_only);
  ASSERT_EQ(clamped.quicklinks.size(), 1);
  EXPECT_EQ(clamped.quicklinks[0].id, "q:good");
  ASSERT_EQ(clamped.runner_commands.size(), 1);
  EXPECT_EQ(clamped.runner_commands[0].id, "runner:2");
  EXPECT_EQ(clamped.runner_commands[0].keyword, "myrun");
  EXPECT_EQ(clamped.runner_commands[0].program, "/usr/bin/env");
  EXPECT_EQ(clamped.runner_commands[0].arguments, "echo $$");
  EXPECT_EQ(clamped.quicklinks[0].name, "Good");
  EXPECT_EQ(clamped.quicklinks[0].keyword, "good");
  EXPECT_EQ(clamped.quicklinks[0].url_template,
            "https://example.com/?q={query}");

  // Corrupt JSON falls back gracefully to defaults and preserves .corrupt.
  {
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write("{ not valid json");
  }
  const AppConfig fallback = ConfigStore::LoadOrCreateDefault();
  EXPECT_EQ(fallback.theme_mode, ThemeMode::kSystem);
  EXPECT_TRUE(fallback.start_on_login);
  EXPECT_FALSE(fallback.quicklinks.isEmpty());

  const QString corrupt_path = path + QStringLiteral(".corrupt");
  ASSERT_TRUE(QFile::exists(corrupt_path));
  {
    QFile cf(corrupt_path);
    ASSERT_TRUE(cf.open(QIODevice::ReadOnly));
    EXPECT_EQ(cf.readAll(), "{ not valid json");
  }
}

TEST(ConfigStoreTest, PortableModeDetectionAndMigrationRoundTrip) {
  QTemporaryDir cfg_tmp;
  QTemporaryDir data_tmp;
  QTemporaryDir app_tmp;
  ASSERT_TRUE(cfg_tmp.isValid());
  ASSERT_TRUE(data_tmp.isValid());
  ASSERT_TRUE(app_tmp.isValid());

  ScopedEnvVar cfg_env("XDG_CONFIG_HOME", cfg_tmp.path());
  ScopedEnvVar data_env("XDG_DATA_HOME", data_tmp.path());

  struct ScopedPortableOverride {
    explicit ScopedPortableOverride(const QString& dir) {
      ConfigStore::SetPortableDirOverrideForTest(dir);
    }
    ~ScopedPortableOverride() {
      ConfigStore::SetPortableDirOverrideForTest(std::nullopt);
    }
  } portable_guard(app_tmp.path());

  EXPECT_FALSE(ConfigStore::IsPortableMode());
  EXPECT_TRUE(ConfigStore::IsPortableDirWritable());
  EXPECT_EQ(QDir::cleanPath(ConfigStore::ConfigFilePath()),
            QDir::cleanPath(ConfigStore::StandardConfigFilePath()));

  AppConfig cfg;
  cfg.max_visible_results = 9;
  ASSERT_TRUE(ConfigStore::Save(cfg));
  ASSERT_TRUE(QFile::exists(ConfigStore::StandardConfigFilePath()));

  HistoryDb db;
  ASSERT_TRUE(db.Open());
  db.RecordLaunch(u"fi", QStringLiteral("app:firefox"), 1234);
  EXPECT_EQ(QDir::cleanPath(ConfigStore::HistoryDbPath()),
            QDir::cleanPath(ConfigStore::StandardHistoryDbPath()));

  // Convert installed -> portable.
  QString err;
  ASSERT_TRUE(ConfigStore::SetPortableMode(true, cfg, &db, &err))
      << err.toStdString();
  EXPECT_TRUE(ConfigStore::IsPortableMode());
  EXPECT_EQ(QDir::cleanPath(ConfigStore::ConfigFilePath()),
            QDir::cleanPath(app_tmp.path() + QStringLiteral("/config.json")));
  EXPECT_EQ(QDir::cleanPath(ConfigStore::HistoryDbPath()),
            QDir::cleanPath(app_tmp.path() + QStringLiteral("/history.db")));
  EXPECT_TRUE(QFile::exists(ConfigStore::ConfigFilePath()));
  EXPECT_TRUE(QFile::exists(ConfigStore::HistoryDbPath()));
  EXPECT_FALSE(QFile::exists(ConfigStore::StandardConfigFilePath()));
  EXPECT_FALSE(QFile::exists(ConfigStore::StandardHistoryDbPath()));
  EXPECT_EQ(db.LoadUsageStats().value(QStringLiteral("app:firefox")).launch_count,
            1);

  // Convert portable -> installed (also cleans up any 'portable' marker).
  {
    QFile marker(app_tmp.path() + QStringLiteral("/portable"));
    ASSERT_TRUE(marker.open(QIODevice::WriteOnly));
  }
  ASSERT_TRUE(ConfigStore::SetPortableMode(false, cfg, &db, &err))
      << err.toStdString();
  EXPECT_FALSE(ConfigStore::IsPortableMode());
  EXPECT_FALSE(QFile::exists(app_tmp.path() + QStringLiteral("/config.json")));
  EXPECT_FALSE(QFile::exists(app_tmp.path() + QStringLiteral("/history.db")));
  EXPECT_FALSE(QFile::exists(app_tmp.path() + QStringLiteral("/portable")));
  EXPECT_TRUE(QFile::exists(ConfigStore::StandardConfigFilePath()));
  EXPECT_TRUE(QFile::exists(ConfigStore::StandardHistoryDbPath()));
  EXPECT_EQ(db.LoadUsageStats().value(QStringLiteral("app:firefox")).launch_count,
            1);
  db.Close();

  // Detection via empty 'portable' marker inside an otherwise clean app dir.
  {
    QFile marker(app_tmp.path() + QStringLiteral("/portable"));
    ASSERT_TRUE(marker.open(QIODevice::WriteOnly));
  }
  EXPECT_TRUE(ConfigStore::IsPortableMode());
  QFile::remove(app_tmp.path() + QStringLiteral("/portable"));
  EXPECT_FALSE(ConfigStore::IsPortableMode());
}

}  // namespace
}  // namespace launchy
