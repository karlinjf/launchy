#include "ui/settings_dialog.h"

#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QBrush>
#include <QColor>
#include <QDir>
#include <QFileDialog>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QMessageBox>
#include <QPainter>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QUuid>
#include <QVBoxLayout>
#include <algorithm>

#include "app/translator.h"
#include "core/quicklinks.h"
#include "ui/theme.h"

#ifndef LAUNCHY_VERSION
#define LAUNCHY_VERSION "3.0"
#endif

namespace launchy {
namespace {

QString FormatShortcutText(const QString& raw) {
  QString s = raw.trimmed();
  if (s.isEmpty()) {
    return QStringLiteral("Not configured");
  }
  const QString prefix = QStringLiteral("toggle -> ");
  if (s.startsWith(prefix, Qt::CaseInsensitive)) {
    s = s.mid(prefix.size()).trimmed();
  }
  return s.isEmpty() ? QStringLiteral("Not configured") : s;
}

QFrame* MakeCardDivider(QWidget* parent) {
  auto* line = new QFrame(parent);
  line->setObjectName(QStringLiteral("cardDivider"));
  line->setFrameShape(QFrame::NoFrame);
  line->setFixedHeight(1);
  return line;
}

QWidget* MakeSettingRow(const QString& title, const QString& subtitle,
                        QWidget* control, QWidget* parent) {
  auto* row = new QWidget(parent);
  auto* layout = new QHBoxLayout(row);
  layout->setContentsMargins(16, 12, 16, 12);
  layout->setSpacing(16);

  auto* text_col = new QVBoxLayout();
  text_col->setContentsMargins(0, 0, 0, 0);
  text_col->setSpacing(2);

  auto* title_lbl = new QLabel(title, row);
  title_lbl->setObjectName(QStringLiteral("rowTitle"));
  text_col->addWidget(title_lbl);

  if (!subtitle.isEmpty()) {
    auto* sub_lbl = new QLabel(subtitle, row);
    sub_lbl->setObjectName(QStringLiteral("rowSubtitle"));
    sub_lbl->setWordWrap(true);
    text_col->addWidget(sub_lbl);
  }

  layout->addLayout(text_col, 1);
  layout->addWidget(control, 0, Qt::AlignVCenter);
  return row;
}

QLabel* MakeSectionLabel(const QString& text, QWidget* parent) {
  auto* lbl = new QLabel(text, parent);
  lbl->setObjectName(QStringLiteral("sectionTitle"));
  return lbl;
}

}  // namespace

ToggleSwitch::ToggleSwitch(QWidget* parent) : QAbstractButton(parent) {
  setCheckable(true);
  setCursor(Qt::PointingHandCursor);
  setFocusPolicy(Qt::StrongFocus);
  setFixedSize(40, 22);
}

QSize ToggleSwitch::sizeHint() const { return QSize(40, 22); }

void ToggleSwitch::SetDarkMode(bool dark) {
  if (dark_mode_ == dark) return;
  dark_mode_ = dark;
  update();
}

void ToggleSwitch::paintEvent(QPaintEvent* /*event*/) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);

  const bool checked = isChecked();
  const bool hovered = underMouse();
  const bool enabled = isEnabled();

  QColor track;
  if (checked) {
    track = dark_mode_ ? QColor(59, 130, 246) : QColor(37, 99, 235);
    if (hovered && enabled) {
      track = track.lighter(110);
    }
  } else {
    if (dark_mode_) {
      track = hovered ? QColor(71, 85, 105) : QColor(51, 65, 85);
    } else {
      track = hovered ? QColor(186, 196, 210) : QColor(203, 213, 225);
    }
  }
  if (!enabled) {
    track.setAlphaF(0.45);
  }

  const QRectF bounds(1.0, 1.0, width() - 2.0, height() - 2.0);
  p.setPen(Qt::NoPen);
  p.setBrush(track);
  p.drawRoundedRect(bounds, bounds.height() / 2.0, bounds.height() / 2.0);

  if (hasFocus()) {
    QColor ring =
        dark_mode_ ? QColor(147, 197, 253, 180) : QColor(37, 99, 235, 160);
    p.setPen(QPen(ring, 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(bounds.adjusted(-0.5, -0.5, 0.5, 0.5),
                      (bounds.height() + 1.0) / 2.0,
                      (bounds.height() + 1.0) / 2.0);
  }

  const qreal thumb_d = 16.0;
  const qreal thumb_y = (height() - thumb_d) / 2.0;
  const qreal thumb_x = checked ? (width() - thumb_d - 3.0) : 3.0;
  p.setPen(Qt::NoPen);
  p.setBrush(enabled ? QColor(255, 255, 255) : QColor(255, 255, 255, 180));
  p.drawEllipse(QRectF(thumb_x, thumb_y, thumb_d, thumb_d));
}

NumberStepper::NumberStepper(int min_val, int max_val, int step,
                             QWidget* parent)
    : QFrame(parent), step_(step) {
  setObjectName(QStringLiteral("stepper"));
  setFixedHeight(30);

  auto* layout = new QHBoxLayout(this);
  layout->setContentsMargins(2, 2, 2, 2);
  layout->setSpacing(0);

  dec_btn_ = new QPushButton(QStringLiteral("−"), this);
  dec_btn_->setObjectName(QStringLiteral("stepperBtn"));
  dec_btn_->setFixedSize(26, 26);
  dec_btn_->setAutoRepeat(true);
  dec_btn_->setFocusPolicy(Qt::NoFocus);
  dec_btn_->setCursor(Qt::PointingHandCursor);

  spin_ = new QSpinBox(this);
  spin_->setObjectName(QStringLiteral("stepperInput"));
  spin_->setRange(min_val, max_val);
  spin_->setSingleStep(step);
  spin_->setButtonSymbols(QAbstractSpinBox::NoButtons);
  spin_->setFrame(false);
  spin_->setAlignment(Qt::AlignCenter);
  spin_->setFixedWidth(44);

  inc_btn_ = new QPushButton(QStringLiteral("+"), this);
  inc_btn_->setObjectName(QStringLiteral("stepperBtn"));
  inc_btn_->setFixedSize(26, 26);
  inc_btn_->setAutoRepeat(true);
  inc_btn_->setFocusPolicy(Qt::NoFocus);
  inc_btn_->setCursor(Qt::PointingHandCursor);

  connect(dec_btn_, &QPushButton::clicked, this,
          [this]() { spin_->setValue(spin_->value() - step_); });
  connect(inc_btn_, &QPushButton::clicked, this,
          [this]() { spin_->setValue(spin_->value() + step_); });
  connect(spin_, &QSpinBox::valueChanged, this,
          [this](int) { UpdateButtonStates(); });

  layout->addWidget(dec_btn_);
  layout->addWidget(spin_);
  layout->addWidget(inc_btn_);
  UpdateButtonStates();
}

int NumberStepper::value() const { return spin_->value(); }

void NumberStepper::setValue(int v) {
  spin_->setValue(v);
  UpdateButtonStates();
}

void NumberStepper::UpdateButtonStates() {
  dec_btn_->setEnabled(spin_->value() > spin_->minimum());
  inc_btn_->setEnabled(spin_->value() < spin_->maximum());
}

SettingsDialog::SettingsDialog(const AppConfig& config,
                               const QString& catalog_summary,
                               const QString& shortcut_status,
                               std::optional<bool> portal_dark_hint,
                               QWidget* parent)
    : QDialog(parent),
      base_config_(config),
      portal_dark_hint_(portal_dark_hint) {
  setWindowTitle(tr("Launchy Settings"));
  resize(780, 580);
  setMinimumSize(680, 500);

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  auto* body = new QHBoxLayout();
  body->setContentsMargins(0, 0, 0, 0);
  body->setSpacing(0);

  // Left navigation sidebar
  auto* sidebar = new QFrame(this);
  sidebar->setObjectName(QStringLiteral("sidebar"));
  sidebar->setFixedWidth(184);
  auto* side_layout = new QVBoxLayout(sidebar);
  side_layout->setContentsMargins(12, 18, 12, 14);
  side_layout->setSpacing(4);

  auto* brand_row = new QHBoxLayout();
  brand_row->setContentsMargins(6, 0, 6, 14);
  brand_row->setSpacing(10);

  auto* brand_badge = new QLabel(sidebar);
  brand_badge->setAlignment(Qt::AlignCenter);
  {
    const qreal scale = std::max(devicePixelRatioF(), 2.0);
    QIcon icon(QStringLiteral(":/icons/net.launchy.Launchy.svg"));
    QPixmap brand_pm = icon.pixmap(QSize(32, 32), scale);
    if (brand_pm.isNull()) {
      QIcon theme_icon =
          QIcon::fromTheme(QStringLiteral("net.launchy.Launchy"));
      brand_pm = theme_icon.pixmap(QSize(32, 32), scale);
    }
    if (!brand_pm.isNull()) {
      brand_badge->setPixmap(brand_pm);
      brand_badge->setFixedSize(32, 32);
      brand_badge->setStyleSheet(
          QStringLiteral("background: transparent; border: none;"));
    } else {
      brand_badge->setText(QStringLiteral("L"));
      brand_badge->setObjectName(QStringLiteral("brandBadge"));
      brand_badge->setFixedSize(30, 30);
    }
  }

  auto* brand_text = new QVBoxLayout();
  brand_text->setContentsMargins(0, 0, 0, 0);
  brand_text->setSpacing(0);
  auto* brand_name = new QLabel(QStringLiteral("Launchy"), sidebar);
  brand_name->setObjectName(QStringLiteral("brandName"));
  auto* brand_sub = new QLabel(QStringLiteral("Preferences"), sidebar);
  brand_sub->setObjectName(QStringLiteral("brandSub"));
  brand_text->addWidget(brand_name);
  brand_text->addWidget(brand_sub);

  brand_row->addWidget(brand_badge, 0, Qt::AlignVCenter);
  brand_row->addLayout(brand_text, 1);
  side_layout->addLayout(brand_row);

  nav_group_ = new QButtonGroup(this);
  nav_group_->setExclusive(true);

  const QStringList nav_labels = {
      tr("General"), tr("Window"), tr("Catalog"), tr("Quicklinks"),
      tr("Runner"), tr("About")};
  for (int i = 0; i < nav_labels.size(); ++i) {
    auto* btn = new QPushButton(nav_labels[i], sidebar);
    btn->setObjectName(QStringLiteral("navButton"));
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setFixedHeight(36);
    if (i == 0) btn->setChecked(true);
    nav_group_->addButton(btn, i);
    side_layout->addWidget(btn);
  }

  side_layout->addStretch(1);
  auto* side_hint = new QLabel(QStringLiteral("Ctrl+,  Settings"), sidebar);
  side_hint->setObjectName(QStringLiteral("sidebarHint"));
  side_hint->setContentsMargins(8, 0, 8, 0);
  side_layout->addWidget(side_hint);

  body->addWidget(sidebar);

  // Right stacked pages
  pages_ = new QStackedWidget(this);
  pages_->setObjectName(QStringLiteral("pagesStack"));
  connect(nav_group_, &QButtonGroup::idClicked, pages_,
          &QStackedWidget::setCurrentIndex);

  // --- Page 0: General ---
  auto* general_scroll = new QScrollArea(pages_);
  general_scroll->setFrameShape(QFrame::NoFrame);
  general_scroll->setWidgetResizable(true);
  general_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

  auto* general_page = new QWidget(general_scroll);
  general_page->setObjectName(QStringLiteral("pageContent"));
  auto* gen_layout = new QVBoxLayout(general_page);
  gen_layout->setContentsMargins(28, 24, 28, 24);
  gen_layout->setSpacing(14);

  auto* gen_title = new QLabel(tr("General"), general_page);
  gen_title->setObjectName(QStringLiteral("pageTitle"));
  auto* gen_sub = new QLabel(
      QStringLiteral("Appearance, startup, global shortcut, and clipboard"),
      general_page);
  gen_sub->setObjectName(QStringLiteral("pageSubtitle"));
  gen_layout->addWidget(gen_title);
  gen_layout->addWidget(gen_sub);

  // Appearance & Startup Card
  gen_layout->addWidget(
      MakeSectionLabel(QStringLiteral("APPEARANCE & STARTUP"), general_page));
  auto* behavior_card = new QFrame(general_page);
  behavior_card->setObjectName(QStringLiteral("card"));
  auto* behavior_layout = new QVBoxLayout(behavior_card);
  behavior_layout->setContentsMargins(0, 0, 0, 0);
  behavior_layout->setSpacing(0);

  auto* seg_frame = new QFrame(behavior_card);
  seg_frame->setObjectName(QStringLiteral("segmented"));
  auto* seg_layout = new QHBoxLayout(seg_frame);
  seg_layout->setContentsMargins(3, 3, 3, 3);
  seg_layout->setSpacing(2);

  theme_group_ = new QButtonGroup(this);
  theme_group_->setExclusive(true);
  const struct {
    const char* label;
    ThemeMode mode;
  } theme_options[] = {
      {"System", ThemeMode::kSystem},
      {"Light", ThemeMode::kLight},
      {"Dark", ThemeMode::kDark},
  };
  for (const auto& opt : theme_options) {
    auto* btn = new QPushButton(QString::fromLatin1(opt.label), seg_frame);
    btn->setObjectName(QStringLiteral("segButton"));
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setFixedHeight(26);
    if (config.theme_mode == opt.mode) {
      btn->setChecked(true);
    }
    theme_group_->addButton(btn, static_cast<int>(opt.mode));
    seg_layout->addWidget(btn);
  }
  connect(theme_group_, &QButtonGroup::idClicked, this, [this](int id) {
    const ThemeMode mode = static_cast<ThemeMode>(id);
    ApplyTheme(ResolveIsDarkMode(mode, portal_dark_hint_));
  });

  behavior_layout->addWidget(
      MakeSettingRow(tr("Theme"),
                     tr("Follow system appearance or pick a mode"),
                     seg_frame, behavior_card));
  behavior_layout->addWidget(MakeCardDivider(behavior_card));

  language_combo_ = new QComboBox(behavior_card);
  language_combo_->setMinimumWidth(180);
  const QList<LanguageOption> languages =
      TranslationManager::AvailableLanguages();
  int lang_idx = 0;
  for (int i = 0; i < languages.size(); ++i) {
    language_combo_->addItem(languages[i].display_name, languages[i].code);
    if (languages[i].code.compare(config.language, Qt::CaseInsensitive) == 0) {
      lang_idx = i;
    }
  }
  language_combo_->setCurrentIndex(lang_idx);
  behavior_layout->addWidget(MakeSettingRow(
      tr("Language"),
      tr("Display language for settings and interface"),
      language_combo_, behavior_card));
  behavior_layout->addWidget(MakeCardDivider(behavior_card));

  autostart_toggle_ = new ToggleSwitch(behavior_card);
  autostart_toggle_->setChecked(config.start_on_login);
  toggles_.append(autostart_toggle_);
  behavior_layout->addWidget(MakeSettingRow(
      tr("Start on login"),
      tr("Launch quietly in the background when you sign in"),
      autostart_toggle_, behavior_card));
  behavior_layout->addWidget(MakeCardDivider(behavior_card));

  show_tray_icon_toggle_ = new ToggleSwitch(behavior_card);
  show_tray_icon_toggle_->setChecked(config.show_tray_icon);
  toggles_.append(show_tray_icon_toggle_);
  behavior_layout->addWidget(MakeSettingRow(
      tr("Show tray icon"),
      tr("Display Launchy in the system tray (open Settings "
         "anytime with Ctrl+, or \"Launchy Settings\")"),
      show_tray_icon_toggle_, behavior_card));

  gen_layout->addWidget(behavior_card);

  // Global Hotkey Card
  gen_layout->addWidget(
      MakeSectionLabel(QStringLiteral("GLOBAL HOTKEY"), general_page));
  auto* hotkey_card = new QFrame(general_page);
  hotkey_card->setObjectName(QStringLiteral("card"));
  auto* hotkey_layout = new QVBoxLayout(hotkey_card);
  hotkey_layout->setContentsMargins(0, 0, 0, 0);
  hotkey_layout->setSpacing(0);

  auto* hotkey_controls = new QWidget(hotkey_card);
  auto* hotkey_ctrl_layout = new QHBoxLayout(hotkey_controls);
  hotkey_ctrl_layout->setContentsMargins(0, 0, 0, 0);
  hotkey_ctrl_layout->setSpacing(8);

  hotkey_status_label_ =
      new QLabel(FormatShortcutText(shortcut_status), hotkey_controls);
  hotkey_status_label_->setObjectName(QStringLiteral("shortcutBadge"));
  hotkey_status_label_->setTextFormat(Qt::PlainText);

  auto* hotkey_btn =
      new QPushButton(QStringLiteral("Configure..."), hotkey_controls);
  hotkey_btn->setObjectName(QStringLiteral("secondaryButton"));
  hotkey_btn->setCursor(Qt::PointingHandCursor);
  connect(hotkey_btn, &QPushButton::clicked, this,
          &SettingsDialog::ConfigureHotkeyRequested);

  hotkey_ctrl_layout->addWidget(hotkey_status_label_);
  hotkey_ctrl_layout->addWidget(hotkey_btn);

  hotkey_layout->addWidget(
      MakeSettingRow(QStringLiteral("Summon Launchy"),
                     QStringLiteral("System shortcut managed by your desktop"),
                     hotkey_controls, hotkey_card));

  hotkey_hint_label_ = new QLabel(hotkey_card);
  hotkey_hint_label_->setObjectName(QStringLiteral("hintLabel"));
  hotkey_hint_label_->setTextFormat(Qt::PlainText);
  hotkey_hint_label_->setWordWrap(true);
  hotkey_hint_label_->setContentsMargins(16, 0, 16, 12);
  hotkey_hint_label_->hide();
  hotkey_layout->addWidget(hotkey_hint_label_);

  gen_layout->addWidget(hotkey_card);

  // Clipboard History Card
  gen_layout->addWidget(
      MakeSectionLabel(QStringLiteral("CLIPBOARD HISTORY"), general_page));
  auto* clip_card = new QFrame(general_page);
  clip_card->setObjectName(QStringLiteral("card"));
  auto* clip_layout = new QVBoxLayout(clip_card);
  clip_layout->setContentsMargins(0, 0, 0, 0);
  clip_layout->setSpacing(0);

  clipboard_toggle_ = new ToggleSwitch(clip_card);
  clipboard_toggle_->setChecked(config.enable_clipboard_history);
  toggles_.append(clipboard_toggle_);
  clip_layout->addWidget(MakeSettingRow(
      QStringLiteral("Remember copied text"),
      QStringLiteral("Keep recent snippets in memory (type \"cb\" to search)"),
      clipboard_toggle_, clip_card));
  clip_layout->addWidget(MakeCardDivider(clip_card));

  auto* clip_limit_controls = new QWidget(clip_card);
  auto* clip_limit_layout = new QHBoxLayout(clip_limit_controls);
  clip_limit_layout->setContentsMargins(0, 0, 0, 0);
  clip_limit_layout->setSpacing(8);

  clipboard_limit_stepper_ =
      new NumberStepper(10, 200, 10, clip_limit_controls);
  clipboard_limit_stepper_->setValue(config.clipboard_history_limit);

  auto* clear_clip_btn =
      new QPushButton(QStringLiteral("Clear History"), clip_limit_controls);
  clear_clip_btn->setObjectName(QStringLiteral("secondaryButton"));
  clear_clip_btn->setCursor(Qt::PointingHandCursor);
  connect(clear_clip_btn, &QPushButton::clicked, this,
          &SettingsDialog::ClearClipboardHistoryRequested);

  clip_limit_layout->addWidget(clipboard_limit_stepper_);
  clip_limit_layout->addWidget(clear_clip_btn);
  clip_layout->addWidget(
      MakeSettingRow(QStringLiteral("History limit"),
                     QStringLiteral("Maximum copied entries stored in RAM"),
                     clip_limit_controls, clip_card));

  gen_layout->addWidget(clip_card);

  // Storage & Portable Mode Card
  gen_layout->addWidget(
      MakeSectionLabel(QStringLiteral("STORAGE"), general_page));
  auto* storage_card = new QFrame(general_page);
  storage_card->setObjectName(QStringLiteral("card"));
  auto* storage_layout = new QVBoxLayout(storage_card);
  storage_layout->setContentsMargins(0, 0, 0, 0);
  storage_layout->setSpacing(0);

  const bool is_portable = ConfigStore::IsPortableMode();
  const bool portable_writable = ConfigStore::IsPortableDirWritable();
  portable_toggle_ = new ToggleSwitch(storage_card);
  portable_toggle_->setChecked(is_portable);
  if (!is_portable && !portable_writable) {
    portable_toggle_->setEnabled(false);
  }
  toggles_.append(portable_toggle_);
  const QString portable_sub =
      (!is_portable && !portable_writable)
          ? QStringLiteral("App folder is read-only — move Launchy to a "
                           "writable folder to enable portable mode")
          : QStringLiteral("Store config.json and history.db in the Launchy "
                           "folder for easy syncing");
  storage_layout->addWidget(
      MakeSettingRow(QStringLiteral("Portable mode"), portable_sub,
                     portable_toggle_, storage_card));
  storage_layout->addWidget(MakeCardDivider(storage_card));

  auto* open_data_btn =
      new QPushButton(QStringLiteral("Open Folder"), storage_card);
  open_data_btn->setObjectName(QStringLiteral("secondaryButton"));
  open_data_btn->setCursor(Qt::PointingHandCursor);
  connect(open_data_btn, &QPushButton::clicked, this,
          &SettingsDialog::OpenDataFolderRequested);
  storage_layout->addWidget(MakeSettingRow(
      QStringLiteral("Settings folder"),
      QDir::toNativeSeparators(ConfigStore::ActiveDataDir()), open_data_btn,
      storage_card));

  gen_layout->addWidget(storage_card);
  gen_layout->addStretch(1);

  general_scroll->setWidget(general_page);
  pages_->addWidget(general_scroll);

  // --- Page 1: Window ---
  auto* window_scroll = new QScrollArea(pages_);
  window_scroll->setFrameShape(QFrame::NoFrame);
  window_scroll->setWidgetResizable(true);
  window_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

  auto* window_page = new QWidget(window_scroll);
  window_page->setObjectName(QStringLiteral("pageContent"));
  auto* win_layout = new QVBoxLayout(window_page);
  win_layout->setContentsMargins(28, 24, 28, 24);
  win_layout->setSpacing(14);

  auto* win_title = new QLabel(QStringLiteral("Window"), window_page);
  win_title->setObjectName(QStringLiteral("pageTitle"));
  auto* win_sub = new QLabel(
      QStringLiteral("Launcher behavior, layout, and screen positioning"),
      window_page);
  win_sub->setObjectName(QStringLiteral("pageSubtitle"));
  win_layout->addWidget(win_title);
  win_layout->addWidget(win_sub);

  // Behavior & Layout Card
  win_layout->addWidget(
      MakeSectionLabel(QStringLiteral("BEHAVIOR & LAYOUT"), window_page));
  auto* win_behavior_card = new QFrame(window_page);
  win_behavior_card->setObjectName(QStringLiteral("card"));
  auto* win_behavior_layout = new QVBoxLayout(win_behavior_card);
  win_behavior_layout->setContentsMargins(0, 0, 0, 0);
  win_behavior_layout->setSpacing(0);

  hide_focus_toggle_ = new ToggleSwitch(win_behavior_card);
  hide_focus_toggle_->setChecked(config.hide_on_focus_lost);
  toggles_.append(hide_focus_toggle_);
  win_behavior_layout->addWidget(MakeSettingRow(
      QStringLiteral("Hide on focus lost"),
      QStringLiteral("Dismiss Launchy when clicking another window"),
      hide_focus_toggle_, win_behavior_card));
  win_behavior_layout->addWidget(MakeCardDivider(win_behavior_card));

  remember_query_toggle_ = new ToggleSwitch(win_behavior_card);
  remember_query_toggle_->setChecked(config.remember_last_query);
  toggles_.append(remember_query_toggle_);
  win_behavior_layout->addWidget(MakeSettingRow(
      QStringLiteral("Remember last query"),
      QStringLiteral(
          "Pre-fill and select your last entry when reopening Launchy"),
      remember_query_toggle_, win_behavior_card));
  win_behavior_layout->addWidget(MakeCardDivider(win_behavior_card));

  preview_toggle_ = new ToggleSwitch(win_behavior_card);
  preview_toggle_->setChecked(config.show_preview_pane);
  toggles_.append(preview_toggle_);
  win_behavior_layout->addWidget(MakeSettingRow(
      tr("Show preview pane"),
      tr("Display details, images, and quick actions beside results"),
      preview_toggle_, win_behavior_card));
  win_behavior_layout->addWidget(MakeCardDivider(win_behavior_card));

  show_paths_toggle_ = new ToggleSwitch(win_behavior_card);
  show_paths_toggle_->setChecked(config.show_result_paths);
  toggles_.append(show_paths_toggle_);
  win_behavior_layout->addWidget(MakeSettingRow(
      tr("Show file paths in results"),
      tr("Display file paths and details beneath each result (turn off for "
         "Name-only mode)"),
      show_paths_toggle_, win_behavior_card));
  win_behavior_layout->addWidget(MakeCardDivider(win_behavior_card));

  max_results_stepper_ = new NumberStepper(3, 12, 1, win_behavior_card);
  max_results_stepper_->setValue(config.max_visible_results);
  win_behavior_layout->addWidget(
      MakeSettingRow(QStringLiteral("Visible results"),
                     QStringLiteral("Maximum rows shown before scrolling"),
                     max_results_stepper_, win_behavior_card));

  win_layout->addWidget(win_behavior_card);

  // Window Position Card
  win_layout->addWidget(
      MakeSectionLabel(QStringLiteral("WINDOW POSITION"), window_page));
  auto* pos_card = new QFrame(window_page);
  pos_card->setObjectName(QStringLiteral("card"));
  auto* pos_layout = new QVBoxLayout(pos_card);
  pos_layout->setContentsMargins(0, 0, 0, 0);
  pos_layout->setSpacing(0);

  center_horiz_toggle_ = new ToggleSwitch(pos_card);
  center_horiz_toggle_->setChecked(config.always_center_horizontally);
  toggles_.append(center_horiz_toggle_);
  pos_layout->addWidget(MakeSettingRow(
      QStringLiteral("Always center horizontally"),
      QStringLiteral(
          "Center horizontally instead of remembering dragged horizontal position"),
      center_horiz_toggle_, pos_card));
  pos_layout->addWidget(MakeCardDivider(pos_card));

  center_vert_toggle_ = new ToggleSwitch(pos_card);
  center_vert_toggle_->setChecked(config.always_center_vertically);
  toggles_.append(center_vert_toggle_);
  pos_layout->addWidget(MakeSettingRow(
      QStringLiteral("Always center vertically"),
      QStringLiteral(
          "Center vertically instead of remembering dragged vertical position"),
      center_vert_toggle_, pos_card));

  win_layout->addWidget(pos_card);

  const bool is_wayland = QGuiApplication::platformName().contains(
      QStringLiteral("wayland"), Qt::CaseInsensitive);
  if (is_wayland) {
    center_horiz_toggle_->setEnabled(false);
    center_vert_toggle_->setEnabled(false);
    auto* wayland_pos_hint = new QLabel(
        QStringLiteral(
            "Window position cannot be saved or constrained on Wayland. "
            "These options apply on Windows and X11."),
        window_page);
    wayland_pos_hint->setObjectName(QStringLiteral("hintLabel"));
    wayland_pos_hint->setWordWrap(true);
    win_layout->addWidget(wayland_pos_hint);
  }

  win_layout->addStretch(1);

  window_scroll->setWidget(window_page);
  pages_->addWidget(window_scroll);

  // --- Page 2: Catalog ---
  auto* catalog_scroll = new QScrollArea(pages_);
  catalog_scroll->setFrameShape(QFrame::NoFrame);
  catalog_scroll->setWidgetResizable(true);
  catalog_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

  auto* catalog_page = new QWidget(catalog_scroll);
  catalog_page->setObjectName(QStringLiteral("pageContent"));
  auto* cat_layout = new QVBoxLayout(catalog_page);
  cat_layout->setContentsMargins(28, 24, 28, 24);
  cat_layout->setSpacing(14);

  auto* cat_hdr_row = new QHBoxLayout();
  cat_hdr_row->setSpacing(12);
  auto* cat_hdr_text = new QVBoxLayout();
  cat_hdr_text->setSpacing(2);
  auto* cat_title = new QLabel(QStringLiteral("Catalog"), catalog_page);
  cat_title->setObjectName(QStringLiteral("pageTitle"));
  stats_label_ = new QLabel(catalog_summary, catalog_page);
  stats_label_->setObjectName(QStringLiteral("pageSubtitle"));
  cat_hdr_text->addWidget(cat_title);
  cat_hdr_text->addWidget(stats_label_);
  cat_hdr_row->addLayout(cat_hdr_text, 1);

  auto* rebuild_btn =
      new QPushButton(QStringLiteral("Rebuild Now"), catalog_page);
  rebuild_btn->setObjectName(QStringLiteral("secondaryButton"));
  rebuild_btn->setCursor(Qt::PointingHandCursor);
  connect(rebuild_btn, &QPushButton::clicked, this,
          &SettingsDialog::RebuildCatalogRequested);
  cat_hdr_row->addWidget(rebuild_btn, 0, Qt::AlignVCenter);
  cat_layout->addLayout(cat_hdr_row);

  auto* dirs_card = new QFrame(catalog_page);
  dirs_card->setObjectName(QStringLiteral("tableCard"));
  dirs_card->setMinimumHeight(160);
  auto* dirs_card_layout = new QVBoxLayout(dirs_card);
  dirs_card_layout->setContentsMargins(1, 1, 1, 1);
  dirs_card_layout->setSpacing(0);

  dirs_table_ = new QTableWidget(0, 4, dirs_card);
  dirs_table_->setFrameShape(QFrame::NoFrame);
  dirs_table_->setShowGrid(false);
  dirs_table_->setAlternatingRowColors(false);
  dirs_table_->verticalHeader()->setVisible(false);
  dirs_table_->verticalHeader()->setDefaultSectionSize(38);
  dirs_table_->setHorizontalHeaderLabels(
      {QStringLiteral("Folder Path"), QStringLiteral("Depth"),
       QStringLiteral("Extensions"), QStringLiteral("Include")});
  dirs_table_->horizontalHeader()->setSectionResizeMode(0,
                                                        QHeaderView::Stretch);
  dirs_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
  dirs_table_->setColumnWidth(1, 58);
  dirs_table_->horizontalHeader()->setSectionResizeMode(
      2, QHeaderView::Interactive);
  dirs_table_->setColumnWidth(2, 112);
  dirs_table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
  dirs_table_->setColumnWidth(3, 136);
  dirs_table_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft |
                                                       Qt::AlignVCenter);
  if (QTableWidgetItem* h1 = dirs_table_->horizontalHeaderItem(1)) {
    h1->setTextAlignment(Qt::AlignCenter);
    h1->setToolTip(
        QStringLiteral("How many subfolder levels deep to scan (0-6)"));
  }
  if (QTableWidgetItem* h2 = dirs_table_->horizontalHeaderItem(2)) {
    h2->setToolTip(QStringLiteral(
        "Comma-separated file extensions to include (blank = all files)"));
  }
  if (QTableWidgetItem* h3 = dirs_table_->horizontalHeaderItem(3)) {
    h3->setTextAlignment(Qt::AlignCenter);
    h3->setToolTip(QStringLiteral(
        "Choose whether to index files and folders, files only, or folders only"));
  }
  dirs_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  dirs_table_->setSelectionMode(QAbstractItemView::SingleSelection);
  dirs_table_->viewport()->setAutoFillBackground(false);

  for (const CatalogDirectory& dir : config.catalog_directories) {
    AppendDirectoryRow(dir);
  }
  dirs_card_layout->addWidget(dirs_table_);
  cat_layout->addWidget(dirs_card, 1);

  auto* cat_btns = new QHBoxLayout();
  cat_btns->setSpacing(8);
  auto* add_dir_btn =
      new QPushButton(QStringLiteral("+ Add Folder..."), catalog_page);
  add_dir_btn->setObjectName(QStringLiteral("secondaryButton"));
  add_dir_btn->setCursor(Qt::PointingHandCursor);
  remove_dir_btn_ = new QPushButton(QStringLiteral("Remove"), catalog_page);
  remove_dir_btn_->setObjectName(QStringLiteral("dangerButton"));
  remove_dir_btn_->setCursor(Qt::PointingHandCursor);
  remove_dir_btn_->setEnabled(false);

  connect(add_dir_btn, &QPushButton::clicked, this,
          &SettingsDialog::OnAddDirectory);
  connect(remove_dir_btn_, &QPushButton::clicked, this,
          &SettingsDialog::OnRemoveDirectory);
  connect(dirs_table_, &QTableWidget::itemSelectionChanged, this, [this]() {
    remove_dir_btn_->setEnabled(!dirs_table_->selectedItems().isEmpty());
  });
  cat_btns->addWidget(add_dir_btn);
  cat_btns->addWidget(remove_dir_btn_);
  cat_btns->addStretch(1);
  cat_layout->addLayout(cat_btns);

  // Additional Sources Card
  cat_layout->addWidget(
      MakeSectionLabel(QStringLiteral("ADDITIONAL SOURCES"), catalog_page));
  auto* sources_card = new QFrame(catalog_page);
  sources_card->setObjectName(QStringLiteral("card"));
  auto* sources_layout = new QVBoxLayout(sources_card);
  sources_layout->setContentsMargins(0, 0, 0, 0);
  sources_layout->setSpacing(0);

  apps_toggle_ = new ToggleSwitch(sources_card);
  apps_toggle_->setChecked(config.index_applications);
  toggles_.append(apps_toggle_);
  sources_layout->addWidget(MakeSettingRow(
      QStringLiteral("Installed applications"),
#ifdef Q_OS_WIN
      QStringLiteral("Automatically index Start Menu shortcuts and installed apps"),
#else
      QStringLiteral("Automatically index XDG, Flatpak, and Snap desktop apps"),
#endif
      apps_toggle_, sources_card));
  sources_layout->addWidget(MakeCardDivider(sources_card));

  bookmarks_toggle_ = new ToggleSwitch(sources_card);
  bookmarks_toggle_->setChecked(config.index_bookmarks);
  toggles_.append(bookmarks_toggle_);
  sources_layout->addWidget(
      MakeSettingRow(QStringLiteral("Chrome / Chromium bookmarks"),
                     QStringLiteral("Search saved browser bookmarks directly"),
                     bookmarks_toggle_, sources_card));
  sources_layout->addWidget(MakeCardDivider(sources_card));

  recent_toggle_ = new ToggleSwitch(sources_card);
  recent_toggle_->setChecked(config.index_recent_files);
  toggles_.append(recent_toggle_);
  sources_layout->addWidget(MakeSettingRow(
      QStringLiteral("Recent desktop files"),
      QStringLiteral("Surface recently opened files on empty search"),
      recent_toggle_, sources_card));

  cat_layout->addWidget(sources_card);

  catalog_scroll->setWidget(catalog_page);
  pages_->addWidget(catalog_scroll);

  // --- Page 3: Quicklinks ---
  auto* ql_page = new QWidget(pages_);
  ql_page->setObjectName(QStringLiteral("pageContent"));
  auto* ql_layout = new QVBoxLayout(ql_page);
  ql_layout->setContentsMargins(28, 24, 28, 20);
  ql_layout->setSpacing(14);

  auto* ql_hdr_row = new QHBoxLayout();
  ql_hdr_row->setSpacing(12);
  auto* ql_hdr_text = new QVBoxLayout();
  ql_hdr_text->setSpacing(2);
  auto* ql_title = new QLabel(QStringLiteral("Quicklinks"), ql_page);
  ql_title->setObjectName(QStringLiteral("pageTitle"));
  auto* ql_sub = new QLabel(
      QStringLiteral("Type \"keyword query\" or press Tab to search the web"),
      ql_page);
  ql_sub->setObjectName(QStringLiteral("pageSubtitle"));
  ql_hdr_text->addWidget(ql_title);
  ql_hdr_text->addWidget(ql_sub);
  ql_hdr_row->addLayout(ql_hdr_text, 1);

  auto* restore_ql_btn =
      new QPushButton(QStringLiteral("Restore Defaults"), ql_page);
  restore_ql_btn->setObjectName(QStringLiteral("secondaryButton"));
  restore_ql_btn->setCursor(Qt::PointingHandCursor);
  connect(restore_ql_btn, &QPushButton::clicked, this,
          &SettingsDialog::OnRestoreDefaultQuicklinks);
  ql_hdr_row->addWidget(restore_ql_btn, 0, Qt::AlignVCenter);
  ql_layout->addLayout(ql_hdr_row);

  auto* ql_card = new QFrame(ql_page);
  ql_card->setObjectName(QStringLiteral("tableCard"));
  auto* ql_card_layout = new QVBoxLayout(ql_card);
  ql_card_layout->setContentsMargins(1, 1, 1, 1);
  ql_card_layout->setSpacing(0);

  quicklinks_table_ = new QTableWidget(0, 3, ql_card);
  quicklinks_table_->setFrameShape(QFrame::NoFrame);
  quicklinks_table_->setShowGrid(false);
  quicklinks_table_->setAlternatingRowColors(false);
  quicklinks_table_->verticalHeader()->setVisible(false);
  quicklinks_table_->verticalHeader()->setDefaultSectionSize(38);
  quicklinks_table_->setHorizontalHeaderLabels(
      {QStringLiteral("Keyword"), QStringLiteral("Name"),
       QStringLiteral("URL Template ({query})")});
  quicklinks_table_->horizontalHeader()->setSectionResizeMode(
      0, QHeaderView::ResizeToContents);
  quicklinks_table_->horizontalHeader()->setSectionResizeMode(
      1, QHeaderView::ResizeToContents);
  quicklinks_table_->horizontalHeader()->setSectionResizeMode(
      2, QHeaderView::Stretch);
  quicklinks_table_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft |
                                                             Qt::AlignVCenter);
  quicklinks_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  quicklinks_table_->setSelectionMode(QAbstractItemView::SingleSelection);
  quicklinks_table_->viewport()->setAutoFillBackground(false);

  fallback_combo_ = new QComboBox(ql_page);
  fallback_combo_->setMinimumWidth(148);
  PopulateQuicklinksTable(config.quicklinks);
  RefreshFallbackCombo(config.fallback_quicklink_id);
  connect(quicklinks_table_, &QTableWidget::itemChanged, this,
          [this](QTableWidgetItem* /*item*/) { RefreshFallbackCombo(); });

  ql_card_layout->addWidget(quicklinks_table_);
  ql_layout->addWidget(ql_card, 1);

  auto* ql_btns = new QHBoxLayout();
  ql_btns->setSpacing(8);
  auto* add_ql_btn =
      new QPushButton(QStringLiteral("+ Add Quicklink"), ql_page);
  add_ql_btn->setObjectName(QStringLiteral("secondaryButton"));
  add_ql_btn->setCursor(Qt::PointingHandCursor);
  remove_ql_btn_ = new QPushButton(QStringLiteral("Remove"), ql_page);
  remove_ql_btn_->setObjectName(QStringLiteral("dangerButton"));
  remove_ql_btn_->setCursor(Qt::PointingHandCursor);
  remove_ql_btn_->setEnabled(false);

  connect(add_ql_btn, &QPushButton::clicked, this,
          &SettingsDialog::OnAddQuicklink);
  connect(remove_ql_btn_, &QPushButton::clicked, this,
          &SettingsDialog::OnRemoveQuicklink);
  connect(quicklinks_table_, &QTableWidget::itemSelectionChanged, this,
          [this]() {
            remove_ql_btn_->setEnabled(
                !quicklinks_table_->selectedItems().isEmpty());
          });

  auto* fb_label = new QLabel(QStringLiteral("Fallback search"), ql_page);
  fb_label->setObjectName(QStringLiteral("rowSubtitle"));

  ql_btns->addWidget(add_ql_btn);
  ql_btns->addWidget(remove_ql_btn_);
  ql_btns->addStretch(1);
  ql_btns->addWidget(fb_label);
  ql_btns->addWidget(fallback_combo_);
  ql_layout->addLayout(ql_btns);

  pages_->addWidget(ql_page);

  // --- Page 4: Runner (Custom Commands) ---
  auto* runner_page = new QWidget(pages_);
  runner_page->setObjectName(QStringLiteral("pageContent"));
  auto* runner_layout = new QVBoxLayout(runner_page);
  runner_layout->setContentsMargins(28, 24, 28, 20);
  runner_layout->setSpacing(12);

  auto* runner_hdr_row = new QHBoxLayout();
  runner_hdr_row->setSpacing(12);
  auto* runner_hdr_text = new QVBoxLayout();
  runner_hdr_text->setSpacing(2);
  auto* runner_title = new QLabel(QStringLiteral("Runner"), runner_page);
  runner_title->setObjectName(QStringLiteral("pageTitle"));
  auto* runner_sub = new QLabel(
      QStringLiteral("Create keyword shortcuts to launch programs, scripts, "
                     "or terminal commands"),
      runner_page);
  runner_sub->setObjectName(QStringLiteral("pageSubtitle"));
  runner_hdr_text->addWidget(runner_title);
  runner_hdr_text->addWidget(runner_sub);
  runner_hdr_row->addLayout(runner_hdr_text, 1);

  auto* restore_runner_btn =
      new QPushButton(QStringLiteral("Restore Defaults"), runner_page);
  restore_runner_btn->setObjectName(QStringLiteral("secondaryButton"));
  restore_runner_btn->setCursor(Qt::PointingHandCursor);
  connect(restore_runner_btn, &QPushButton::clicked, this,
          &SettingsDialog::OnRestoreDefaultRunners);
  runner_hdr_row->addWidget(restore_runner_btn, 0, Qt::AlignVCenter);
  runner_layout->addLayout(runner_hdr_row);

  auto* runner_help_card = new QFrame(runner_page);
  runner_help_card->setObjectName(QStringLiteral("card"));
  auto* runner_help_layout = new QVBoxLayout(runner_help_card);
  runner_help_layout->setContentsMargins(14, 10, 14, 10);
  auto* runner_help_label = new QLabel(
#ifdef Q_OS_WIN
      QStringLiteral("How it works: Type a keyword followed by arguments "
                     "(e.g. \"cmd ipconfig\" or \"ps Get-Date\"), or press "
                     "Tab after the keyword. Put $$ or {query} in Arguments "
                     "where your input goes, or leave Arguments blank to run "
                     "the program directly. Double-click any cell to edit."),
#else
      QStringLiteral("How it works: Type a keyword followed by arguments "
                     "(e.g. \"cmd ls -la\"), or press Tab after the keyword. "
                     "Put $$ or {query} in Arguments where your input goes, or "
                     "leave Arguments blank to run the program directly. "
                     "Double-click any cell to edit."),
#endif
      runner_help_card);
  runner_help_label->setObjectName(QStringLiteral("hintLabel"));
  runner_help_label->setWordWrap(true);
  runner_help_layout->addWidget(runner_help_label);
  runner_layout->addWidget(runner_help_card);

  auto* runner_card = new QFrame(runner_page);
  runner_card->setObjectName(QStringLiteral("tableCard"));
  auto* runner_card_layout = new QVBoxLayout(runner_card);
  runner_card_layout->setContentsMargins(1, 1, 1, 1);
  runner_card_layout->setSpacing(0);

  runner_table_ = new QTableWidget(0, 3, runner_card);
  runner_table_->setFrameShape(QFrame::NoFrame);
  runner_table_->setShowGrid(false);
  runner_table_->setAlternatingRowColors(false);
  runner_table_->verticalHeader()->setVisible(false);
  runner_table_->verticalHeader()->setDefaultSectionSize(38);
  runner_table_->setHorizontalHeaderLabels(
      {QStringLiteral("Keyword"), QStringLiteral("Program / Script"),
       QStringLiteral("Arguments ($$ or {query})")});
  if (QTableWidgetItem* rh0 = runner_table_->horizontalHeaderItem(0)) {
    rh0->setToolTip(
        QStringLiteral("Short trigger word you type first in Launchy (no spaces)"));
  }
  if (QTableWidgetItem* rh1 = runner_table_->horizontalHeaderItem(1)) {
    rh1->setToolTip(QStringLiteral(
        "Path or command name of the executable or script to run"));
  }
  if (QTableWidgetItem* rh2 = runner_table_->horizontalHeaderItem(2)) {
    rh2->setToolTip(QStringLiteral(
        "Arguments passed to the program; $$ or {query} is replaced with your typed text"));
  }
  runner_table_->horizontalHeader()->setSectionResizeMode(
      0, QHeaderView::ResizeToContents);
  runner_table_->horizontalHeader()->setSectionResizeMode(
      1, QHeaderView::Stretch);
  runner_table_->horizontalHeader()->setSectionResizeMode(
      2, QHeaderView::Stretch);
  runner_table_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft |
                                                         Qt::AlignVCenter);
  runner_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  runner_table_->setSelectionMode(QAbstractItemView::SingleSelection);
  runner_table_->viewport()->setAutoFillBackground(false);

  PopulateRunnerTable(config.runner_commands);
  runner_card_layout->addWidget(runner_table_);
  runner_layout->addWidget(runner_card, 1);

  auto* runner_btns = new QHBoxLayout();
  runner_btns->setSpacing(8);
  auto* add_runner_btn =
      new QPushButton(QStringLiteral("+ Add Command"), runner_page);
  add_runner_btn->setObjectName(QStringLiteral("secondaryButton"));
  add_runner_btn->setCursor(Qt::PointingHandCursor);
  auto* browse_runner_btn =
      new QPushButton(QStringLiteral("Browse..."), runner_page);
  browse_runner_btn->setObjectName(QStringLiteral("secondaryButton"));
  browse_runner_btn->setCursor(Qt::PointingHandCursor);
  remove_runner_btn_ = new QPushButton(QStringLiteral("Remove"), runner_page);
  remove_runner_btn_->setObjectName(QStringLiteral("dangerButton"));
  remove_runner_btn_->setCursor(Qt::PointingHandCursor);
  remove_runner_btn_->setEnabled(false);

  connect(add_runner_btn, &QPushButton::clicked, this,
          &SettingsDialog::OnAddRunner);
  connect(browse_runner_btn, &QPushButton::clicked, this,
          &SettingsDialog::OnBrowseRunner);
  connect(remove_runner_btn_, &QPushButton::clicked, this,
          &SettingsDialog::OnRemoveRunner);
  connect(runner_table_, &QTableWidget::itemSelectionChanged, this, [this]() {
    remove_runner_btn_->setEnabled(!runner_table_->selectedItems().isEmpty());
  });

  runner_btns->addWidget(add_runner_btn);
  runner_btns->addWidget(browse_runner_btn);
  runner_btns->addWidget(remove_runner_btn_);
  runner_btns->addStretch(1);
  runner_layout->addLayout(runner_btns);

  pages_->addWidget(runner_page);

  // --- Page 5: About ---
  auto* about_scroll = new QScrollArea(pages_);
  about_scroll->setFrameShape(QFrame::NoFrame);
  about_scroll->setWidgetResizable(true);
  about_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

  auto* about_page = new QWidget(about_scroll);
  about_page->setObjectName(QStringLiteral("pageContent"));
  auto* about_layout = new QVBoxLayout(about_page);
  about_layout->setContentsMargins(28, 24, 28, 24);
  about_layout->setSpacing(14);

  auto* about_title = new QLabel(tr("About"), about_page);
  about_title->setObjectName(QStringLiteral("pageTitle"));
  auto* about_sub = new QLabel(
      QStringLiteral("20th Anniversary Edition · Fast keyboard launcher for "
                     "Windows & Linux"),
      about_page);
  about_sub->setObjectName(QStringLiteral("pageSubtitle"));
  about_layout->addWidget(about_title);
  about_layout->addWidget(about_sub);

  auto* about_card = new QFrame(about_page);
  about_card->setObjectName(QStringLiteral("card"));
  auto* about_card_layout = new QVBoxLayout(about_card);
  about_card_layout->setContentsMargins(0, 0, 0, 0);
  about_card_layout->setSpacing(0);

  auto* ver_badge = new QLabel(
      QStringLiteral("v") + QStringLiteral(LAUNCHY_VERSION), about_card);
  ver_badge->setObjectName(QStringLiteral("shortcutBadge"));
  ver_badge->setTextFormat(Qt::PlainText);
  about_card_layout->addWidget(MakeSettingRow(
      tr("Version"), QStringLiteral("Launchy ") + QStringLiteral(LAUNCHY_VERSION),
      ver_badge, about_card));
  about_card_layout->addWidget(MakeCardDivider(about_card));

  auto* qt_lbl = new QLabel(QString::fromLatin1(qVersion()), about_card);
  qt_lbl->setObjectName(QStringLiteral("shortcutBadge"));
  qt_lbl->setTextFormat(Qt::PlainText);
  about_card_layout->addWidget(MakeSettingRow(
      QStringLiteral("Qt"), QStringLiteral("Qt 6 runtime version"), qt_lbl,
      about_card));
  about_card_layout->addWidget(MakeCardDivider(about_card));

  auto* web_link = new QLabel(
      QStringLiteral("<a href=\"https://launchy.net\">https://launchy.net</a>"),
      about_card);
  web_link->setOpenExternalLinks(true);
  about_card_layout->addWidget(MakeSettingRow(
      tr("Website"), QStringLiteral("Project homepage & downloads"), web_link,
      about_card));
  about_card_layout->addWidget(MakeCardDivider(about_card));

  auto* gh_link = new QLabel(
      QStringLiteral("<a href=\"https://github.com/karlinjf/launchy\">"
                     "github.com/karlinjf/launchy</a>"),
      about_card);
  gh_link->setOpenExternalLinks(true);
  about_card_layout->addWidget(MakeSettingRow(
      tr("Source Code"), QStringLiteral("Issues, releases, and translations"),
      gh_link, about_card));
  about_card_layout->addWidget(MakeCardDivider(about_card));

  auto* lic_lbl = new QLabel(QStringLiteral("GPLv3"), about_card);
  lic_lbl->setObjectName(QStringLiteral("shortcutBadge"));
  lic_lbl->setTextFormat(Qt::PlainText);
  about_card_layout->addWidget(MakeSettingRow(
      tr("License"), QStringLiteral("GNU General Public License v3.0"), lic_lbl,
      about_card));

  about_layout->addWidget(about_card);
  about_layout->addStretch(1);

  about_scroll->setWidget(about_page);
  pages_->addWidget(about_scroll);

  body->addWidget(pages_, 1);
  root->addLayout(body, 1);

  // Bottom action bar
  auto* footer = new QFrame(this);
  footer->setObjectName(QStringLiteral("footerBar"));
  auto* footer_layout = new QHBoxLayout(footer);
  footer_layout->setContentsMargins(20, 12, 20, 12);
  footer_layout->setSpacing(10);
  footer_layout->addStretch(1);

  auto* cancel_btn = new QPushButton(tr("Cancel"), footer);
  cancel_btn->setObjectName(QStringLiteral("secondaryButton"));
  cancel_btn->setCursor(Qt::PointingHandCursor);
  connect(cancel_btn, &QPushButton::clicked, this, &QDialog::reject);

  auto* save_btn = new QPushButton(tr("Save Changes"), footer);
  save_btn->setObjectName(QStringLiteral("primaryButton"));
  save_btn->setCursor(Qt::PointingHandCursor);
  save_btn->setDefault(true);
  connect(save_btn, &QPushButton::clicked, this, &QDialog::accept);

  footer_layout->addWidget(cancel_btn);
  footer_layout->addWidget(save_btn);
  root->addWidget(footer);

  ApplyTheme(ResolveIsDarkMode(config.theme_mode, portal_dark_hint_));
}

void SettingsDialog::ApplyTheme(bool dark_mode) {
  current_dark_mode_ = dark_mode;
  for (ToggleSwitch* sw : toggles_) {
    sw->SetDarkMode(dark_mode);
  }
  if (dirs_table_) {
    for (int r = 0; r < dirs_table_->rowCount(); ++r) {
      if (QWidget* w = dirs_table_->cellWidget(r, 3)) {
        if (auto* combo = w->findChild<QComboBox*>()) {
          UpdateDirectoryRowExtensionsState(r, combo->currentIndex() == 2);
        }
      }
    }
  }

  const QString bg = dark_mode ? "#161920" : "#f8fafc";
  const QString sidebar_bg = dark_mode ? "#11141b" : "#f1f5f9";
  const QString card_bg = dark_mode ? "#1d222c" : "#ffffff";
  const QString elevated_bg = dark_mode ? "#252b38" : "#f1f5f9";
  const QString hover_bg =
      dark_mode ? "rgba(255, 255, 255, 0.06)" : "rgba(15, 23, 42, 0.05)";
  const QString border =
      dark_mode ? "rgba(255, 255, 255, 0.09)" : "rgba(15, 23, 42, 0.10)";
  const QString divider =
      dark_mode ? "rgba(255, 255, 255, 0.07)" : "rgba(15, 23, 42, 0.07)";
  const QString text_primary = dark_mode ? "#f1f5f9" : "#0f172a";
  const QString text_secondary = dark_mode ? "#94a3b8" : "#64748b";
  const QString text_muted = dark_mode ? "#64748b" : "#94a3b8";
  const QString accent = dark_mode ? "#3b82f6" : "#2563eb";
  const QString accent_hover = dark_mode ? "#60a5fa" : "#1d4ed8";
  const QString nav_active_bg =
      dark_mode ? "rgba(59, 130, 246, 0.16)" : "rgba(37, 99, 235, 0.11)";
  const QString nav_active_fg = dark_mode ? "#93c5fd" : "#1d4ed8";
  const QString sel_bg =
      dark_mode ? "rgba(59, 130, 246, 0.22)" : "rgba(37, 99, 235, 0.12)";
  const QString danger_fg = dark_mode ? "#f87171" : "#dc2626";
  const QString danger_bg =
      dark_mode ? "rgba(248, 113, 113, 0.10)" : "rgba(220, 38, 38, 0.06)";
  const QString badge_bg =
      dark_mode ? "rgba(59, 130, 246, 0.18)" : "rgba(37, 99, 235, 0.10)";
  const QString badge_border =
      dark_mode ? "rgba(96, 165, 250, 0.35)" : "rgba(37, 99, 235, 0.28)";
  const QString scrollbar =
      dark_mode ? "rgba(148, 163, 184, 0.52)" : "rgba(100, 116, 139, 0.45)";
  const QString scrollbar_track =
      dark_mode ? "rgba(148, 163, 184, 0.12)" : "rgba(15, 23, 42, 0.06)";
  const QString scrollbar_hover =
      dark_mode ? "rgba(148, 163, 184, 0.78)" : "rgba(71, 85, 105, 0.68)";

  const QString css =
      QStringLiteral(R"(
    SettingsDialog {
      background-color: %1;
      color: %5;
    }
    #pageContent, QScrollArea, #pagesStack {
      background-color: %1;
      border: none;
    }
    #sidebar {
      background-color: %2;
      border-right: 1px solid %4;
    }
    #brandBadge {
      background-color: %11;
      border: 1px solid %12;
      color: %9;
      border-radius: 8px;
      font-size: 12px;
      font-weight: 700;
    }
    #brandName {
      color: %5;
      font-size: 13px;
      font-weight: 700;
    }
    #brandSub, #sidebarHint {
      color: %7;
      font-size: 11px;
    }
    #navButton {
      background: transparent;
      border: none;
      border-radius: 8px;
      color: %6;
      font-size: 13px;
      font-weight: 500;
      text-align: left;
      padding: 0 12px;
    }
    #navButton:hover {
      background-color: %13;
      color: %5;
    }
    #navButton:checked {
      background-color: %8;
      color: %9;
      font-weight: 600;
    }
    #pageTitle {
      color: %5;
      font-size: 20px;
      font-weight: 700;
    }
    #pageSubtitle {
      color: %6;
      font-size: 12px;
    }
    #sectionTitle {
      color: %7;
      font-size: 11px;
      font-weight: 700;
      letter-spacing: 0.6px;
      padding-top: 4px;
    }
    #card, #tableCard {
      background-color: %3;
      border: 1px solid %4;
      border-radius: 10px;
    }
    #cardDivider {
      background-color: %14;
      border: none;
    }
    #rowTitle {
      color: %5;
      font-size: 13px;
      font-weight: 500;
    }
    #rowSubtitle, #hintLabel {
      color: %6;
      font-size: 11.5px;
    }
    #shortcutBadge {
      background-color: %15;
      border: 1px solid %4;
      border-radius: 6px;
      color: %5;
      font-size: 12px;
      font-weight: 600;
      padding: 5px 10px;
    }
    #segmented {
      background-color: %15;
      border: 1px solid %4;
      border-radius: 8px;
    }
    #segButton {
      background: transparent;
      border: none;
      border-radius: 6px;
      color: %6;
      font-size: 12px;
      font-weight: 500;
      padding: 0 12px;
    }
    #segButton:hover {
      color: %5;
    }
    #segButton:checked {
      background-color: %3;
      border: 1px solid %4;
      color: %5;
      font-weight: 600;
    }
    #primaryButton {
      background-color: %10;
      border: none;
      border-radius: 7px;
      color: #ffffff;
      font-size: 12.5px;
      font-weight: 600;
      padding: 7px 16px;
    }
    #primaryButton:hover {
      background-color: %16;
    }
    #secondaryButton {
      background-color: %15;
      border: 1px solid %4;
      border-radius: 7px;
      color: %5;
      font-size: 12.5px;
      font-weight: 500;
      padding: 6px 13px;
    }
    #secondaryButton:hover {
      background-color: %13;
    }
    #dangerButton {
      background: transparent;
      border: 1px solid %4;
      border-radius: 7px;
      color: %17;
      font-size: 12.5px;
      font-weight: 500;
      padding: 6px 13px;
    }
    #dangerButton:hover:enabled {
      background-color: %18;
      border-color: %17;
    }
    #dangerButton:disabled {
      color: %7;
      opacity: 0.45;
    }
    #footerBar {
      background-color: %2;
      border-top: 1px solid %4;
    }
    #stepper {
      background-color: %15;
      border: 1px solid %4;
      border-radius: 7px;
    }
    #stepperBtn {
      background: transparent;
      border: none;
      border-radius: 5px;
      color: %5;
      font-size: 14px;
      font-weight: 600;
      padding: 0;
    }
    #stepperBtn:hover:enabled {
      background-color: %13;
    }
    #stepperBtn:disabled {
      color: %7;
      opacity: 0.4;
    }
    #stepperInput {
      background: transparent;
      border: none;
      color: %5;
      font-size: 12.5px;
      font-weight: 600;
      padding: 0;
    }
    QComboBox {
      background-color: %15;
      border: 1px solid %4;
      border-radius: 7px;
      color: %5;
      font-size: 12.5px;
      padding: 5px 26px 5px 10px;
    }
    QComboBox#tableCombo {
      padding: 3px 20px 3px 8px;
      font-size: 12px;
      border-radius: 6px;
    }
    QComboBox::drop-down {
      border: none;
      width: 22px;
    }
    QComboBox::down-arrow {
      width: 0px;
      height: 0px;
      border-left: 4px solid transparent;
      border-right: 4px solid transparent;
      border-top: 5px solid %6;
      margin-right: 6px;
    }
    QComboBox QAbstractItemView {
      background-color: %3;
      border: 1px solid %4;
      color: %5;
      selection-background-color: %19;
      selection-color: %5;
      outline: none;
    }
    QTableWidget {
      background-color: transparent;
      border: none;
      color: %5;
      font-size: 12.5px;
      outline: none;
      selection-background-color: %19;
      selection-color: %5;
    }
    QTableWidget::item {
      padding: 6px 10px;
      border-bottom: 1px solid %14;
    }
    QTableWidget::item:selected {
      background-color: %19;
      color: %5;
    }
    QTableWidget QLineEdit {
      background-color: %15;
      color: %5;
      border: 1px solid %10;
      border-radius: 4px;
      padding: 2px 6px;
    }
    QHeaderView::section {
      background-color: %15;
      color: %6;
      font-size: 11px;
      font-weight: 700;
      border: none;
      border-bottom: 1px solid %4;
      padding: 8px 10px;
    }
    QScrollBar:vertical {
      width: 12px;
      background: %21;
      border-radius: 6px;
      margin: 4px 2px;
    }
    QScrollBar::handle:vertical {
      background: %20;
      border-radius: 4px;
      min-height: 36px;
      margin: 2px;
    }
    QScrollBar::handle:vertical:hover {
      background: %22;
    }
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical,
    QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
      background: none;
      height: 0px;
    }
  )")
          .arg(bg, sidebar_bg, card_bg, border, text_primary, text_secondary,
               text_muted, nav_active_bg, nav_active_fg, accent, badge_bg,
               badge_border, hover_bg, divider, elevated_bg, accent_hover,
               danger_fg, danger_bg, sel_bg, scrollbar, scrollbar_track,
               scrollbar_hover);

  setStyleSheet(css);
}

void SettingsDialog::SetShortcutStatus(const QString& status) {
  if (!hotkey_status_label_) return;
  hotkey_status_label_->setText(FormatShortcutText(status));
}

void SettingsDialog::ShowHotkeyNotice(const QString& message) {
  if (!hotkey_hint_label_) return;
  hotkey_hint_label_->setText(message);
  hotkey_hint_label_->setVisible(!message.isEmpty());
}

void SettingsDialog::SetGlobalHotkey(const QString& hotkey) {
  base_config_.global_hotkey = hotkey;
}

void SettingsDialog::AppendDirectoryRow(const CatalogDirectory& dir) {
  const int row = dirs_table_->rowCount();
  dirs_table_->insertRow(row);
  dirs_table_->setItem(row, 0, new QTableWidgetItem(dir.path));
  auto* depth_item = new QTableWidgetItem(QString::number(dir.max_depth));
  depth_item->setTextAlignment(Qt::AlignCenter);
  dirs_table_->setItem(row, 1, depth_item);
  dirs_table_->setItem(row, 2, new QTableWidgetItem(dir.extensions.join(", ")));

  auto* backing = new QTableWidgetItem();
  backing->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
  dirs_table_->setItem(row, 3, backing);

  auto* holder = new QWidget(dirs_table_);
  holder->setStyleSheet(QStringLiteral("background: transparent;"));
  auto* holder_layout = new QHBoxLayout(holder);
  holder_layout->setContentsMargins(4, 3, 4, 3);
  holder_layout->setAlignment(Qt::AlignCenter);

  auto* combo = new QComboBox(holder);
  combo->setObjectName(QStringLiteral("tableCombo"));
  combo->addItem(QStringLiteral("Files & Folders"));
  combo->addItem(QStringLiteral("Files only"));
  combo->addItem(QStringLiteral("Folders only"));
  combo->setCurrentIndex(dir.dirs_only ? 2 : (dir.include_dirs ? 0 : 1));
  connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this, backing](int idx) {
            const int r = backing->row();
            if (r >= 0) {
              dirs_table_->selectRow(r);
              UpdateDirectoryRowExtensionsState(r, idx == 2);
            }
          });
  holder_layout->addWidget(combo);
  dirs_table_->setCellWidget(row, 3, holder);

  UpdateDirectoryRowExtensionsState(row, dir.dirs_only);
}

void SettingsDialog::UpdateDirectoryRowExtensionsState(int row,
                                                       bool dirs_only) {
  QTableWidgetItem* ext_item = dirs_table_ ? dirs_table_->item(row, 2) : nullptr;
  if (!ext_item) return;

  if (dirs_only) {
    ext_item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
    ext_item->setForeground(
        QBrush(QColor(current_dark_mode_ ? "#64748b" : "#94a3b8")));
    ext_item->setToolTip(
        QStringLiteral("Extensions are ignored when indexing folders only"));
  } else {
    ext_item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled |
                       Qt::ItemIsEditable);
    ext_item->setData(Qt::ForegroundRole, QVariant());
    ext_item->setToolTip(QString());
  }
}

void SettingsDialog::OnAddDirectory() {
  QString dir = QFileDialog::getExistingDirectory(
      this, QStringLiteral("Select Catalog Folder"), QDir::homePath());
  if (dir.isEmpty()) return;
  AppendDirectoryRow(CatalogDirectory{dir, 2, {}, true, false});
  const int row = dirs_table_->rowCount() - 1;
  dirs_table_->selectRow(row);
  dirs_table_->scrollToBottom();
}

void SettingsDialog::OnRemoveDirectory() {
  const int row = dirs_table_->currentRow();
  if (row >= 0) {
    dirs_table_->removeRow(row);
    remove_dir_btn_->setEnabled(!dirs_table_->selectedItems().isEmpty());
  }
}

void SettingsDialog::PopulateQuicklinksTable(const QList<Quicklink>& links) {
  QSignalBlocker blocker(quicklinks_table_);
  quicklinks_table_->setRowCount(0);
  for (const Quicklink& ql : links) {
    const int row = quicklinks_table_->rowCount();
    quicklinks_table_->insertRow(row);
    auto* kw_item = new QTableWidgetItem(ql.keyword);
    kw_item->setData(Qt::UserRole, ql.id);
    quicklinks_table_->setItem(row, 0, kw_item);
    quicklinks_table_->setItem(row, 1, new QTableWidgetItem(ql.name));
    quicklinks_table_->setItem(row, 2, new QTableWidgetItem(ql.url_template));
  }
}

void SettingsDialog::RefreshFallbackCombo(const QString& preferred_id) {
  const QString target_id = preferred_id.isEmpty()
                                ? fallback_combo_->currentData().toString()
                                : preferred_id;
  fallback_combo_->clear();
  for (int r = 0; r < quicklinks_table_->rowCount(); ++r) {
    const QTableWidgetItem* kw_item = quicklinks_table_->item(r, 0);
    const QTableWidgetItem* name_item = quicklinks_table_->item(r, 1);
    const QTableWidgetItem* tpl_item = quicklinks_table_->item(r, 2);
    if (!kw_item || !name_item || !tpl_item) continue;
    const QString id = kw_item->data(Qt::UserRole).toString();
    const QString name = name_item->text().trimmed();
    const QString tpl = tpl_item->text().trimmed();
    if (!id.isEmpty() && !name.isEmpty() && IsAllowedWebUrl(tpl)) {
      fallback_combo_->addItem(name, id);
    }
  }
  int fb_idx = fallback_combo_->findData(target_id);
  if (fb_idx < 0 && fallback_combo_->count() > 0) {
    fb_idx = 0;
  }
  if (fb_idx >= 0) {
    fallback_combo_->setCurrentIndex(fb_idx);
  }
}

void SettingsDialog::OnAddQuicklink() {
  const QString new_id =
      "quicklink:" + QUuid::createUuid().toString(QUuid::Id128).left(8);
  int new_row = -1;
  {
    QSignalBlocker blocker(quicklinks_table_);
    new_row = quicklinks_table_->rowCount();
    quicklinks_table_->insertRow(new_row);
    auto* kw_item = new QTableWidgetItem(QStringLiteral("kw"));
    kw_item->setData(Qt::UserRole, new_id);
    quicklinks_table_->setItem(new_row, 0, kw_item);
    quicklinks_table_->setItem(
        new_row, 1, new QTableWidgetItem(QStringLiteral("Custom Search")));
    quicklinks_table_->setItem(new_row, 2,
                               new QTableWidgetItem(QStringLiteral(
                                   "https://example.com/search?q={query}")));
  }
  RefreshFallbackCombo();
  if (new_row >= 0) {
    quicklinks_table_->selectRow(new_row);
    quicklinks_table_->scrollToBottom();
  }
}

void SettingsDialog::OnRemoveQuicklink() {
  const int row = quicklinks_table_->currentRow();
  if (row >= 0) {
    quicklinks_table_->removeRow(row);
    remove_ql_btn_->setEnabled(!quicklinks_table_->selectedItems().isEmpty());
    RefreshFallbackCombo();
  }
}

void SettingsDialog::OnRestoreDefaultQuicklinks() {
  PopulateQuicklinksTable(DefaultQuicklinks());
  RefreshFallbackCombo(QStringLiteral("quicklink:google"));
}

void SettingsDialog::PopulateRunnerTable(const QList<RunnerCommand>& cmds) {
  QSignalBlocker blocker(runner_table_);
  runner_table_->setRowCount(0);
  for (const RunnerCommand& cmd : cmds) {
    const int row = runner_table_->rowCount();
    runner_table_->insertRow(row);
    auto* kw_item = new QTableWidgetItem(cmd.keyword);
    kw_item->setData(Qt::UserRole, cmd.id);
    runner_table_->setItem(row, 0, kw_item);
    runner_table_->setItem(row, 1, new QTableWidgetItem(cmd.program));
    runner_table_->setItem(row, 2, new QTableWidgetItem(cmd.arguments));
  }
}

void SettingsDialog::AppendRunnerRow(const QString& keyword,
                                     const QString& program,
                                     const QString& arguments,
                                     bool edit_keyword) {
  const QString new_id =
      "runner:" + QUuid::createUuid().toString(QUuid::Id128).left(8);
  const int new_row = runner_table_->rowCount();
  runner_table_->insertRow(new_row);
  auto* kw_item = new QTableWidgetItem(keyword);
  kw_item->setData(Qt::UserRole, new_id);
  runner_table_->setItem(new_row, 0, kw_item);
  runner_table_->setItem(new_row, 1, new QTableWidgetItem(program));
  runner_table_->setItem(new_row, 2, new QTableWidgetItem(arguments));
  runner_table_->selectRow(new_row);
  runner_table_->scrollToBottom();
  if (edit_keyword) {
    runner_table_->setCurrentCell(new_row, 0);
    runner_table_->editItem(kw_item);
  }
}

void SettingsDialog::OnAddRunner() {
  AppendRunnerRow(QStringLiteral("mycmd"), QString(), QStringLiteral("$$"),
                  true);
}

void SettingsDialog::OnBrowseRunner() {
  const QString file = QFileDialog::getOpenFileName(
      this, QStringLiteral("Select Program or Script"), QDir::homePath());
  if (file.isEmpty()) return;

  int row = runner_table_->currentRow();
  if (row < 0) {
    const QString base = QFileInfo(file).completeBaseName().simplified()
                             .replace(u' ', u'-')
                             .toLower();
    AppendRunnerRow(base.isEmpty() ? QStringLiteral("mycmd") : base,
                    QDir::toNativeSeparators(file), QString(), false);
    return;
  }
  if (runner_table_->item(row, 1)) {
    runner_table_->item(row, 1)->setText(QDir::toNativeSeparators(file));
  } else {
    runner_table_->setItem(row, 1,
                           new QTableWidgetItem(QDir::toNativeSeparators(file)));
  }
  runner_table_->selectRow(row);
}

void SettingsDialog::OnRemoveRunner() {
  const int row = runner_table_->currentRow();
  if (row >= 0) {
    runner_table_->removeRow(row);
    remove_runner_btn_->setEnabled(!runner_table_->selectedItems().isEmpty());
  }
}

void SettingsDialog::OnRestoreDefaultRunners() {
  PopulateRunnerTable(DefaultRunnerCommands());
}

bool SettingsDialog::IsPortableModeRequested() const {
  return portable_toggle_ && portable_toggle_->isChecked();
}

void SettingsDialog::accept() {
  if (quicklinks_table_) {
    for (int r = 0; r < quicklinks_table_->rowCount(); ++r) {
      const QString kw = quicklinks_table_->item(r, 0)
                             ? quicklinks_table_->item(r, 0)->text().trimmed()
                             : QString();
      const QString name = quicklinks_table_->item(r, 1)
                               ? quicklinks_table_->item(r, 1)->text().trimmed()
                               : QString();
      const QString raw_tpl =
          quicklinks_table_->item(r, 2)
              ? quicklinks_table_->item(r, 2)->text().trimmed()
              : QString();
      if (kw.isEmpty() && name.isEmpty() && raw_tpl.isEmpty()) {
        continue;
      }
      const QString sanitized = SanitizeQuicklinkUrlTemplate(raw_tpl);
      if (quicklinks_table_->item(r, 2) && sanitized != raw_tpl) {
        quicklinks_table_->item(r, 2)->setText(sanitized);
      }
      if (name.isEmpty() || !IsAllowedWebUrl(sanitized)) {
        if (QAbstractButton* ql_btn = nav_group_->button(3)) {
          ql_btn->setChecked(true);
        }
        pages_->setCurrentIndex(3);
        quicklinks_table_->selectRow(r);
        QMessageBox::warning(
            this, tr("Invalid Quicklink"),
            QStringLiteral("Quicklink row %1 has an invalid name or URL "
                           "template (must be a valid http:// or https:// "
                           "URL without spaces):\n%2")
                .arg(r + 1)
                .arg(raw_tpl));
        return;
      }
    }
  }
  QDialog::accept();
}

AppConfig SettingsDialog::BuildUpdatedConfig() const {
  AppConfig out = base_config_;
  const int theme_id = theme_group_->checkedId();
  if (theme_id >= 0) {
    out.theme_mode = static_cast<ThemeMode>(theme_id);
  }
  if (language_combo_) {
    out.language = language_combo_->currentData().toString();
  }
  out.start_on_login = autostart_toggle_->isChecked();
  out.show_tray_icon = show_tray_icon_toggle_->isChecked();
  out.hide_on_focus_lost = hide_focus_toggle_->isChecked();
  out.remember_last_query = remember_query_toggle_->isChecked();
  out.show_preview_pane = preview_toggle_->isChecked();
  out.show_result_paths = show_paths_toggle_->isChecked();
  out.index_applications = apps_toggle_->isChecked();
  out.index_bookmarks = bookmarks_toggle_->isChecked();
  out.index_recent_files = recent_toggle_->isChecked();
  out.enable_clipboard_history = clipboard_toggle_->isChecked();
  out.always_center_horizontally = center_horiz_toggle_->isChecked();
  out.always_center_vertically = center_vert_toggle_->isChecked();
  out.clipboard_history_limit = clipboard_limit_stepper_->value();
  out.max_visible_results = max_results_stepper_->value();

  QList<CatalogDirectory> dirs;
  for (int r = 0; r < dirs_table_->rowCount(); ++r) {
    QString path = dirs_table_->item(r, 0)
                       ? dirs_table_->item(r, 0)->text().trimmed()
                       : QString();
    if (path.isEmpty()) continue;
    int depth = dirs_table_->item(r, 1)
                    ? std::clamp(dirs_table_->item(r, 1)->text().toInt(), 0, 6)
                    : 2;
    QString ext_raw =
        dirs_table_->item(r, 2) ? dirs_table_->item(r, 2)->text() : QString();
    QStringList exts;
    for (const QString& part : ext_raw.split(',', Qt::SkipEmptyParts)) {
      QString e = part.trimmed().toLower();
      if (!e.isEmpty()) exts.append(e);
    }
    bool include_dirs = true;
    bool dirs_only = false;
    if (QWidget* w = dirs_table_->cellWidget(r, 3)) {
      if (auto* combo = w->findChild<QComboBox*>()) {
        const int idx = combo->currentIndex();
        if (idx == 1) {
          include_dirs = false;
          dirs_only = false;
        } else if (idx == 2) {
          include_dirs = true;
          dirs_only = true;
        } else {
          include_dirs = true;
          dirs_only = false;
        }
      }
    }
    dirs.append(CatalogDirectory{path, depth, exts, include_dirs, dirs_only});
  }
  out.catalog_directories = std::move(dirs);

  QList<Quicklink> links;
  for (int r = 0; r < quicklinks_table_->rowCount(); ++r) {
    QString kw = quicklinks_table_->item(r, 0)
                     ? quicklinks_table_->item(r, 0)->text().trimmed()
                     : QString();
    QString id =
        quicklinks_table_->item(r, 0)
            ? quicklinks_table_->item(r, 0)->data(Qt::UserRole).toString()
            : QString();
    QString name = quicklinks_table_->item(r, 1)
                       ? quicklinks_table_->item(r, 1)->text().trimmed()
                       : QString();
    QString tpl =
        quicklinks_table_->item(r, 2)
            ? SanitizeQuicklinkUrlTemplate(quicklinks_table_->item(r, 2)->text())
            : QString();
    if (name.isEmpty() || !IsAllowedWebUrl(tpl)) continue;
    if (id.isEmpty()) {
      id = "quicklink:" + QUuid::createUuid().toString(QUuid::Id128).left(8);
    }
    links.append(Quicklink{id, name, kw, tpl, QStringLiteral("builtin:web")});
  }
  if (!links.isEmpty()) {
    out.quicklinks = std::move(links);
  }
  QString fb = fallback_combo_->currentData().toString();
  if (!fb.isEmpty()) {
    out.fallback_quicklink_id = fb;
  }

  QList<RunnerCommand> runners;
  for (int r = 0; r < runner_table_->rowCount(); ++r) {
    QString kw = runner_table_->item(r, 0)
                     ? runner_table_->item(r, 0)->text().trimmed()
                     : QString();
    QString id =
        runner_table_->item(r, 0)
            ? runner_table_->item(r, 0)->data(Qt::UserRole).toString()
            : QString();
    QString prog = runner_table_->item(r, 1)
                       ? runner_table_->item(r, 1)->text().trimmed()
                       : QString();
    QString args =
        runner_table_->item(r, 2) ? runner_table_->item(r, 2)->text() : QString();
    if (id.isEmpty()) {
      id = "runner:" + QUuid::createUuid().toString(QUuid::Id128).left(8);
    }
    RunnerCommand cmd{id, kw, kw, prog, args};
    if (IsValidRunnerCommand(cmd)) {
      runners.append(std::move(cmd));
    }
  }
  out.runner_commands = std::move(runners);
  return out;
}

}  // namespace launchy
