#include "app/config_store.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtEnvironmentVariables>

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
  cfg.show_preview_pane = false;
  cfg.index_bookmarks = false;
  cfg.index_recent_files = false;
  cfg.start_on_login = false;
  cfg.enable_clipboard_history = false;
  cfg.clipboard_history_limit = 120;
  cfg.max_visible_results = 10;
  cfg.theme_mode = ThemeMode::kDark;
  cfg.fallback_quicklink_id = QStringLiteral("quicklink:ddg");
  cfg.catalog_directories = {
      {QStringLiteral("~/Projects"), 4, {QStringLiteral("md")}, false},
  };
  cfg.quicklinks = {
      {QStringLiteral("quicklink:ddg"), QStringLiteral("DuckDuckGo"),
       QStringLiteral("ddg"),
       QStringLiteral("https://duckduckgo.com/?q={query}"),
       QStringLiteral("builtin:web")},
  };

  ASSERT_TRUE(ConfigStore::Save(cfg));
  EXPECT_TRUE(QFile::exists(ConfigStore::ConfigFilePath()));

  const AppConfig loaded = ConfigStore::LoadOrCreateDefault();
  EXPECT_FALSE(loaded.hide_on_focus_lost);
  EXPECT_FALSE(loaded.show_preview_pane);
  EXPECT_FALSE(loaded.index_bookmarks);
  EXPECT_FALSE(loaded.index_recent_files);
  EXPECT_FALSE(loaded.start_on_login);
  EXPECT_FALSE(loaded.enable_clipboard_history);
  EXPECT_EQ(loaded.clipboard_history_limit, 120);
  EXPECT_EQ(loaded.max_visible_results, 10);
  EXPECT_EQ(loaded.theme_mode, ThemeMode::kDark);
  EXPECT_EQ(loaded.fallback_quicklink_id, "quicklink:ddg");
  ASSERT_EQ(loaded.catalog_directories.size(), 1);
  EXPECT_EQ(loaded.catalog_directories[0].path, "~/Projects");
  EXPECT_EQ(loaded.catalog_directories[0].max_depth, 4);
  EXPECT_EQ(loaded.catalog_directories[0].extensions, (QStringList{"md"}));
  EXPECT_FALSE(loaded.catalog_directories[0].include_dirs);
  ASSERT_EQ(loaded.quicklinks.size(), 1);
  EXPECT_EQ(loaded.quicklinks[0].keyword, "ddg");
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
      "catalog_directories": [
        {"path": "//evil/share", "max_depth": 2},
        {"path": "\\\\evil\\share", "max_depth": 2},
        {"path": "~/Docs/../Notes", "max_depth": 50, "extensions": ["TXT", ""], "include_dirs": true}
      ],
      "quicklinks": [
        {"id": "q:bad", "name": "Bad", "keyword": "bad", "url_template": "javascript:alert(1)"},
        {"id": " q:good ", "name": " Good ", "keyword": " good ", "url_template": " https://example.com/?q={query} "}
      ]
    })JSON";
    f.write(raw_json);
  }

  const AppConfig clamped = ConfigStore::LoadOrCreateDefault();
  EXPECT_EQ(clamped.max_visible_results, 12);
  EXPECT_EQ(clamped.clipboard_history_limit, 10);
  ASSERT_EQ(clamped.catalog_directories.size(), 1);
  EXPECT_EQ(clamped.catalog_directories[0].path, "~/Notes");
  EXPECT_EQ(clamped.catalog_directories[0].max_depth, 6);
  EXPECT_EQ(clamped.catalog_directories[0].extensions, (QStringList{"txt"}));
  ASSERT_EQ(clamped.quicklinks.size(), 1);
  EXPECT_EQ(clamped.quicklinks[0].id, "q:good");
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

}  // namespace
}  // namespace launchy
