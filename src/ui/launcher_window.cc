#include "ui/launcher_window.h"

#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCursor>
#ifndef Q_OS_WIN
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#endif
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QMoveEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPen>
#include <QPixmap>
#include <QScreen>
#include <QStyleHints>
#include <QThread>
#include <QThreadPool>
#include <QVBoxLayout>
#include <QWindow>
#include <algorithm>
#include <cstdio>
#include <cstring>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "app/translator.h"
#include "core/window_position.h"
#include "ui/settings_dialog.h"

#ifndef LAUNCHY_VERSION
#define LAUNCHY_VERSION "3.0"
#endif

namespace launchy {
namespace {

constexpr int kBarWidth = 660;
constexpr int kPreviewWidth = 280;
constexpr int kBarHeight = 74;
constexpr int kFooterHeight = 30;

class DragRegion : public QWidget {
 public:
  explicit DragRegion(LauncherWindow* launcher, QWidget* parent = nullptr)
      : QWidget(parent), launcher_(launcher) {
    setCursor(Qt::OpenHandCursor);
  }

 protected:
  void mousePressEvent(QMouseEvent* event) override {
    if (event->button() == Qt::LeftButton && launcher_) {
      const bool is_wayland = QGuiApplication::platformName().contains(
          QStringLiteral("wayland"), Qt::CaseInsensitive);
      if (is_wayland) {
        launcher_->BeginSystemMove();
        if (launcher_->windowHandle() &&
            launcher_->windowHandle()->startSystemMove()) {
          event->accept();
          return;
        }
        launcher_->EndSystemMove();
      } else {
        dragging_ = true;
        drag_offset_ = event->globalPosition().toPoint() -
                       launcher_->frameGeometry().topLeft();
        setCursor(Qt::ClosedHandCursor);
        launcher_->BeginManualDrag();
        event->accept();
        return;
      }
    }
    QWidget::mousePressEvent(event);
  }

  void mouseMoveEvent(QMouseEvent* event) override {
    if (dragging_ && (event->buttons() & Qt::LeftButton) && launcher_) {
      launcher_->MoveDuringDrag(event->globalPosition().toPoint() -
                                drag_offset_);
      event->accept();
      return;
    }
    QWidget::mouseMoveEvent(event);
  }

  void mouseReleaseEvent(QMouseEvent* event) override {
    if (dragging_ && event->button() == Qt::LeftButton) {
      dragging_ = false;
      setCursor(Qt::OpenHandCursor);
      if (launcher_) {
        launcher_->EndManualDrag();
      }
      event->accept();
      return;
    }
    QWidget::mouseReleaseEvent(event);
  }

 private:
  LauncherWindow* launcher_;
  QPoint drag_offset_;
  bool dragging_ = false;
};

QPixmap LoadBrandIconPixmap(int logical_px, qreal dpr) {
  const qreal scale = std::max(dpr, 2.0);
  QIcon icon(QStringLiteral(":/icons/net.launchy.Launchy.svg"));
  QPixmap pm = icon.pixmap(QSize(logical_px, logical_px), scale);
  if (pm.isNull()) {
    QIcon theme_icon = QIcon::fromTheme(QStringLiteral("net.launchy.Launchy"));
    pm = theme_icon.pixmap(QSize(logical_px, logical_px), scale);
  }
  return pm;
}

}  // namespace

SearchLineEdit::SearchLineEdit(QWidget* parent) : QLineEdit(parent) {}

QString SearchLineEdit::EffectiveText() const {
  const QString committed = text();
  if (preedit_text_.isEmpty()) {
    return committed;
  }
  if (hasSelectedText()) {
    const int sel_start = selectionStart();
    const int sel_len = selectedText().size();
    if (sel_start >= 0 && sel_start + sel_len <= committed.size()) {
      return committed.left(sel_start) + preedit_text_ +
             committed.mid(sel_start + sel_len);
    }
  }
  const int pos =
      std::clamp(cursorPosition(), 0, static_cast<int>(committed.size()));
  return committed.left(pos) + preedit_text_ + committed.mid(pos);
}

void SearchLineEdit::ClearPreedit() { preedit_text_.clear(); }

void SearchLineEdit::inputMethodEvent(QInputMethodEvent* ev) {
  const QString prev_effective = EffectiveText();
  const QString prev_text = text();
  preedit_text_ = ev ? ev->preeditString() : QString();
  QLineEdit::inputMethodEvent(ev);
  if (text() == prev_text && EffectiveText() != prev_effective) {
    emit CompositionChanged();
  }
}

bool SearchLineEdit::event(QEvent* ev) {
  if (ev->type() == QEvent::KeyPress) {
    auto* key_ev = static_cast<QKeyEvent*>(ev);
    const int key = key_ev->key();
    const Qt::KeyboardModifiers mods = key_ev->modifiers();

    if (key == Qt::Key_Tab) {
      emit TabPressed();
      return true;
    }
    if (key == Qt::Key_Escape) {
      emit EscapePressed();
      return true;
    }
    if (key == Qt::Key_Down) {
      emit DownPressed();
      return true;
    }
    if (key == Qt::Key_Up) {
      emit UpPressed();
      return true;
    }
    if ((key == Qt::Key_Return || key == Qt::Key_Enter) &&
        (mods & Qt::AltModifier)) {
      emit AltEnterPressed();
      return true;
    }
    if ((key == Qt::Key_Return || key == Qt::Key_Enter) &&
        (mods & Qt::ControlModifier) && (mods & Qt::ShiftModifier)) {
      emit CtrlShiftEnterPressed();
      return true;
    }
    if ((key == Qt::Key_Return || key == Qt::Key_Enter) &&
        (mods & Qt::ControlModifier)) {
      emit CtrlEnterPressed();
      return true;
    }
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
      emit EnterPressed();
      return true;
    }
    if (key == Qt::Key_K && (mods & Qt::ControlModifier)) {
      emit ActionMenuRequested();
      return true;
    }
    if (key == Qt::Key_P && (mods & Qt::ControlModifier)) {
      emit PreviewToggleRequested();
      return true;
    }
    if (key == Qt::Key_Comma && (mods & Qt::ControlModifier)) {
      emit SettingsRequested();
      return true;
    }
    if (key == Qt::Key_C && (mods & Qt::ControlModifier) &&
        !hasSelectedText()) {
      emit CopyShortcutPressed();
      return true;
    }
    if (key == Qt::Key_Delete && (mods & Qt::ShiftModifier)) {
      emit DemoteShortcutPressed();
      return true;
    }
    if (key == Qt::Key_Backspace && text().isEmpty() &&
        preedit_text_.isEmpty()) {
      emit BackspaceOnEmpty();
      return true;
    }
  }
  return QLineEdit::event(ev);
}

LauncherWindow::LauncherWindow(std::unique_ptr<Platform> platform,
                               AppConfig config, HistoryDb* history_db,
                               QWidget* parent)
    : QWidget(parent,
              Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool),
      platform_(std::move(platform)),
      config_(std::move(config)),
      history_db_(history_db),
      clipboard_history_(config_.clipboard_history_limit) {
  setAttribute(Qt::WA_TranslucentBackground, true);
  setWindowTitle("Launchy");
  setFixedSize(kBarWidth, kBarHeight);

  config_.start_on_login = platform_->IsAutostartEnabled();
  engine_.SetQuicklinks(config_.quicklinks);
  engine_.SetRunnerCommands(config_.runner_commands);
  engine_.SetFallbackQuicklinkId(config_.fallback_quicklink_id);
  engine_.SetClipboardHistoryEnabled(config_.enable_clipboard_history);
  if (history_db_) {
    engine_.SetUsageStats(history_db_->LoadUsageStats());
    engine_.SetQueryChoices(history_db_->LoadQueryChoices());
    engine_.SetRecentIds(history_db_->LoadRecentItemIds(20));
  }

  model_ = new ResultModel(this);
  model_->SetCompactRows(!config_.show_result_paths);
  delegate_ = new ResultDelegate(&icon_cache_, this);
  delegate_->SetShowPaths(config_.show_result_paths);

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  // Top bar
  auto* top_bar = new DragRegion(this, this);
  top_bar->setFixedHeight(kBarHeight);
  auto* top_layout = new QHBoxLayout(top_bar);
  top_layout->setContentsMargins(16, 12, 16, 12);
  top_layout->setSpacing(10);

  auto* drag_badge = new QWidget(top_bar);
  auto* badge_layout = new QHBoxLayout(drag_badge);
  badge_layout->setContentsMargins(0, 0, 0, 0);
  badge_label_ = new QLabel(drag_badge);
  badge_label_->setAlignment(Qt::AlignCenter);
  if (QPixmap brand_pm = LoadBrandIconPixmap(36, devicePixelRatioF());
      !brand_pm.isNull()) {
    badge_label_->setPixmap(brand_pm);
    badge_label_->setFixedSize(36, 36);
  } else {
    badge_label_->setText(QStringLiteral("L"));
  }
  badge_layout->addWidget(badge_label_);
  top_layout->addWidget(drag_badge, 0, Qt::AlignVCenter);

  pill_label_ = new QLabel(top_bar);
  pill_label_->hide();
  top_layout->addWidget(pill_label_, 0, Qt::AlignVCenter);

  input_ = new SearchLineEdit(top_bar);
  input_->setPlaceholderText(
      tr("Search apps, files, calc, ~/path, or press ↓"));
  top_layout->addWidget(input_, 1, Qt::AlignVCenter);
  root->addWidget(top_bar);

  // Divider
  divider_ = new QFrame(this);
  divider_->setFixedHeight(1);
  divider_->hide();
  root->addWidget(divider_);

  // Body (results list + collapsible split-pane preview)
  body_widget_ = new QWidget(this);
  auto* body_layout = new QHBoxLayout(body_widget_);
  body_layout->setContentsMargins(0, 0, 0, 0);
  body_layout->setSpacing(0);

  results_view_ = new QListView(body_widget_);
  results_view_->setModel(model_);
  results_view_->setItemDelegate(delegate_);
  results_view_->setFocusPolicy(Qt::NoFocus);
  results_view_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  results_view_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  results_view_->setMouseTracking(true);
  results_view_->setUniformItemSizes(false);
  body_layout->addWidget(results_view_, 1);

  preview_pane_ = new PreviewPane(&icon_cache_, body_widget_);
  preview_pane_->hide();
  body_layout->addWidget(preview_pane_, 0);

  body_widget_->hide();
  root->addWidget(body_widget_);

  // Footer
  footer_ = new DragRegion(this, this);
  footer_->setFixedHeight(kFooterHeight);
  auto* footer_layout = new QHBoxLayout(footer_);
  footer_layout->setContentsMargins(14, 0, 14, 0);
  status_label_ = new QLabel(tr("Ready"), footer_);
  hints_label_ = new QLabel(footer_);
  footer_layout->addWidget(status_label_, 1, Qt::AlignVCenter);
  footer_layout->addWidget(hints_label_, 0, Qt::AlignVCenter);
  footer_->hide();
  root->addWidget(footer_);

  connect(input_, &QLineEdit::textChanged, this,
          &LauncherWindow::OnTextChanged);
  connect(input_, &SearchLineEdit::CompositionChanged, this,
          [this]() { OnTextChanged(input_->EffectiveText()); });
  connect(input_, &SearchLineEdit::TabPressed, this,
          &LauncherWindow::OnTabPressed);
  connect(input_, &SearchLineEdit::EscapePressed, this,
          &LauncherWindow::OnEscapePressed);
  connect(input_, &SearchLineEdit::DownPressed, this,
          &LauncherWindow::OnDownPressed);
  connect(input_, &SearchLineEdit::UpPressed, this,
          &LauncherWindow::OnUpPressed);
  connect(input_, &SearchLineEdit::EnterPressed, this,
          &LauncherWindow::OnEnterPressed);
  connect(input_, &SearchLineEdit::AltEnterPressed, this,
          &LauncherWindow::OnAltEnterPressed);
  connect(input_, &SearchLineEdit::CtrlShiftEnterPressed, this,
          &LauncherWindow::OnCtrlShiftEnterPressed);
  connect(input_, &SearchLineEdit::CtrlEnterPressed, this,
          &LauncherWindow::OnCtrlEnterPressed);
  connect(input_, &SearchLineEdit::ActionMenuRequested, this,
          &LauncherWindow::OnActionMenuRequested);
  connect(input_, &SearchLineEdit::CopyShortcutPressed, this,
          &LauncherWindow::OnCopyShortcutPressed);
  connect(input_, &SearchLineEdit::DemoteShortcutPressed, this,
          &LauncherWindow::OnDemoteShortcutPressed);
  connect(input_, &SearchLineEdit::PreviewToggleRequested, this,
          &LauncherWindow::OnPreviewToggleRequested);
  connect(input_, &SearchLineEdit::SettingsRequested, this,
          &LauncherWindow::OnSettingsRequested);
  connect(input_, &SearchLineEdit::BackspaceOnEmpty, this,
          &LauncherWindow::OnBackspaceOnEmpty);
  connect(results_view_, &QListView::clicked, this,
          &LauncherWindow::OnItemClicked);
  connect(results_view_->selectionModel(), &QItemSelectionModel::currentChanged,
          this, &LauncherWindow::OnSelectionChanged);
  connect(&icon_cache_, &IconCache::IconLoaded, this, [this]() {
    if (!isVisible()) return;
    results_view_->viewport()->update();
    if (preview_pane_->isVisible()) {
      preview_pane_->RefreshIcon();
    }
  });

  if (QStyleHints* hints = QGuiApplication::styleHints()) {
    connect(hints, &QStyleHints::colorSchemeChanged, this,
            &LauncherWindow::OnColorSchemeChanged);
  }
  if (QClipboard* cb = QGuiApplication::clipboard()) {
    connect(cb, &QClipboard::dataChanged, this,
            &LauncherWindow::OnClipboardChanged);
  }
  SetupPortalAppearanceListener();
  ApplyTheme();
  SetupTray();
  UpdateTrayThemeChecks();

  SyncWatchPaths();
  rescan_debounce_.setSingleShot(true);
  rescan_debounce_.setInterval(600);
  connect(&watcher_, &QFileSystemWatcher::directoryChanged, this,
          [this](const QString& /*path*/) { rescan_debounce_.start(); });
  connect(&watcher_, &QFileSystemWatcher::fileChanged, this,
          [this](const QString& path) {
            if (QFileInfo::exists(path) && !watcher_.files().contains(path)) {
              watcher_.addPath(path);
            }
            rescan_debounce_.start();
          });
  connect(&rescan_debounce_, &QTimer::timeout, this,
          &LauncherWindow::StartAsyncCatalogScan);

  status_flash_timer_.setSingleShot(true);
  status_flash_timer_.setInterval(1500);
  connect(&status_flash_timer_, &QTimer::timeout, this, [this]() {
    pending_confirm_key_.clear();
    status_label_->setText(portal_status_);
  });

  position_save_timer_.setSingleShot(true);
  position_save_timer_.setInterval(400);
  connect(&position_save_timer_, &QTimer::timeout, this,
          &LauncherWindow::FlushPendingWindowPositionSave);

  idle_trim_timer_.setSingleShot(true);
  idle_trim_timer_.setInterval(5000);
  connect(&idle_trim_timer_, &QTimer::timeout, this,
          &LauncherWindow::TrimMemoryForIdle);

  StartAsyncCatalogScan();
}

LauncherWindow::~LauncherWindow() {
  alive_->store(false);
  rescan_debounce_.stop();
  idle_trim_timer_.stop();
  FlushPendingWindowPositionSave();
  if (tray_) {
    tray_->hide();
  }
  if (scan_thread_) {
    scan_thread_->requestInterruption();
    scan_thread_->wait();
  }
}

void LauncherWindow::SyncWatchPaths() {
  const QStringList existing_dirs = watcher_.directories();
  if (!existing_dirs.isEmpty()) {
    watcher_.removePaths(existing_dirs);
  }
  const QStringList existing_files = watcher_.files();
  if (!existing_files.isEmpty()) {
    watcher_.removePaths(existing_files);
  }

  if (config_.index_applications) {
    for (const QString& dir : platform_->GetApplicationWatchDirectories()) {
      if (QFileInfo::exists(dir)) {
        watcher_.addPath(dir);
      }
    }
  }
  for (const CatalogDirectory& spec : config_.catalog_directories) {
    QString expanded = spec.path;
    if (expanded == "~") {
      expanded = QDir::homePath();
    } else if (expanded.startsWith("~/") || expanded.startsWith("~\\")) {
      expanded = QDir::homePath() + expanded.mid(1);
    }
    if (QFileInfo::exists(expanded)) {
      watcher_.addPath(expanded);
    }
  }
  if (config_.index_bookmarks) {
    for (const QString& browser_dir : platform_->GetBookmarkWatchPaths()) {
      QDir bdir(browser_dir);
      if (!bdir.exists()) continue;
      for (const QFileInfo& prof :
           bdir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString bm_path =
            prof.absoluteFilePath() + QStringLiteral("/Bookmarks");
        if (QFileInfo::exists(bm_path)) {
          watcher_.addPath(bm_path);
        }
      }
    }
  }
  if (config_.index_recent_files) {
    const QString recent_path = platform_->RecentFilesWatchPath();
    if (!recent_path.isEmpty()) {
      const QString recent_parent = QFileInfo(recent_path).absolutePath();
      if (QFileInfo::exists(recent_parent)) {
        watcher_.addPath(recent_parent);
      }
      if (QFileInfo::exists(recent_path)) {
        watcher_.addPath(recent_path);
      }
    }
  }
}

void LauncherWindow::SetupTray() {
  if (!QSystemTrayIcon::isSystemTrayAvailable()) {
    return;
  }
#ifndef Q_OS_WIN
  QIcon tray_icon = QIcon::fromTheme(QStringLiteral("net.launchy.Launchy"));
  if (tray_icon.isNull()) {
    tray_icon = QIcon(QStringLiteral(":/icons/net.launchy.Launchy.svg"));
  }
#else
  QIcon tray_icon(QStringLiteral(":/icons/net.launchy.Launchy.svg"));
#endif
  if (tray_icon.isNull()) {
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(QColor(56, 130, 246));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(2, 2, 28, 28, 8, 8);
    p.setPen(Qt::white);
    QFont f = p.font();
    f.setBold(true);
    f.setPixelSize(14);
    p.setFont(f);
    p.drawText(pm.rect(), Qt::AlignCenter, "L");
    p.end();
    tray_icon = QIcon(pm);
  }

  tray_ = new QSystemTrayIcon(tray_icon, this);
  tray_->setToolTip(QStringLiteral("Launchy v") +
                    QStringLiteral(LAUNCHY_VERSION));
  auto* menu = new QMenu(this);
  tray_toggle_action_ = menu->addAction(tr("Toggle Launchy"));
  tray_settings_action_ = menu->addAction(tr("Settings..."));
  preview_toggle_action_ = menu->addAction(tr("Show Preview Pane"));
  preview_toggle_action_->setCheckable(true);
  preview_toggle_action_->setChecked(config_.show_preview_pane);
  tray_rebuild_action_ = menu->addAction(tr("Rebuild Catalog"));
  tray_hotkey_action_ = menu->addAction(tr("Configure Hotkey"));

  tray_theme_menu_ = menu->addMenu(tr("Theme"));
  auto* theme_group = new QActionGroup(tray_theme_menu_);
  theme_group->setExclusive(true);
  theme_system_action_ = tray_theme_menu_->addAction(tr("System (Auto)"));
  theme_light_action_ = tray_theme_menu_->addAction(tr("Light"));
  theme_dark_action_ = tray_theme_menu_->addAction(tr("Dark"));
  for (QAction* act :
       {theme_system_action_, theme_light_action_, theme_dark_action_}) {
    act->setCheckable(true);
    theme_group->addAction(act);
  }
  connect(theme_system_action_, &QAction::triggered, this,
          [this]() { SetThemeMode(ThemeMode::kSystem); });
  connect(theme_light_action_, &QAction::triggered, this,
          [this]() { SetThemeMode(ThemeMode::kLight); });
  connect(theme_dark_action_, &QAction::triggered, this,
          [this]() { SetThemeMode(ThemeMode::kDark); });

  menu->addSeparator();
  tray_quit_action_ = menu->addAction(tr("Quit"));

  connect(tray_toggle_action_, &QAction::triggered, this,
          [this]() { ToggleLauncher("tray", ""); });
  connect(tray_settings_action_, &QAction::triggered, this,
          &LauncherWindow::OnSettingsRequested);
  connect(preview_toggle_action_, &QAction::triggered, this,
          &LauncherWindow::OnPreviewToggleRequested);
  connect(tray_rebuild_action_, &QAction::triggered, this,
          &LauncherWindow::StartAsyncCatalogScan);
  connect(tray_hotkey_action_, &QAction::triggered, this,
          &LauncherWindow::ConfigureHotkeyRequested);
  connect(tray_quit_action_, &QAction::triggered, this,
          &LauncherWindow::QuitRequested);
  connect(tray_, &QSystemTrayIcon::activated, this,
          [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger ||
                reason == QSystemTrayIcon::DoubleClick) {
              ToggleLauncher("tray", "");
            }
          });
  tray_->setContextMenu(menu);
  tray_->setVisible(config_.show_tray_icon);
}

void LauncherWindow::RetranslateUi() {
  if (!chained_item_.has_value()) {
    input_->setPlaceholderText(
        tr("Search apps, files, calc, ~/path, or press ↓"));
  }
  if (tray_toggle_action_) {
    tray_toggle_action_->setText(tr("Toggle Launchy"));
  }
  if (tray_settings_action_) {
    tray_settings_action_->setText(tr("Settings..."));
  }
  if (preview_toggle_action_) {
    preview_toggle_action_->setText(tr("Show Preview Pane"));
  }
  if (tray_rebuild_action_) {
    tray_rebuild_action_->setText(tr("Rebuild Catalog"));
  }
  if (tray_hotkey_action_) {
    tray_hotkey_action_->setText(tr("Configure Hotkey"));
  }
  if (tray_theme_menu_) {
    tray_theme_menu_->setTitle(tr("Theme"));
  }
  if (theme_system_action_) {
    theme_system_action_->setText(tr("System (Auto)"));
  }
  if (theme_light_action_) {
    theme_light_action_->setText(tr("Light"));
  }
  if (theme_dark_action_) {
    theme_dark_action_->setText(tr("Dark"));
  }
  if (tray_quit_action_) {
    tray_quit_action_->setText(tr("Quit"));
  }
}

void LauncherWindow::SetupPortalAppearanceListener() {
#ifndef Q_OS_WIN
  QDBusConnection bus = QDBusConnection::sessionBus();
  if (!bus.isConnected()) {
    return;
  }

  bus.connect("org.freedesktop.portal.Desktop",
              "/org/freedesktop/portal/desktop",
              "org.freedesktop.portal.Settings", "SettingChanged", this,
              SLOT(OnPortalSettingChanged(QString, QString, QDBusVariant)));

  QDBusMessage msg = QDBusMessage::createMethodCall(
      "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
      "org.freedesktop.portal.Settings", "Read");
  msg << QStringLiteral("org.freedesktop.appearance")
      << QStringLiteral("color-scheme");
  auto* watcher = new QDBusPendingCallWatcher(bus.asyncCall(msg), this);
  connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
    watcher->deleteLater();
    QDBusPendingReply<QDBusVariant> reply = *watcher;
    if (!reply.isValid()) return;
    ApplyPortalColorScheme(reply.value());
  });
#endif
}

#ifndef Q_OS_WIN
void LauncherWindow::ApplyPortalColorScheme(const QDBusVariant& value) {
  QVariant inner = value.variant();
  if (inner.canConvert<QDBusVariant>()) {
    inner = inner.value<QDBusVariant>().variant();
  }
  bool ok = false;
  const uint val = inner.toUInt(&ok);
  if (ok && val == 1) {
    portal_dark_hint_ = true;
  } else if (ok && val == 2) {
    portal_dark_hint_ = false;
  } else {
    portal_dark_hint_.reset();
  }
  if (config_.theme_mode == ThemeMode::kSystem) {
    ApplyTheme();
    update();
  }
}

void LauncherWindow::OnPortalSettingChanged(const QString& ns,
                                            const QString& key,
                                            const QDBusVariant& value) {
  if (ns != "org.freedesktop.appearance" || key != "color-scheme") {
    return;
  }
  ApplyPortalColorScheme(value);
}
#endif

void LauncherWindow::OnColorSchemeChanged() {
  if (config_.theme_mode == ThemeMode::kSystem) {
    ApplyTheme();
    update();
  }
}

void LauncherWindow::SyncClipboardToEngine() {
  engine_.SetClipboardHistoryEnabled(config_.enable_clipboard_history);
  engine_.SetClipboardItems(
      clipboard_history_.ToCatalogItems(QDateTime::currentSecsSinceEpoch()));
}

void LauncherWindow::OnClipboardChanged() {
  if (!config_.enable_clipboard_history) {
    return;
  }
#ifdef Q_OS_WIN
  static const UINT fmt_exclude_monitor =
      ::RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
  static const UINT fmt_viewer_ignore =
      ::RegisterClipboardFormatW(L"Clipboard Viewer Ignore");
  static const UINT fmt_can_history =
      ::RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
  if ((fmt_exclude_monitor != 0 &&
       ::IsClipboardFormatAvailable(fmt_exclude_monitor) != FALSE) ||
      (fmt_viewer_ignore != 0 &&
       ::IsClipboardFormatAvailable(fmt_viewer_ignore) != FALSE)) {
    return;
  }
  if (fmt_can_history != 0 &&
      ::IsClipboardFormatAvailable(fmt_can_history) != FALSE) {
    if (::OpenClipboard(nullptr) != FALSE) {
      bool block = false;
      HANDLE h = ::GetClipboardData(fmt_can_history);
      if (h) {
        const SIZE_T sz = ::GlobalSize(h);
        if (sz >= sizeof(DWORD)) {
          const void* ptr = ::GlobalLock(h);
          if (ptr) {
            DWORD val = 0;
            std::memcpy(&val, ptr, sizeof(DWORD));
            ::GlobalUnlock(h);
            if (val == 0) {
              block = true;
            }
          }
        }
      }
      ::CloseClipboard();
      if (block) return;
    }
  }
#endif
  const QClipboard* cb = QGuiApplication::clipboard();
  if (!cb) return;
  const QMimeData* mime = cb->mimeData();
  if (!mime) return;
  if (mime->hasFormat(QStringLiteral("x-kde-passwordManagerHint")) ||
      mime->hasFormat(QStringLiteral("x-kde-clipboard-ignored")) ||
      mime->hasFormat(QStringLiteral("application/x-keepass")) ||
      mime->hasFormat(QStringLiteral("application/x-keepassxc")) ||
      mime->hasFormat(QStringLiteral("application/x-bitwarden")) ||
      mime->hasFormat(QStringLiteral("application/x-1password")) ||
      mime->hasFormat(QStringLiteral("org.nspasteboard.ConcealedType")) ||
      mime->hasFormat(QStringLiteral("org.nspasteboard.TransientType"))) {
    return;
  }
  const QString text = cb->text();
  if (clipboard_history_.Record(text, QDateTime::currentSecsSinceEpoch())) {
    SyncClipboardToEngine();
    if (isVisible()) {
      RefreshSearch();
    }
  }
}

void LauncherWindow::UpdateTrayThemeChecks() {
  if (theme_system_action_) {
    theme_system_action_->setChecked(config_.theme_mode == ThemeMode::kSystem);
  }
  if (theme_light_action_) {
    theme_light_action_->setChecked(config_.theme_mode == ThemeMode::kLight);
  }
  if (theme_dark_action_) {
    theme_dark_action_->setChecked(config_.theme_mode == ThemeMode::kDark);
  }
  if (preview_toggle_action_) {
    preview_toggle_action_->setChecked(config_.show_preview_pane);
  }
}

void LauncherWindow::SetThemeMode(ThemeMode mode) {
  config_.theme_mode = mode;
  ConfigStore::Save(config_);
  ApplyTheme();
  UpdateTrayThemeChecks();
  update();

  QString msg;
  switch (mode) {
    case ThemeMode::kDark:
      msg = QStringLiteral("Theme: Dark");
      break;
    case ThemeMode::kLight:
      msg = QStringLiteral("Theme: Light");
      break;
    case ThemeMode::kSystem:
      msg = QString("Theme: System (%1)").arg(dark_mode_ ? "Dark" : "Light");
      break;
  }
  FlashStatus(msg);
}

void LauncherWindow::ApplyTheme() {
  dark_mode_ = ResolveIsDarkMode(config_.theme_mode, portal_dark_hint_);
  palette_ = dark_mode_ ? MakeDarkPalette() : MakeLightPalette();
  delegate_->SetPalette(palette_);
  preview_pane_->SetPalette(palette_);

  auto rgba = [](const QColor& c) {
    return QString("rgba(%1, %2, %3, %4)")
        .arg(c.red())
        .arg(c.green())
        .arg(c.blue())
        .arg(c.alpha());
  };

  if (!badge_label_->pixmap().isNull()) {
    badge_label_->setStyleSheet(
        QStringLiteral("background: transparent; border: none; padding: 0;"));
  } else {
    badge_label_->setStyleSheet(
        QString("color: %1; font-size: 14px; font-weight: 700;"
                "background: %2; border: 1px solid %3;"
                "border-radius: 8px; padding: 5px 10px;")
            .arg(rgba(palette_.badge_text), rgba(palette_.badge_bg),
                 rgba(palette_.badge_border)));
  }

  pill_label_->setStyleSheet(
      QString("color: %1; font-size: 14px; font-weight: 600;"
              "background: %2; border: 1px solid %3;"
              "border-radius: 8px; padding: 5px 10px;")
          .arg(rgba(palette_.pill_text), rgba(palette_.pill_bg),
               rgba(palette_.pill_border)));

  QPalette input_pal = input_->palette();
  input_pal.setColor(QPalette::Text, palette_.text_primary);
  input_pal.setColor(QPalette::PlaceholderText, palette_.text_placeholder);
  input_->setPalette(input_pal);
  input_->setStyleSheet(
      QString("QLineEdit { background: transparent; border: none; color: %1; "
              "font-size: 21px; padding: 4px 6px; "
              "selection-background-color: %2; }")
          .arg(rgba(palette_.text_primary), rgba(palette_.input_selection_bg)));

  divider_->setStyleSheet(
      QString("background: %1; margin: 0 14px;").arg(rgba(palette_.divider)));

  results_view_->setStyleSheet(
      QString(
          "QListView { background: transparent; border: none; padding: 4px "
          "2px; outline: none; }"
          "QScrollBar:vertical { width: 6px; background: transparent; margin: "
          "4px 2px; }"
          "QScrollBar::handle:vertical { background: %1; border-radius: 3px; "
          "min-height: 20px; }"
          "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { "
          "height: 0px; }")
          .arg(rgba(palette_.scrollbar_handle)));

  const QString footer_style =
      QString("color: %1; font-size: 11px; background: transparent;")
          .arg(rgba(palette_.text_secondary));
  status_label_->setStyleSheet(footer_style);
  hints_label_->setStyleSheet(footer_style);
  results_view_->viewport()->update();
}

void LauncherWindow::StartAsyncCatalogScan() {
  if (scan_in_progress_) {
    rescan_pending_ = true;
    return;
  }
  scan_in_progress_ = true;
  rescan_pending_ = false;

  struct CatalogScanResult {
    QList<CatalogItem> apps;
    QList<CatalogItem> files;
    QList<CatalogItem> recent_files;
    QList<CatalogItem> bookmarks;
    bool completed = false;
  };

  auto results = std::make_shared<CatalogScanResult>();
  Platform* raw_platform = platform_.get();
  const AppConfig config_copy = config_;
  QThread* worker = QThread::create([raw_platform, config_copy, results]() {
    auto interrupted = []() {
      return QThread::currentThread()->isInterruptionRequested();
    };
    if (interrupted()) return;
    results->apps = config_copy.index_applications
                        ? raw_platform->ScanApplications()
                        : QList<CatalogItem>{};
    if (interrupted()) return;
    results->files =
        raw_platform->ScanUserCatalog(config_copy.catalog_directories, 4000);
    if (interrupted()) return;
    results->recent_files = config_copy.index_recent_files
                                ? raw_platform->ScanRecentFiles(80)
                                : QList<CatalogItem>{};
    if (interrupted()) return;
    results->bookmarks = config_copy.index_bookmarks
                             ? raw_platform->ScanBookmarks()
                             : QList<CatalogItem>{};
    if (interrupted()) return;
    results->completed = true;
  });
  scan_thread_ = worker;
  connect(worker, &QThread::finished, worker, &QObject::deleteLater);
  connect(worker, &QThread::finished, this, [this, worker, results]() {
    if (scan_thread_ == worker) {
      scan_thread_.clear();
    }
    if (worker->isInterruptionRequested() || !results->completed) {
      scan_in_progress_ = false;
      if (rescan_pending_) {
        rescan_pending_ = false;
        StartAsyncCatalogScan();
      }
      return;
    }
    OnCatalogScanned(std::move(results->apps), std::move(results->files),
                     std::move(results->recent_files),
                     std::move(results->bookmarks));
  });
  worker->start();
}

void LauncherWindow::OnCatalogScanned(QList<CatalogItem> apps,
                                      QList<CatalogItem> files,
                                      QList<CatalogItem> recent_files,
                                      QList<CatalogItem> bookmarks) {
  scan_in_progress_ = false;
  std::fprintf(stderr,
               "[catalog] indexed %lld apps, %lld files, %lld recent, %lld "
               "bookmarks\n",
               static_cast<long long>(apps.size()),
               static_cast<long long>(files.size()),
               static_cast<long long>(recent_files.size()),
               static_cast<long long>(bookmarks.size()));
  engine_.SetApplications(std::move(apps));
  engine_.SetCatalogFiles(std::move(files));
  engine_.SetRecentFiles(std::move(recent_files));
  engine_.SetBookmarks(std::move(bookmarks));
  if (isVisible()) {
    RefreshSearch();
  } else if (!settings_open_) {
    idle_trim_timer_.start();
  }
  if (rescan_pending_) {
    rescan_pending_ = false;
    StartAsyncCatalogScan();
  }
}

void LauncherWindow::SetPortalStatus(const QString& status) {
  portal_status_ = status;
  if (!status_flash_timer_.isActive()) {
    status_label_->setText(portal_status_);
  }
  emit PortalStatusChanged(status);
}

void LauncherWindow::OnHotkeyConfigureNotice(const QString& message) {
  FlashStatus(message, 6000);
  emit HotkeyConfigureNotice(message);
}

void LauncherWindow::SetGlobalHotkey(const QString& hotkey) {
  FlushPendingWindowPositionSave();
  config_.global_hotkey = hotkey;
  AppConfig saved = ConfigStore::LoadOrCreateDefault();
  saved.global_hotkey = hotkey;
  ConfigStore::Save(saved);
  emit GlobalHotkeyUpdated(hotkey);
}

void LauncherWindow::FlushPendingWindowPositionSave() {
  position_save_timer_.stop();
  if (!position_dirty_) return;
  position_dirty_ = false;
  ConfigStore::Save(config_);
}

void LauncherWindow::TrimMemoryForIdle() {
  if (isVisible() || settings_open_ || scan_in_progress_) {
    return;
  }
  icon_cache_.TrimForIdle();
  if (history_db_) {
    history_db_->TrimMemory();
  }
#ifdef Q_OS_WIN
  ::SetProcessWorkingSetSize(::GetCurrentProcess(), static_cast<SIZE_T>(-1),
                             static_cast<SIZE_T>(-1));
#endif
}

void LauncherWindow::PositionLauncherWindow() {
  if (QGuiApplication::platformName().contains(QStringLiteral("wayland"),
                                               Qt::CaseInsensitive)) {
    return;
  }

  QList<QRect> available_screens;
  for (QScreen* s : QGuiApplication::screens()) {
    if (s) available_screens.append(s->availableGeometry());
  }
  QScreen* cursor_screen = QGuiApplication::screenAt(QCursor::pos());
  if (!cursor_screen) cursor_screen = QGuiApplication::primaryScreen();
  const QRect cursor_rect =
      cursor_screen ? cursor_screen->availableGeometry() : QRect();

  const QPoint target = ComputeLauncherPosition(
      QSize(kBarWidth, kBarHeight), available_screens, cursor_rect,
      config_.window_pos_x, config_.window_pos_y,
      config_.always_center_horizontally, config_.always_center_vertically);

  programmatic_move_ = true;
  last_programmatic_pos_ = target;
  move(target);
  programmatic_move_ = false;
}

void LauncherWindow::moveEvent(QMoveEvent* ev) {
  QWidget::moveEvent(ev);
  if (programmatic_move_ || !isVisible() ||
      QGuiApplication::platformName().contains(QStringLiteral("wayland"),
                                               Qt::CaseInsensitive)) {
    return;
  }
  const QPoint current = pos();
  if (last_programmatic_pos_.has_value() && current == *last_programmatic_pos_) {
    return;
  }
  last_programmatic_pos_.reset();
  if (config_.window_pos_x != current.x() ||
      config_.window_pos_y != current.y()) {
    config_.window_pos_x = current.x();
    config_.window_pos_y = current.y();
    position_dirty_ = true;
    position_save_timer_.start();
  }
}

void LauncherWindow::BeginManualDrag() { dragging_ = true; }

void LauncherWindow::MoveDuringDrag(const QPoint& desired_pos) {
  QList<QRect> available_screens;
  for (QScreen* s : QGuiApplication::screens()) {
    if (s) available_screens.append(s->availableGeometry());
  }
  QScreen* cursor_screen = QGuiApplication::screenAt(QCursor::pos());
  if (!cursor_screen) cursor_screen = QGuiApplication::primaryScreen();
  const QRect cursor_rect =
      cursor_screen ? cursor_screen->availableGeometry() : QRect();

  const QPoint target = ComputeLauncherPosition(
      QSize(kBarWidth, kBarHeight), available_screens, cursor_rect,
      desired_pos.x(), desired_pos.y(), config_.always_center_horizontally,
      config_.always_center_vertically);
  move(target);
}

void LauncherWindow::EndManualDrag() {
  dragging_ = false;
  FlushPendingWindowPositionSave();
  if (isVisible() && !settings_open_) {
    input_->setFocus(Qt::ActiveWindowFocusReason);
  }
}

void LauncherWindow::BeginSystemMove() {
  system_move_active_ = true;
  system_move_timer_.start();
}

void LauncherWindow::EndSystemMove() { system_move_active_ = false; }

void LauncherWindow::FlashStatus(const QString& text, int duration_ms) {
  status_label_->setText(text);
  status_flash_timer_.start(duration_ms);
}

void LauncherWindow::paintEvent(QPaintEvent* /*ev*/) {
  if (open_timer_active_ && !painted_since_show_) {
    painted_since_show_ = true;
    std::fprintf(stderr, "[focus] first paint after %.1fms\n",
                 open_timer_.nsecsElapsed() / 1e6);
  }

  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing);
  QRectF rect = QRectF(this->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
  QPainterPath path;
  path.addRoundedRect(rect, 14.0, 14.0);

  painter.fillPath(path, palette_.window_bg);
  painter.setPen(QPen(palette_.window_border, 1.0));
  painter.drawPath(path);
}

bool LauncherWindow::event(QEvent* ev) {
  if (ev->type() == QEvent::WindowActivate) {
    has_received_focus_ = true;
    system_move_active_ = false;
    if (open_timer_active_) {
      std::fprintf(stderr, "[focus] WindowActivate after %.1fms\n",
                   open_timer_.nsecsElapsed() / 1e6);
    }
    if (!settings_open_) {
      input_->setFocus(Qt::ActiveWindowFocusReason);
      if (pending_select_all_on_activate_) {
        pending_select_all_on_activate_ = false;
        input_->selectAll();
      }
    }
  } else if (ev->type() == QEvent::WindowDeactivate && isVisible() &&
             !settings_open_) {
    if (dragging_) {
      return QWidget::event(ev);
    }
    if (system_move_active_) {
      if (system_move_timer_.elapsed() < 1000) {
        std::fprintf(stderr, "[launcher] ignore deactivate during system move\n");
        return QWidget::event(ev);
      }
      system_move_active_ = false;
    }
    const double elapsed_ms =
        open_timer_active_ ? (open_timer_.nsecsElapsed() / 1e6) : 1000.0;
    if (config_.hide_on_focus_lost &&
        (has_received_focus_ || elapsed_ms > 250.0)) {
      HideLauncher("focus lost");
    }
  }
  return QWidget::event(ev);
}

void LauncherWindow::ToggleLauncher(const QString& source,
                                    const QString& activation_token) {
  if (settings_open_) return;
  if (isVisible()) {
    HideLauncher(source);
  } else {
    ShowLauncher(source, activation_token);
  }
}

void LauncherWindow::ShowLauncher(const QString& source,
                                  const QString& activation_token) {
  if (settings_open_) return;
  idle_trim_timer_.stop();
  open_timer_.start();
  open_timer_active_ = true;
  painted_since_show_ = false;
  has_received_focus_ = false;
  pending_confirm_key_.clear();

  chained_item_.reset();
  show_recent_on_empty_ = false;
  pill_label_->hide();
  input_->setPlaceholderText(
      tr("Search apps, files, calc, ~/path, or press ↓"));
  if (config_.remember_last_query && !last_query_text_.isEmpty()) {
    input_->blockSignals(true);
    input_->ClearPreedit();
    input_->setText(last_query_text_);
    input_->blockSignals(false);
    RefreshSearch();
    pending_select_all_on_activate_ = true;
  } else {
    input_->blockSignals(true);
    input_->ClearPreedit();
    input_->clear();
    input_->blockSignals(false);
    model_->Clear();
    UpdateLayoutGeometry();
    pending_select_all_on_activate_ = false;
  }

  std::fprintf(stderr, "[launcher] show via %s\n", qPrintable(source));
  PositionLauncherWindow();
  show();
  raise();
#ifdef Q_OS_WIN
  (void)activation_token;
  SetForegroundWindow(reinterpret_cast<HWND>(winId()));
#else
  const bool touch_env = !scan_in_progress_;
  if (touch_env) {
    if (!activation_token.isEmpty()) {
      qputenv("XDG_ACTIVATION_TOKEN", activation_token.toUtf8());
    } else {
      qunsetenv("XDG_ACTIVATION_TOKEN");
    }
  }
#endif
  activateWindow();
#ifndef Q_OS_WIN
  if (touch_env) {
    qunsetenv("XDG_ACTIVATION_TOKEN");
  }
#endif
  input_->setFocus(Qt::ActiveWindowFocusReason);
  if (pending_select_all_on_activate_) {
    input_->selectAll();
  }
}

void LauncherWindow::HideLauncher(const QString& reason) {
  if (settings_open_ || !isVisible()) return;
  if (suppress_remember_on_next_hide_) {
    last_query_text_.clear();
    suppress_remember_on_next_hide_ = false;
  } else if (config_.remember_last_query) {
    const QString effective = input_->EffectiveText();
    QString remembered;
    if (!chained_item_.has_value()) {
      remembered = effective;
    } else if ((chained_item_->kind == ItemKind::kQuicklink ||
                chained_item_->kind == ItemKind::kRunner) &&
               !chained_item_->keywords.isEmpty()) {
      remembered = effective.trimmed().isEmpty()
                       ? chained_item_->keywords
                       : (chained_item_->keywords + QLatin1Char(' ') +
                          effective);
    } else if (chained_item_->id == QLatin1StringView("cmd:clipboard")) {
      remembered = effective.trimmed().isEmpty()
                       ? QStringLiteral("cb")
                       : (QStringLiteral("cb ") + effective);
    } else {
      remembered = chained_item_->title;
    }
    last_query_text_ =
        remembered.trimmed().isEmpty() ? QString() : remembered;
  } else {
    last_query_text_.clear();
  }
  pending_select_all_on_activate_ = false;
  std::fprintf(stderr, "[launcher] hide (%s)\n", qPrintable(reason));
  hide();
  FlushPendingWindowPositionSave();
  open_timer_active_ = false;
  has_received_focus_ = false;
  dragging_ = false;
  system_move_active_ = false;
  pending_confirm_key_.clear();
  chained_item_.reset();
  show_recent_on_empty_ = false;
  pill_label_->hide();
  input_->blockSignals(true);
  input_->ClearPreedit();
  input_->clear();
  input_->blockSignals(false);
  cached_search_results_.clear();
  preview_pane_->SetResult(nullptr);
  model_->Clear();
  UpdateLayoutGeometry();
  idle_trim_timer_.start();
}

void LauncherWindow::SyncSelectionAndLayout() {
  UpdateLayoutGeometry();
  const int first = model_->FirstSelectableRow();
  if (first >= 0) {
    SelectRow(first);
  } else {
    SelectRow(-1);
    UpdatePreview();
    UpdateFooterHints();
  }
}

void LauncherWindow::RefreshSearch() {
  pending_confirm_key_.clear();
  const int64_t now = QDateTime::currentSecsSinceEpoch();
  cached_search_results_ = engine_.Search(
      input_->EffectiveText(), chained_item_, show_recent_on_empty_, now);
  model_->SetSearchResults(cached_search_results_);
  SyncSelectionAndLayout();
}

void LauncherWindow::UpdateLayoutGeometry() {
  const int rows = model_->rowCount();
  if (rows == 0) {
    divider_->hide();
    body_widget_->hide();
    preview_pane_->hide();
    footer_->hide();
    setFixedSize(kBarWidth, kBarHeight);
    return;
  }

  const bool show_preview = config_.show_preview_pane;
  preview_pane_->setVisible(show_preview);
  const int total_width =
      show_preview ? (kBarWidth + kPreviewWidth) : kBarWidth;

  const int content_h = model_->TotalContentHeight() + 8;
  const int min_preview_h = show_preview ? 260 : 0;
  const int max_dropdown_h =
      std::clamp(config_.max_visible_results, 3, 12) * 52 + 24;
  const int list_h =
      std::max(min_preview_h, std::min(content_h, max_dropdown_h));
  results_view_->setFixedHeight(list_h);
  divider_->show();
  body_widget_->show();
  footer_->show();
  setFixedSize(total_width, kBarHeight + 1 + list_h + kFooterHeight);
}

void LauncherWindow::UpdatePreview() {
  if (!config_.show_preview_pane || model_->rowCount() == 0) {
    return;
  }
  const int row = results_view_->currentIndex().row();
  std::optional<SearchResult> synthetic;
  const SearchResult* res = nullptr;
  if (model_->IsActionMode()) {
    const std::optional<CatalogItem>& target = model_->ActionTargetItem();
    if (target.has_value()) {
      synthetic.emplace(*target, 0, QList<int>{}, QString{});
      res = &*synthetic;
    }
  } else {
    res = model_->ResultAt(row);
  }
  preview_pane_->SetResult(res);
}

void LauncherWindow::UpdateFooterHints() {
  if (model_->IsActionMode()) {
    hints_label_->setText("↵ Run Action · Esc Back");
    return;
  }
  if (chained_item_.has_value()) {
    hints_label_->setText("↵ Run · Backspace Back · Esc Close");
    return;
  }
  const int row = results_view_->currentIndex().row();
  const SearchResult* res = model_->ResultAt(row);
  if (!res) {
    hints_label_->setText("↑↓ Move · Ctrl+P Preview · Ctrl+, Settings");
    return;
  }

  QStringList hints;
  switch (res->item.kind) {
    case ItemKind::kInstantAnswer:
    case ItemKind::kEmoji:
      hints << "↵ Copy";
      break;
    case ItemKind::kClipboard:
      hints << "↵ Copy" << "Shift+Del Remove" << "Ctrl+K Actions";
      break;
    case ItemKind::kQuicklink:
      hints << "Tab Search" << "↵ Chain";
      break;
    case ItemKind::kRunner:
      if (!res->item.actions.isEmpty() &&
          res->item.actions.first().id == QLatin1StringView("chain")) {
        hints << "Tab Args" << "↵ Chain";
      } else {
        hints << "↵ Run" << "Tab Args";
      }
#ifdef Q_OS_WIN
      hints << "Ctrl+Shift+↵ Admin";
#endif
      hints << "Ctrl+K Actions";
      break;
    case ItemKind::kWebSearch:
      if (!res->item.actions.isEmpty() &&
          res->item.actions.first().id == QLatin1StringView("open_and_copy")) {
        hints << "↵ Open & Copy";
      } else {
        hints << "↵ Open";
      }
      hints << "Ctrl+K Actions";
      break;
    case ItemKind::kDirectory:
      hints << "↵ Open" << "Tab Browse" << "Ctrl+K Actions";
      break;
    case ItemKind::kFile:
      hints << "↵ Open" << "Tab Actions" << "Ctrl+↵ Folder" << "Ctrl+K Menu";
      break;
    case ItemKind::kApplication:
      hints << "↵ Open";
      for (const ItemAction& act : res->item.actions) {
        if (act.id == QLatin1StringView("new_window")) {
          hints << "Ctrl+↵ New Window";
          break;
        }
      }
      if (res->item.supports_tab_chain) hints << "Tab Actions/Args";
      hints << "Ctrl+K Actions";
      break;
    case ItemKind::kSystemCommand:
      hints << (res->item.requires_confirmation ? "↵×2 Confirm" : "↵ Run");
      break;
    default:
      hints << "↵ Open" << "Ctrl+K Actions";
      break;
  }
  hints << "Ctrl+P Preview";
  hints_label_->setText(hints.join(" · "));
}

void LauncherWindow::SelectRow(int row) {
  if (row < 0 || row >= model_->rowCount()) {
    results_view_->setCurrentIndex(QModelIndex());
    return;
  }
  QModelIndex idx = model_->index(row, 0);
  results_view_->setCurrentIndex(idx);
  results_view_->scrollTo(idx, QAbstractItemView::EnsureVisible);
}

void LauncherWindow::OnTextChanged(const QString& /*text*/) {
  system_move_active_ = false;
  show_recent_on_empty_ = false;
  RefreshSearch();
}

void LauncherWindow::OnDownPressed() {
  pending_confirm_key_.clear();
  if (model_->rowCount() == 0 && input_->EffectiveText().trimmed().isEmpty() &&
      !chained_item_.has_value()) {
    show_recent_on_empty_ = true;
    RefreshSearch();
    return;
  }
  const int cur = results_view_->currentIndex().row();
  SelectRow(model_->NextSelectableRow(cur));
}

void LauncherWindow::OnUpPressed() {
  pending_confirm_key_.clear();
  const int cur = results_view_->currentIndex().row();
  SelectRow(model_->PrevSelectableRow(cur));
}

void LauncherWindow::OnTabPressed() {
  if (model_->IsActionMode() || chained_item_.has_value()) {
    return;
  }
  const int row = results_view_->currentIndex().row();
  const SearchResult* res = model_->ResultAt(row);
  if (!res || !res->item.supports_tab_chain) {
    return;
  }

  // Pressing Tab on any folder drills straight into interactive path browsing.
  if (res->item.kind == ItemKind::kDirectory) {
    QString path = res->item.target;
    if (!path.endsWith('/')) path.append('/');
    input_->ClearPreedit();
    input_->setText(path);
    input_->setCursorPosition(path.size());
    return;
  }

  chained_item_ = res->item;
  pill_label_->setText(res->item.title + "  ▸");
  pill_label_->show();
  if (!res->item.tab_placeholder.isEmpty()) {
    input_->setPlaceholderText(res->item.tab_placeholder);
  }
  show_recent_on_empty_ = false;
  input_->blockSignals(true);
  input_->ClearPreedit();
  input_->clear();
  input_->blockSignals(false);
  RefreshSearch();
}

void LauncherWindow::OnBackspaceOnEmpty() {
  if (model_->IsActionMode()) {
    OnEscapePressed();
    return;
  }
  if (chained_item_.has_value() && input_->EffectiveText().isEmpty()) {
    chained_item_.reset();
    pill_label_->hide();
    input_->setPlaceholderText(
      tr("Search apps, files, calc, ~/path, or press ↓"));
    RefreshSearch();
  }
}

void LauncherWindow::OnEscapePressed() {
  if (!pending_confirm_key_.isEmpty()) {
    pending_confirm_key_.clear();
    FlashStatus("Cancelled");
    return;
  }
  if (model_->IsActionMode()) {
    model_->SetSearchResults(cached_search_results_);
    SyncSelectionAndLayout();
    return;
  }
  HideLauncher("escape");
}

void LauncherWindow::OnActionMenuRequested() {
  pending_confirm_key_.clear();
  if (model_->IsActionMode()) {
    OnEscapePressed();
    return;
  }
  const int row = results_view_->currentIndex().row();
  const SearchResult* res = model_->ResultAt(row);
  if (!res || res->item.actions.isEmpty()) {
    return;
  }
  model_->SetActions(res->item);
  SyncSelectionAndLayout();
}

void LauncherWindow::OnAltEnterPressed() { OnActionMenuRequested(); }

void LauncherWindow::OnCtrlShiftEnterPressed() {
  if (model_->IsActionMode()) return;
  const int row = results_view_->currentIndex().row();
  const SearchResult* res = model_->ResultAt(row);
  if (!res) return;

  for (const ItemAction& act : res->item.actions) {
    if (act.id == QLatin1StringView("run_as_admin")) {
      ExecuteResult(*res, act.id);
      return;
    }
  }
#ifdef Q_OS_WIN
  if (res->item.actions.size() == 1 &&
      res->item.actions.first().id == QLatin1StringView("run_with_args")) {
    ExecuteResult(*res, QStringLiteral("run_as_admin"));
  }
#endif
}

void LauncherWindow::OnCtrlEnterPressed() {
  if (model_->IsActionMode()) return;
  const int row = results_view_->currentIndex().row();
  const SearchResult* res = model_->ResultAt(row);
  if (!res) return;

  for (const ItemAction& act : res->item.actions) {
    if (act.id == "new_window") {
      ExecuteResult(*res, act.id);
      return;
    }
  }
  for (const ItemAction& act : res->item.actions) {
    if (act.id == "reveal_file" || act.id == "reveal_desktop") {
      ExecuteResult(*res, act.id);
      return;
    }
  }
}

void LauncherWindow::OnPreviewToggleRequested() {
  config_.show_preview_pane = !config_.show_preview_pane;
  ConfigStore::Save(config_);
  UpdateTrayThemeChecks();
  UpdateLayoutGeometry();
  UpdatePreview();
  FlashStatus(config_.show_preview_pane ? "Preview Pane: On"
                                        : "Preview Pane: Off");
}

void LauncherWindow::OnSettingsRequested() {
  if (settings_open_) return;
  settings_open_ = true;

  config_.start_on_login = platform_->IsAutostartEnabled();
  const QString summary =
      QString("Indexed: %1 apps · %2 files · %3 recent · %4 bookmarks")
          .arg(engine_.ApplicationCount())
          .arg(engine_.CatalogFileCount())
          .arg(engine_.RecentFileCount())
          .arg(engine_.BookmarkCount());

  FlushPendingWindowPositionSave();
  SettingsDialog dlg(config_, summary, portal_status_, portal_dark_hint_, this);
  connect(&dlg, &SettingsDialog::ConfigureHotkeyRequested, this,
          &LauncherWindow::ConfigureHotkeyRequested);
  connect(this, &LauncherWindow::PortalStatusChanged, &dlg,
          &SettingsDialog::SetShortcutStatus);
  connect(this, &LauncherWindow::HotkeyConfigureNotice, &dlg,
          &SettingsDialog::ShowHotkeyNotice);
  connect(this, &LauncherWindow::GlobalHotkeyUpdated, &dlg,
          &SettingsDialog::SetGlobalHotkey);
  connect(&dlg, &SettingsDialog::RebuildCatalogRequested, this,
          &LauncherWindow::StartAsyncCatalogScan);
  connect(&dlg, &SettingsDialog::ClearClipboardHistoryRequested, this,
          [this]() {
            clipboard_history_.Clear();
            SyncClipboardToEngine();
            FlashStatus(QStringLiteral("Clipboard history cleared"));
            if (isVisible()) RefreshSearch();
          });
  connect(&dlg, &SettingsDialog::OpenDataFolderRequested, this, [this]() {
    const QString cfg = ConfigStore::ConfigFilePath();
    const QString target =
        QFileInfo::exists(cfg) ? cfg : ConfigStore::ActiveDataDir();
    platform_->RevealInFileManager(target);
  });

  if (dlg.exec() == QDialog::Accepted) {
    config_ = dlg.BuildUpdatedConfig();
    if (!platform_->SetAutostartEnabled(config_.start_on_login)) {
      config_.start_on_login = platform_->IsAutostartEnabled();
    }
    clipboard_history_.SetMaxEntries(config_.clipboard_history_limit);
    if (!config_.enable_clipboard_history) {
      clipboard_history_.Clear();
    }
    const bool want_portable = dlg.IsPortableModeRequested();
    if (want_portable != ConfigStore::IsPortableMode()) {
      QString portable_err;
      if (!ConfigStore::SetPortableMode(want_portable, config_, history_db_,
                                        &portable_err)) {
        QMessageBox::warning(this, QStringLiteral("Launchy"), portable_err);
        ConfigStore::Save(config_);
      }
    } else {
      ConfigStore::Save(config_);
    }
    TranslationManager::ApplyLanguage(config_.language);
    if (!config_.remember_last_query) {
      last_query_text_.clear();
    }
    engine_.SetQuicklinks(config_.quicklinks);
    engine_.SetRunnerCommands(config_.runner_commands);
    engine_.SetFallbackQuicklinkId(config_.fallback_quicklink_id);
    SyncClipboardToEngine();
    delegate_->SetShowPaths(config_.show_result_paths);
    model_->SetCompactRows(!config_.show_result_paths);
    RetranslateUi();
    ApplyTheme();
    if (tray_) {
      tray_->setVisible(config_.show_tray_icon);
    }
    UpdateTrayThemeChecks();
    results_view_->doItemsLayout();
    UpdateLayoutGeometry();
    if (isVisible()) {
      PositionLauncherWindow();
      results_view_->viewport()->update();
    }
    update();
    SyncWatchPaths();
    StartAsyncCatalogScan();
    FlashStatus(tr("Settings saved"));
  }

  settings_open_ = false;
  if (isVisible()) {
    activateWindow();
    input_->setFocus(Qt::ActiveWindowFocusReason);
  }
}

void LauncherWindow::OnCopyShortcutPressed() {
  const CatalogItem* item = nullptr;
  if (model_->IsActionMode()) {
    if (model_->ActionTargetItem().has_value()) {
      item = &*model_->ActionTargetItem();
    }
  } else {
    const int row = results_view_->currentIndex().row();
    if (const SearchResult* res = model_->ResultAt(row)) {
      item = &res->item;
    }
  }
  if (!item) return;
  const QString& text =
      !item->copy_text.isEmpty() ? item->copy_text : item->target;
  if (!text.isEmpty()) {
    platform_->CopyToClipboard(text);
    FlashStatus("Copied to clipboard");
  }
}

void LauncherWindow::OnDemoteShortcutPressed() {
  if (model_->IsActionMode()) return;
  const int row = results_view_->currentIndex().row();
  const SearchResult* res = model_->ResultAt(row);
  if (!res) return;
  if (res->item.kind == ItemKind::kClipboard) {
    if (clipboard_history_.RemoveById(res->item.id)) {
      SyncClipboardToEngine();
      FlashStatus(QStringLiteral("Removed from clipboard history"));
      RefreshSearch();
    }
    return;
  }
  if (res->item.kind != ItemKind::kApplication &&
      res->item.kind != ItemKind::kFile &&
      res->item.kind != ItemKind::kBookmark) {
    return;
  }
  engine_.RecordDemotion(res->item.id);
  if (history_db_) {
    history_db_->RecordDemotion(res->item.id);
  }
  FlashStatus("Demoted " + res->item.title);
  RefreshSearch();
}

void LauncherWindow::OnEnterPressed() {
  const int row = results_view_->currentIndex().row();
  if (model_->IsActionMode()) {
    const ItemAction* act = model_->ActionAt(row);
    const std::optional<CatalogItem>& target = model_->ActionTargetItem();
    if (act && target.has_value()) {
      SearchResult synthetic{*target, 0, {}, ""};
      ExecuteResult(synthetic, act->id);
    }
    return;
  }

  const SearchResult* res = model_->ResultAt(row);
  if (!res) return;
  if (res->item.kind == ItemKind::kQuicklink ||
      res->item.id == QLatin1StringView("cmd:clipboard")) {
    OnTabPressed();
    return;
  }
  if (res->item.actions.isEmpty() && res->item.copy_text.isEmpty()) {
    return;
  }
  QString default_action = res->item.actions.isEmpty()
                               ? QStringLiteral("launch")
                               : res->item.actions.first().id;
  ExecuteResult(*res, default_action);
}

void LauncherWindow::OnItemClicked(const QModelIndex& index) {
  if (!model_->IsSelectable(index.row())) return;
  SelectRow(index.row());
  OnEnterPressed();
}

void LauncherWindow::OnSelectionChanged() {
  pending_confirm_key_.clear();
  UpdatePreview();
  UpdateFooterHints();
}

void LauncherWindow::ExecuteResult(const SearchResult& res,
                                   QStringView action_id) {
  const CatalogItem& item = res.item;

  if (item.kind == ItemKind::kCommand) {
    if (item.target == "settings") {
      OnSettingsRequested();
      return;
    }
    if (item.target == "toggle_preview") {
      OnPreviewToggleRequested();
      return;
    }
    if (item.target == "rebuild") {
      suppress_remember_on_next_hide_ = true;
      last_query_text_.clear();
      HideLauncher("rebuild");
      StartAsyncCatalogScan();
      return;
    }
    if (item.target == "configure_hotkey") {
      suppress_remember_on_next_hide_ = true;
      last_query_text_.clear();
      HideLauncher("configure_hotkey");
      emit ConfigureHotkeyRequested();
      return;
    }
    if (item.target == "theme_toggle") {
      SetThemeMode(dark_mode_ ? ThemeMode::kLight : ThemeMode::kDark);
      return;
    }
    if (item.target == "theme_dark") {
      SetThemeMode(ThemeMode::kDark);
      return;
    }
    if (item.target == "theme_light") {
      SetThemeMode(ThemeMode::kLight);
      return;
    }
    if (item.target == "theme_system") {
      SetThemeMode(ThemeMode::kSystem);
      return;
    }
    if (item.target == "clear_clipboard") {
      clipboard_history_.Clear();
      SyncClipboardToEngine();
      FlashStatus(QStringLiteral("Clipboard history cleared"));
      RefreshSearch();
      return;
    }
    if (item.target == "quit") {
      emit QuitRequested();
      return;
    }
  }

  if (action_id == QLatin1StringView("delete_clipboard")) {
    if (clipboard_history_.RemoveById(item.id)) {
      SyncClipboardToEngine();
      FlashStatus(QStringLiteral("Removed from clipboard history"));
      RefreshSearch();
    }
    return;
  }

  if (action_id == QLatin1StringView("chain")) {
    OnTabPressed();
    return;
  }

  const bool needs_confirm = item.requires_confirmation ||
                             action_id == QLatin1StringView("move_to_trash");
  if (needs_confirm) {
    const QString key = item.id + "|" + action_id.toString();
    if (pending_confirm_key_ != key) {
      pending_confirm_key_ = key;
      FlashStatus(QString("Press Enter again to confirm: %1 (Esc to cancel)")
                      .arg(action_id == QLatin1StringView("move_to_trash")
                               ? ("Move " + item.title + " to Trash")
                               : item.title),
                  4000);
      return;
    }
    pending_confirm_key_.clear();
  }

  const CatalogItem item_copy = item;
  const QString action_str = action_id.toString();
  const QString query_str = input_->EffectiveText();
  const int64_t now = QDateTime::currentSecsSinceEpoch();

  const bool is_pure_copy =
      action_str == QLatin1StringView("copy_target") ||
      action_str == QLatin1StringView("copy_path") ||
      action_str == QLatin1StringView("copy_answer") ||
      action_str == QLatin1StringView("copy_clipboard") ||
      action_str == QLatin1StringView("copy_emoji") ||
      action_str == QLatin1StringView("copy_expr") ||
      (action_str == QLatin1StringView("launch") &&
       (item_copy.kind == ItemKind::kInstantAnswer ||
        item_copy.kind == ItemKind::kClipboard ||
        item_copy.kind == ItemKind::kEmoji));
  if (is_pure_copy) {
    if (!platform_->LaunchItem(item_copy, action_str)) {
      FlashStatus(QStringLiteral("Failed to copy item"));
      return;
    }
    HideLauncher("executed");
    return;
  }

  QString dispatch_action = action_str;
  if (action_str == QLatin1StringView("open_and_copy")) {
    if (!item_copy.copy_text.isEmpty()) {
      platform_->CopyToClipboard(item_copy.copy_text);
    }
    dispatch_action = QStringLiteral("open_url");
  }

  if (item.kind == ItemKind::kSystemCommand ||
      action_id == QLatin1StringView("move_to_trash")) {
    suppress_remember_on_next_hide_ = true;
    last_query_text_.clear();
  }

  // Hide the always-on-top launcher before spawning so any OS security/UAC
  // prompt (e.g. Windows "Open File - Security Warning" for network shares)
  // appears cleanly in front rather than behind Launchy.
  HideLauncher("executed");

  QTimer::singleShot(
      0, this, [this, query_str, item_copy, dispatch_action, now]() {
#ifdef Q_OS_WIN
        std::shared_ptr<Platform> platform = platform_;
        std::shared_ptr<std::atomic<bool>> alive = alive_;
        QThreadPool::globalInstance()->start(
            [this, platform, alive, query_str, item_copy, dispatch_action,
             now]() {
              const bool ok = platform->LaunchItem(item_copy, dispatch_action);
              QMetaObject::invokeMethod(
                  qApp,
                  [this, alive, ok, query_str, item_copy, dispatch_action,
                   now]() {
                    if (!alive->load()) return;
                    OnLaunchCompleted(ok, query_str, item_copy, dispatch_action,
                                      now);
                  },
                  Qt::QueuedConnection);
            });
#else
        const bool ok = platform_->LaunchItem(item_copy, dispatch_action);
        OnLaunchCompleted(ok, query_str, item_copy, dispatch_action, now);
#endif
      });
}

void LauncherWindow::OnLaunchCompleted(bool ok, const QString& query_str,
                                       const CatalogItem& item,
                                       const QString& action_id, int64_t now) {
  if (!ok) {
    std::fprintf(stderr, "[launch] failed for target: %s\n",
                 qPrintable(item.target));
    if (isVisible()) {
      FlashStatus(QStringLiteral("Failed to launch item"));
    } else if (tray_ && tray_->isVisible()) {
      tray_->showMessage(QStringLiteral("Launchy"),
                         QString("Could not launch %1").arg(item.title),
                         QSystemTrayIcon::Warning, 3000);
    }
    return;
  }

  if (action_id == QLatin1StringView("move_to_trash")) {
    StartAsyncCatalogScan();
  }

  if (action_id == QLatin1StringView("launch") ||
      action_id == QLatin1StringView("run_as_admin") ||
      action_id == QLatin1StringView("run_with_args") ||
      action_id == QLatin1StringView("new_window") ||
      action_id.startsWith(QLatin1StringView("desktop_action:")) ||
      action_id == QLatin1StringView("open_url") ||
      action_id == QLatin1StringView("open_file")) {
    engine_.RecordLaunch(query_str, item, now);
    if (history_db_ &&
        (item.kind == ItemKind::kApplication || item.kind == ItemKind::kFile ||
         item.kind == ItemKind::kDirectory ||
         item.kind == ItemKind::kBookmark || item.kind == ItemKind::kRunner)) {
      history_db_->RecordLaunch(query_str, item.id, now);
    }
  }
}

}  // namespace launchy
