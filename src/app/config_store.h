#ifndef LAUNCHY_APP_CONFIG_STORE_H_
#define LAUNCHY_APP_CONFIG_STORE_H_

#include <QList>
#include <QString>
#include <QStringView>
#include <optional>

#include "core/catalog_item.h"
#include "core/quicklinks.h"
#include "core/runner_commands.h"

namespace launchy {

class HistoryDb;

enum class ThemeMode {
  kSystem,
  kLight,
  kDark,
};

QString ThemeModeToString(ThemeMode mode);
ThemeMode ThemeModeFromString(QStringView value);

QList<CatalogDirectory> DefaultCatalogDirectories();

struct AppConfig {
  bool hide_on_focus_lost = true;
  bool remember_last_query = true;
  bool show_preview_pane = true;
  bool show_result_paths = true;
  bool index_applications = true;
  bool index_bookmarks = true;
  bool index_recent_files = true;
  bool start_on_login = true;
  bool show_tray_icon = true;
  bool enable_clipboard_history = true;
  bool always_center_horizontally = false;
  bool always_center_vertically = false;
  std::optional<int> window_pos_x;
  std::optional<int> window_pos_y;
  int clipboard_history_limit = 50;
  int max_visible_results = 7;
  ThemeMode theme_mode = ThemeMode::kSystem;
  QString language;
  QString global_hotkey = QStringLiteral("Alt+Space");
  QString fallback_quicklink_id = QStringLiteral("quicklink:google");
  QList<CatalogDirectory> catalog_directories = DefaultCatalogDirectories();
  QList<Quicklink> quicklinks = DefaultQuicklinks();
  QList<RunnerCommand> runner_commands = DefaultRunnerCommands();
};

class ConfigStore {
 public:
  static QString PortableDataDir();
  static void SetPortableDirOverrideForTest(
      std::optional<QString> dir);
  static bool IsPortableMode();
  static bool IsPortableDirWritable();
  static QString StandardConfigFilePath();
  static QString StandardHistoryDbPath();
  static QString ConfigFilePath();
  static QString HistoryDbPath();
  static QString ActiveDataDir();

  static AppConfig LoadOrCreateDefault();
  static bool Save(const AppConfig& config);
  static bool SetPortableMode(bool enable, const AppConfig& config,
                              HistoryDb* history_db,
                              QString* error_out = nullptr);
};

}  // namespace launchy

#endif  // LAUNCHY_APP_CONFIG_STORE_H_
