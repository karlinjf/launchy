#include "ui/settings_dialog.h"

#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QDir>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QPainter>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QUuid>
#include <QVBoxLayout>
#include <algorithm>

#include "core/quicklinks.h"
#include "ui/theme.h"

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
  setWindowTitle(QStringLiteral("Launchy Settings"));
  resize(760, 520);
  setMinimumSize(680, 460);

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

  const QStringList nav_labels = {QStringLiteral("General"),
                                  QStringLiteral("Catalog"),
                                  QStringLiteral("Quicklinks")};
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

  auto* gen_title = new QLabel(QStringLiteral("General"), general_page);
  gen_title->setObjectName(QStringLiteral("pageTitle"));
  auto* gen_sub = new QLabel(
      QStringLiteral("Appearance, behavior, global shortcut, and sources"),
      general_page);
  gen_sub->setObjectName(QStringLiteral("pageSubtitle"));
  gen_layout->addWidget(gen_title);
  gen_layout->addWidget(gen_sub);

  // Appearance & Behavior Card
  gen_layout->addWidget(
      MakeSectionLabel(QStringLiteral("APPEARANCE & BEHAVIOR"), general_page));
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
      MakeSettingRow(QStringLiteral("Theme"),
                     QStringLiteral("Follow system appearance or pick a mode"),
                     seg_frame, behavior_card));
  behavior_layout->addWidget(MakeCardDivider(behavior_card));

  hide_focus_toggle_ = new ToggleSwitch(behavior_card);
  hide_focus_toggle_->setChecked(config.hide_on_focus_lost);
  toggles_.append(hide_focus_toggle_);
  behavior_layout->addWidget(MakeSettingRow(
      QStringLiteral("Hide on focus lost"),
      QStringLiteral("Dismiss Launchy when clicking another window"),
      hide_focus_toggle_, behavior_card));
  behavior_layout->addWidget(MakeCardDivider(behavior_card));

  preview_toggle_ = new ToggleSwitch(behavior_card);
  preview_toggle_->setChecked(config.show_preview_pane);
  toggles_.append(preview_toggle_);
  behavior_layout->addWidget(MakeSettingRow(
      QStringLiteral("Split-pane preview"),
      QStringLiteral("Show item details beside search results (Ctrl+P)"),
      preview_toggle_, behavior_card));
  behavior_layout->addWidget(MakeCardDivider(behavior_card));

  max_results_stepper_ = new NumberStepper(3, 12, 1, behavior_card);
  max_results_stepper_->setValue(config.max_visible_results);
  behavior_layout->addWidget(
      MakeSettingRow(QStringLiteral("Visible results"),
                     QStringLiteral("Maximum rows shown before scrolling"),
                     max_results_stepper_, behavior_card));
  behavior_layout->addWidget(MakeCardDivider(behavior_card));

  autostart_toggle_ = new ToggleSwitch(behavior_card);
  autostart_toggle_->setChecked(config.start_on_login);
  toggles_.append(autostart_toggle_);
  behavior_layout->addWidget(MakeSettingRow(
      QStringLiteral("Start on login"),
      QStringLiteral("Launch quietly in the background when you sign in"),
      autostart_toggle_, behavior_card));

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

  // Indexed Sources Card
  gen_layout->addWidget(
      MakeSectionLabel(QStringLiteral("INDEXED SOURCES"), general_page));
  auto* sources_card = new QFrame(general_page);
  sources_card->setObjectName(QStringLiteral("card"));
  auto* sources_layout = new QVBoxLayout(sources_card);
  sources_layout->setContentsMargins(0, 0, 0, 0);
  sources_layout->setSpacing(0);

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

  gen_layout->addWidget(sources_card);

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
  gen_layout->addStretch(1);

  general_scroll->setWidget(general_page);
  pages_->addWidget(general_scroll);

  // --- Page 1: Catalog ---
  auto* catalog_page = new QWidget(pages_);
  catalog_page->setObjectName(QStringLiteral("pageContent"));
  auto* cat_layout = new QVBoxLayout(catalog_page);
  cat_layout->setContentsMargins(28, 24, 28, 20);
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
       QStringLiteral("Extensions"), QStringLiteral("Subfolders")});
  dirs_table_->horizontalHeader()->setSectionResizeMode(0,
                                                        QHeaderView::Stretch);
  dirs_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
  dirs_table_->setColumnWidth(1, 62);
  dirs_table_->horizontalHeader()->setSectionResizeMode(
      2, QHeaderView::Interactive);
  dirs_table_->setColumnWidth(2, 124);
  dirs_table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Fixed);
  dirs_table_->setColumnWidth(3, 92);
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
    h3->setToolTip(
        QStringLiteral("Include subfolders themselves as searchable results"));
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

  auto* cat_note = new QLabel(
      QStringLiteral("Installed applications (XDG, Flatpak, and Snap .desktop "
                     "entries) are indexed automatically."),
      catalog_page);
  cat_note->setObjectName(QStringLiteral("hintLabel"));
  cat_note->setWordWrap(true);
  cat_layout->addWidget(cat_note);

  pages_->addWidget(catalog_page);

  // --- Page 2: Quicklinks ---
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

  body->addWidget(pages_, 1);
  root->addLayout(body, 1);

  // Bottom action bar
  auto* footer = new QFrame(this);
  footer->setObjectName(QStringLiteral("footerBar"));
  auto* footer_layout = new QHBoxLayout(footer);
  footer_layout->setContentsMargins(20, 12, 20, 12);
  footer_layout->setSpacing(10);
  footer_layout->addStretch(1);

  auto* cancel_btn = new QPushButton(QStringLiteral("Cancel"), footer);
  cancel_btn->setObjectName(QStringLiteral("secondaryButton"));
  cancel_btn->setCursor(Qt::PointingHandCursor);
  connect(cancel_btn, &QPushButton::clicked, this, &QDialog::reject);

  auto* save_btn = new QPushButton(QStringLiteral("Save Changes"), footer);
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
        if (auto* sw = w->findChild<ToggleSwitch*>()) {
          sw->SetDarkMode(dark_mode);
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
      dark_mode ? "rgba(148, 163, 184, 0.30)" : "rgba(100, 116, 139, 0.28)";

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
      width: 6px;
      background: transparent;
      margin: 4px 2px;
    }
    QScrollBar::handle:vertical {
      background: %20;
      border-radius: 3px;
      min-height: 24px;
    }
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
      height: 0px;
    }
  )")
          .arg(bg, sidebar_bg, card_bg, border, text_primary, text_secondary,
               text_muted, nav_active_bg, nav_active_fg, accent, badge_bg,
               badge_border, hover_bg, divider, elevated_bg, accent_hover,
               danger_fg, danger_bg, sel_bg, scrollbar);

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
  holder_layout->setContentsMargins(0, 0, 0, 0);
  holder_layout->setAlignment(Qt::AlignCenter);

  auto* sw = new ToggleSwitch(holder);
  sw->setChecked(dir.include_dirs);
  sw->SetDarkMode(current_dark_mode_);
  connect(sw, &ToggleSwitch::toggled, this, [this, backing](bool /*checked*/) {
    const int r = backing->row();
    if (r >= 0) dirs_table_->selectRow(r);
  });
  holder_layout->addWidget(sw);
  dirs_table_->setCellWidget(row, 3, holder);
}

void SettingsDialog::OnAddDirectory() {
  QString dir = QFileDialog::getExistingDirectory(
      this, QStringLiteral("Select Catalog Folder"), QDir::homePath());
  if (dir.isEmpty()) return;
  AppendDirectoryRow(CatalogDirectory{dir, 2, {}, true});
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

AppConfig SettingsDialog::BuildUpdatedConfig() const {
  AppConfig out = base_config_;
  const int theme_id = theme_group_->checkedId();
  if (theme_id >= 0) {
    out.theme_mode = static_cast<ThemeMode>(theme_id);
  }
  out.start_on_login = autostart_toggle_->isChecked();
  out.hide_on_focus_lost = hide_focus_toggle_->isChecked();
  out.show_preview_pane = preview_toggle_->isChecked();
  out.index_bookmarks = bookmarks_toggle_->isChecked();
  out.index_recent_files = recent_toggle_->isChecked();
  out.enable_clipboard_history = clipboard_toggle_->isChecked();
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
    bool include_dirs = false;
    if (QWidget* w = dirs_table_->cellWidget(r, 3)) {
      if (auto* sw = w->findChild<ToggleSwitch*>()) {
        include_dirs = sw->isChecked();
      }
    }
    dirs.append(CatalogDirectory{path, depth, exts, include_dirs});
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
    QString tpl = quicklinks_table_->item(r, 2)
                      ? quicklinks_table_->item(r, 2)->text().trimmed()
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
  return out;
}

}  // namespace launchy
