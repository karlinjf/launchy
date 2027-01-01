#ifndef LAUNCHY_UI_SETTINGS_DIALOG_H_
#define LAUNCHY_UI_SETTINGS_DIALOG_H_

#include <QAbstractButton>
#include <QButtonGroup>
#include <QComboBox>
#include <QDialog>
#include <QFrame>
#include <QLabel>
#include <QList>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <optional>

#include "app/config_store.h"

namespace launchy {

class ToggleSwitch : public QAbstractButton {
  Q_OBJECT

 public:
  explicit ToggleSwitch(QWidget* parent = nullptr);

  QSize sizeHint() const override;
  void SetDarkMode(bool dark);

 protected:
  void paintEvent(QPaintEvent* event) override;

 private:
  bool dark_mode_ = true;
};

class NumberStepper : public QFrame {
  Q_OBJECT

 public:
  NumberStepper(int min_val, int max_val, int step = 1,
                QWidget* parent = nullptr);

  int value() const;
  void setValue(int v);

 private:
  void UpdateButtonStates();

  QSpinBox* spin_ = nullptr;
  QPushButton* dec_btn_ = nullptr;
  QPushButton* inc_btn_ = nullptr;
  int step_ = 1;
};

class SettingsDialog : public QDialog {
  Q_OBJECT

 public:
  SettingsDialog(const AppConfig& config, const QString& catalog_summary,
                 const QString& shortcut_status,
                 std::optional<bool> portal_dark_hint = std::nullopt,
                 QWidget* parent = nullptr);

  AppConfig BuildUpdatedConfig() const;
  bool IsPortableModeRequested() const;

 public slots:
  void accept() override;
  void SetShortcutStatus(const QString& status);
  void ShowHotkeyNotice(const QString& message);
  void SetGlobalHotkey(const QString& hotkey);

 signals:
  void ConfigureHotkeyRequested();
  void RebuildCatalogRequested();
  void ClearClipboardHistoryRequested();
  void OpenDataFolderRequested();

 private slots:
  void OnAddDirectory();
  void OnRemoveDirectory();
  void OnAddQuicklink();
  void OnRemoveQuicklink();
  void OnRestoreDefaultQuicklinks();
  void OnAddRunner();
  void OnBrowseRunner();
  void OnRemoveRunner();
  void OnRestoreDefaultRunners();

 private:
  void ApplyTheme(bool dark_mode);
  void AppendDirectoryRow(const CatalogDirectory& dir);
  void UpdateDirectoryRowExtensionsState(int row, bool dirs_only);
  void PopulateQuicklinksTable(const QList<Quicklink>& links);
  void PopulateRunnerTable(const QList<RunnerCommand>& cmds);
  void AppendRunnerRow(const QString& keyword, const QString& program,
                       const QString& arguments, bool edit_keyword);
  void RefreshFallbackCombo(const QString& preferred_id = QString());

  AppConfig base_config_;
  std::optional<bool> portal_dark_hint_;
  bool current_dark_mode_ = true;

  QButtonGroup* nav_group_ = nullptr;
  QStackedWidget* pages_ = nullptr;

  QButtonGroup* theme_group_ = nullptr;
  QComboBox* language_combo_ = nullptr;
  ToggleSwitch* autostart_toggle_ = nullptr;
  ToggleSwitch* show_tray_icon_toggle_ = nullptr;
  ToggleSwitch* hide_focus_toggle_ = nullptr;
  ToggleSwitch* remember_query_toggle_ = nullptr;
  ToggleSwitch* preview_toggle_ = nullptr;
  ToggleSwitch* show_paths_toggle_ = nullptr;
  ToggleSwitch* clipboard_toggle_ = nullptr;
  ToggleSwitch* portable_toggle_ = nullptr;
  NumberStepper* clipboard_limit_stepper_ = nullptr;
  ToggleSwitch* apps_toggle_ = nullptr;
  ToggleSwitch* bookmarks_toggle_ = nullptr;
  ToggleSwitch* recent_toggle_ = nullptr;
  ToggleSwitch* center_horiz_toggle_ = nullptr;
  ToggleSwitch* center_vert_toggle_ = nullptr;
  QList<ToggleSwitch*> toggles_;
  NumberStepper* max_results_stepper_ = nullptr;
  QLabel* hotkey_status_label_ = nullptr;
  QLabel* hotkey_hint_label_ = nullptr;

  QTableWidget* dirs_table_ = nullptr;
  QLabel* stats_label_ = nullptr;
  QPushButton* remove_dir_btn_ = nullptr;

  QTableWidget* quicklinks_table_ = nullptr;
  QComboBox* fallback_combo_ = nullptr;
  QPushButton* remove_ql_btn_ = nullptr;

  QTableWidget* runner_table_ = nullptr;
  QPushButton* remove_runner_btn_ = nullptr;
};

}  // namespace launchy

#endif  // LAUNCHY_UI_SETTINGS_DIALOG_H_
