#ifndef LAUNCHY_UI_LAUNCHER_WINDOW_H_
#define LAUNCHY_UI_LAUNCHER_WINDOW_H_

#include <QAction>
#ifndef Q_OS_WIN
#include <QDBusVariant>
#endif
#include <QElapsedTimer>
#include <QFileSystemWatcher>
#include <QFrame>
#include <QInputMethodEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMoveEvent>
#include <QPointer>
#include <QSystemTrayIcon>
#include <QThread>
#include <QTimer>
#include <QWidget>
#include <atomic>
#include <memory>
#include <optional>

#include "app/config_store.h"
#include "app/history_db.h"
#include "core/catalog_item.h"
#include "core/clipboard_history.h"
#include "core/search_engine.h"
#include "platform/platform.h"
#include "ui/icon_cache.h"
#include "ui/preview_pane.h"
#include "ui/result_delegate.h"
#include "ui/result_model.h"
#include "ui/theme.h"

namespace launchy {

class SearchLineEdit : public QLineEdit {
  Q_OBJECT

 public:
  explicit SearchLineEdit(QWidget* parent = nullptr);

  QString EffectiveText() const;
  void ClearPreedit();

 signals:
  void CompositionChanged();
  void TabPressed();
  void EscapePressed();
  void UpPressed();
  void DownPressed();
  void EnterPressed();
  void AltEnterPressed();
  void CtrlShiftEnterPressed();
  void CtrlEnterPressed();
  void ActionMenuRequested();
  void CopyShortcutPressed();
  void DemoteShortcutPressed();
  void PreviewToggleRequested();
  void SettingsRequested();
  void BackspaceOnEmpty();

 protected:
  bool event(QEvent* ev) override;
  void inputMethodEvent(QInputMethodEvent* ev) override;

 private:
  QString preedit_text_;
};

class LauncherWindow : public QWidget {
  Q_OBJECT

 public:
  LauncherWindow(std::unique_ptr<Platform> platform, AppConfig config,
                 HistoryDb* history_db, QWidget* parent = nullptr);
  ~LauncherWindow() override;

  void ShowLauncher(const QString& source, const QString& activation_token);
  void HideLauncher(const QString& reason);
  void ToggleLauncher(const QString& source, const QString& activation_token);
  void StartAsyncCatalogScan();
  void BeginManualDrag();
  void MoveDuringDrag(const QPoint& desired_pos);
  void EndManualDrag();
  void BeginSystemMove();
  void EndSystemMove();

 public slots:
  void SetPortalStatus(const QString& status);
  void OnHotkeyConfigureNotice(const QString& message);
  void SetGlobalHotkey(const QString& hotkey);

 signals:
  void ConfigureHotkeyRequested();
  void PortalStatusChanged(const QString& status);
  void HotkeyConfigureNotice(const QString& message);
  void GlobalHotkeyUpdated(const QString& hotkey);
  void QuitRequested();

 protected:
  bool event(QEvent* ev) override;
  void moveEvent(QMoveEvent* ev) override;
  void paintEvent(QPaintEvent* ev) override;

 private slots:
  void OnTextChanged(const QString& text);
  void OnTabPressed();
  void OnEscapePressed();
  void OnDownPressed();
  void OnUpPressed();
  void OnEnterPressed();
  void OnAltEnterPressed();
  void OnCtrlShiftEnterPressed();
  void OnCtrlEnterPressed();
  void OnActionMenuRequested();
  void OnCopyShortcutPressed();
  void OnDemoteShortcutPressed();
  void OnPreviewToggleRequested();
  void OnSettingsRequested();
  void OnBackspaceOnEmpty();
  void OnItemClicked(const QModelIndex& index);
  void OnSelectionChanged();
  void OnColorSchemeChanged();
  void OnClipboardChanged();
#ifndef Q_OS_WIN
  void OnPortalSettingChanged(const QString& ns, const QString& key,
                              const QDBusVariant& value);
#endif

 private:
  void SetupTray();
  void RetranslateUi();
  void SyncClipboardToEngine();
  void SetupPortalAppearanceListener();
#ifndef Q_OS_WIN
  void ApplyPortalColorScheme(const QDBusVariant& value);
#endif
  void SetThemeMode(ThemeMode mode);
  void UpdateTrayThemeChecks();
  void ApplyTheme();
  void RefreshSearch();
  void SyncSelectionAndLayout();
  void UpdateLayoutGeometry();
  void UpdateFooterHints();
  void UpdatePreview();
  void SelectRow(int row);
  void ExecuteResult(const SearchResult& res, QStringView action_id);
  void OnLaunchCompleted(bool ok, const QString& query_str,
                         const CatalogItem& item, const QString& action_id,
                         int64_t now);
  void FlashStatus(const QString& text, int duration_ms = 1500);
  void TrimMemoryForIdle();
  void PositionLauncherWindow();
  void FlushPendingWindowPositionSave();
  void SyncWatchPaths();
  void OnCatalogScanned(QList<CatalogItem> apps, QList<CatalogItem> files,
                        QList<CatalogItem> recent_files,
                        QList<CatalogItem> bookmarks);

  std::shared_ptr<Platform> platform_;
  std::shared_ptr<std::atomic<bool>> alive_ =
      std::make_shared<std::atomic<bool>>(true);
  AppConfig config_;
  HistoryDb* history_db_;
  SearchEngine engine_;
  ClipboardHistory clipboard_history_;
  IconCache icon_cache_;

  ResultModel* model_ = nullptr;
  ResultDelegate* delegate_ = nullptr;
  SearchLineEdit* input_ = nullptr;
  QLabel* badge_label_ = nullptr;
  QLabel* pill_label_ = nullptr;
  QFrame* divider_ = nullptr;
  QWidget* body_widget_ = nullptr;
  QListView* results_view_ = nullptr;
  PreviewPane* preview_pane_ = nullptr;
  QWidget* footer_ = nullptr;
  QLabel* status_label_ = nullptr;
  QLabel* hints_label_ = nullptr;
  QSystemTrayIcon* tray_ = nullptr;
  QMenu* tray_theme_menu_ = nullptr;
  QAction* tray_toggle_action_ = nullptr;
  QAction* tray_settings_action_ = nullptr;
  QAction* tray_rebuild_action_ = nullptr;
  QAction* tray_hotkey_action_ = nullptr;
  QAction* tray_quit_action_ = nullptr;
  QAction* theme_system_action_ = nullptr;
  QAction* theme_light_action_ = nullptr;
  QAction* theme_dark_action_ = nullptr;
  QAction* preview_toggle_action_ = nullptr;

  QFileSystemWatcher watcher_;
  QTimer rescan_debounce_;
  QTimer status_flash_timer_;
  QTimer position_save_timer_;
  QTimer idle_trim_timer_;
  QPointer<QThread> scan_thread_;

  std::optional<CatalogItem> chained_item_;
  QList<SearchResult> cached_search_results_;
  QString portal_status_;
  QString pending_confirm_key_;
  QString last_query_text_;
  ThemePalette palette_;
  std::optional<bool> portal_dark_hint_;
  std::optional<QPoint> last_programmatic_pos_;
  bool programmatic_move_ = false;
  bool position_dirty_ = false;
  bool dragging_ = false;
  bool system_move_active_ = false;
  bool suppress_remember_on_next_hide_ = false;
  bool pending_select_all_on_activate_ = false;
  bool show_recent_on_empty_ = false;
  bool dark_mode_ = true;
  bool scan_in_progress_ = false;
  bool rescan_pending_ = false;
  bool settings_open_ = false;

  QElapsedTimer open_timer_;
  QElapsedTimer system_move_timer_;
  bool open_timer_active_ = false;
  bool painted_since_show_ = false;
  bool has_received_focus_ = false;
};

}  // namespace launchy

#endif  // LAUNCHY_UI_LAUNCHER_WINDOW_H_
