#include "platform/windows/win_platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
#include <shellapi.h>
// clang-format on

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <string>

#include "core/bookmark_parser.h"
#include "core/quicklinks.h"

namespace launchy {
namespace {

QString ExpandHomePath(QString path) {
  if (path == "~") return QDir::homePath();
  if (path.startsWith("~/") || path.startsWith("~\\")) {
    return QDir::homePath() + path.mid(1);
  }
  return path;
}

bool IsIgnoredDirectoryName(const QString& name) {
  const QString lower = name.toLower();
  return lower == ".git" || lower == "node_modules" || lower == "target" ||
         lower == "build" || lower == "__pycache__" || lower == ".cache" ||
         lower == ".venv";
}

QStringList StartMenuRoots() {
  QStringList roots;
  auto add_unique = [&](const QString& dir) {
    if (dir.isEmpty()) return;
    const QString clean = QDir::cleanPath(dir);
    if (!roots.contains(clean) && QDir(clean).exists()) {
      roots.append(clean);
    }
  };

  const QString appdata = qEnvironmentVariable("APPDATA");
  if (!appdata.isEmpty()) {
    add_unique(appdata +
               QStringLiteral("/Microsoft/Windows/Start Menu/Programs"));
  }
  const QString progdata = qEnvironmentVariable("ProgramData");
  if (!progdata.isEmpty()) {
    add_unique(progdata +
               QStringLiteral("/Microsoft/Windows/Start Menu/Programs"));
  }
  for (const QString& loc : QStandardPaths::standardLocations(
           QStandardPaths::ApplicationsLocation)) {
    add_unique(loc);
  }
  return roots;
}

QString WindowsRecentDir() {
  const QString appdata = qEnvironmentVariable("APPDATA");
  if (appdata.isEmpty()) {
    return {};
  }
  return QDir::cleanPath(appdata + QStringLiteral("/Microsoft/Windows/Recent"));
}

void WalkCatalogDir(const QString& dir_path, int depth_remaining,
                    const CatalogDirectory& spec, QSet<QString>* seen_paths,
                    QList<CatalogItem>* out, int max_items) {
  if (out->size() >= max_items) return;

  QDir dir(dir_path);
  if (!dir.exists()) return;

  const QFileInfoList entries = dir.entryInfoList(
      QDir::AllEntries | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::Name);
  for (const QFileInfo& info : entries) {
    if (out->size() >= max_items) return;
    const QString name = info.fileName();
    if (name.startsWith('.')) continue;

    const bool is_dir = info.isDir();
    if (is_dir && IsIgnoredDirectoryName(name)) continue;

    const QString full_path = info.absoluteFilePath();
    const QString canon_key = full_path.toLower();
    if (!seen_paths->contains(canon_key)) {
      bool include = false;
      if (is_dir) {
        include = spec.include_dirs;
      } else if (spec.extensions.isEmpty()) {
        include = true;
      } else {
        const QString ext = info.suffix().toLower();
        for (const QString& allowed : spec.extensions) {
          QString clean_allowed =
              allowed.startsWith('.') ? allowed.mid(1) : allowed;
          if (ext == clean_allowed.toLower()) {
            include = true;
            break;
          }
        }
      }

      if (include) {
        seen_paths->insert(canon_key);
        CatalogItem item;
        item.id = "file:" + canon_key;
        item.title = name;
        item.subtitle = QDir::toNativeSeparators(full_path);
        item.keywords = info.absolutePath();
        item.target = full_path;
        item.copy_text = QDir::toNativeSeparators(full_path);
        item.icon_name = "mime:" + full_path;
        item.kind = is_dir ? ItemKind::kDirectory : ItemKind::kFile;
        item.supports_tab_chain = is_dir;
        item.tab_placeholder = is_dir ? ("Browse " + name + "...") : QString();
        item.actions = {
            {"open_file", is_dir ? "Open Folder" : "Open File", "Enter", false},
            {"reveal_file", "Show in Explorer", "Ctrl+Enter", false},
            {"copy_path", "Copy Path", "Ctrl+C", false},
            {"open_terminal", "Open in Terminal", "", false},
            {"move_to_trash", "Move to Recycle Bin", "", true},
        };
        out->append(std::move(item));
      }
    }

    if (is_dir && !info.isSymLink() && depth_remaining > 0) {
      WalkCatalogDir(full_path, depth_remaining - 1, spec, seen_paths, out,
                     max_items);
    }
  }
}

constexpr wchar_t kRunRegPath[] =
    L"HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr char kRunRegGroup[] =
    "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr char kRunKeyName[] = "Launchy";

}  // namespace

QList<CatalogItem> WinPlatform::ScanApplications() const {
  QList<CatalogItem> items;
  QSet<QString> seen_names;

  const QStringList filters = {QStringLiteral("*.lnk"), QStringLiteral("*.exe"),
                               QStringLiteral("*.url")};
  for (const QString& root : StartMenuRoots()) {
    QDirIterator it(root, filters, QDir::Files | QDir::Readable,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
      const QString full_path = it.next();
      const QFileInfo info(full_path);
      const QString title = info.completeBaseName().trimmed();
      if (title.isEmpty()) continue;

      const QString lower_title = title.toLower();
      if (lower_title.contains(QLatin1StringView("uninstall")) ||
          lower_title == QLatin1StringView("launchy")) {
        continue;
      }
      if (seen_names.contains(lower_title)) {
        continue;
      }
      seen_names.insert(lower_title);

      CatalogItem app;
      app.id = "app:" + full_path.toLower();
      app.title = title;
      app.subtitle = QStringLiteral("Application");
      app.keywords = info.fileName();
      app.target = full_path;
      app.exec_argv = {full_path};
      app.icon_name = "mime:" + full_path;
      app.copy_text = QDir::toNativeSeparators(full_path);
      app.kind = ItemKind::kApplication;
      app.supports_tab_chain = true;
      app.tab_placeholder = QStringLiteral("Arguments...");
      app.actions = {
          {"launch", "Open", "Enter", false},
          {"reveal_desktop", "Open File Location", "Ctrl+Enter", false},
          {"copy_target", "Copy Path", "Ctrl+C", false},
      };
      items.append(std::move(app));
    }
  }
  return items;
}

QList<CatalogItem> WinPlatform::ScanUserCatalog(
    const QList<CatalogDirectory>& dirs, int max_items) const {
  QList<CatalogItem> out;
  QSet<QString> seen_paths;
  for (const CatalogDirectory& spec : dirs) {
    const QString expanded = ExpandHomePath(spec.path);
    WalkCatalogDir(expanded, spec.max_depth, spec, &seen_paths, &out,
                   max_items);
    if (out.size() >= max_items) break;
  }
  return out;
}

QList<CatalogItem> WinPlatform::ScanRecentFiles(int max_items) const {
  QList<CatalogItem> out;
  const QString recent_dir_path = WindowsRecentDir();
  if (recent_dir_path.isEmpty()) return out;

  QDir recent_dir(recent_dir_path);
  if (!recent_dir.exists()) return out;

  const QFileInfoList links = recent_dir.entryInfoList(
      {QStringLiteral("*.lnk")}, QDir::Files | QDir::Readable, QDir::Time);
  QSet<QString> seen_targets;
  for (const QFileInfo& lnk_info : links) {
    if (out.size() >= max_items) break;
    const QString target = lnk_info.symLinkTarget();
    if (target.isEmpty()) continue;

    const QString lower_target = target.toLower();
    if (seen_targets.contains(lower_target)) continue;

    QFileInfo target_info(target);
    if (!target_info.exists()) continue;
    seen_targets.insert(lower_target);

    const bool is_dir = target_info.isDir();
    CatalogItem item;
    item.id = "recent:" + lower_target;
    item.title = target_info.fileName();
    item.subtitle = QDir::toNativeSeparators(target_info.absoluteFilePath());
    item.keywords = target_info.absolutePath();
    item.target = target_info.absoluteFilePath();
    item.copy_text = QDir::toNativeSeparators(item.target);
    item.icon_name = "mime:" + item.target;
    item.kind = is_dir ? ItemKind::kDirectory : ItemKind::kFile;
    item.supports_tab_chain = is_dir;
    item.tab_placeholder =
        is_dir ? ("Browse " + item.title + "...") : QString();
    item.actions = {
        {"open_file", is_dir ? "Open Folder" : "Open File", "Enter", false},
        {"reveal_file", "Show in Explorer", "Ctrl+Enter", false},
        {"copy_path", "Copy Path", "Ctrl+C", false},
        {"open_terminal", "Open in Terminal", "", false},
        {"move_to_trash", "Move to Recycle Bin", "", true},
    };
    out.append(std::move(item));
  }
  return out;
}

QList<CatalogItem> WinPlatform::ScanBookmarks() const {
  const QString local_app = qEnvironmentVariable("LOCALAPPDATA");
  if (local_app.isEmpty()) return {};

  const QStringList browser_roots = {
      local_app + QStringLiteral("/Google/Chrome/User Data"),
      local_app + QStringLiteral("/Microsoft/Edge/User Data"),
      local_app + QStringLiteral("/BraveSoftware/Brave-Browser/User Data"),
      local_app + QStringLiteral("/Chromium/User Data"),
  };

  QList<CatalogItem> out;
  QSet<QString> seen_urls;
  for (const QString& root : browser_roots) {
    QDir root_dir(root);
    if (!root_dir.exists()) continue;

    const QStringList candidates = {
        QStringLiteral("Default"), QStringLiteral("Profile 1"),
        QStringLiteral("Profile 2"), QStringLiteral("Profile 3")};
    for (const QString& profile : candidates) {
      const QString bm_path = root + "/" + profile + "/Bookmarks";
      if (!QFileInfo::exists(bm_path)) continue;

      for (auto& item : ParseChromiumBookmarksFile(bm_path, profile)) {
        if (!seen_urls.contains(item.target)) {
          seen_urls.insert(item.target);
          out.append(std::move(item));
        }
      }
    }
  }
  return out;
}

QStringList WinPlatform::GetApplicationWatchDirectories() const {
  return StartMenuRoots();
}

QString WinPlatform::RecentFilesWatchPath() const { return WindowsRecentDir(); }

bool WinPlatform::LaunchItem(const CatalogItem& item,
                             QStringView action_id) const {
  if (action_id == QLatin1StringView("copy_target") ||
      action_id == QLatin1StringView("copy_path") ||
      action_id == QLatin1StringView("copy_answer") ||
      action_id == QLatin1StringView("copy_clipboard") ||
      action_id == QLatin1StringView("copy_emoji")) {
    const QString& text =
        !item.copy_text.isEmpty() ? item.copy_text : item.target;
    CopyToClipboard(text);
    return true;
  }
  if (action_id == QLatin1StringView("copy_expr")) {
    CopyToClipboard(item.keywords);
    return true;
  }
  if (action_id == QLatin1StringView("reveal_desktop") ||
      action_id == QLatin1StringView("reveal_file")) {
    return RevealInFileManager(item.target);
  }
  if (action_id == QLatin1StringView("open_terminal")) {
    QFileInfo info(item.target);
    QString dir = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
    return OpenInTerminal(dir);
  }
  if (action_id == QLatin1StringView("move_to_trash")) {
    return MoveToTrash(item.target);
  }
  if (action_id == QLatin1StringView("open_file") ||
      item.kind == ItemKind::kFile || item.kind == ItemKind::kDirectory) {
    return QDesktopServices::openUrl(QUrl::fromLocalFile(item.target));
  }
  if (action_id == QLatin1StringView("open_and_copy")) {
    if (!item.copy_text.isEmpty()) {
      CopyToClipboard(item.copy_text);
    }
    return OpenUrl(item.target);
  }
  if (action_id == QLatin1StringView("open_url") ||
      action_id == QLatin1StringView("open_home") ||
      item.kind == ItemKind::kWebSearch || item.kind == ItemKind::kUrl ||
      item.kind == ItemKind::kBookmark) {
    return OpenUrl(item.target);
  }
  if (item.kind == ItemKind::kSystemCommand) {
    return ExecuteSystemCommand(item.id);
  }
  if (item.kind == ItemKind::kInstantAnswer ||
      item.kind == ItemKind::kClipboard || item.kind == ItemKind::kEmoji) {
    CopyToClipboard(item.copy_text);
    return true;
  }

  if (item.exec_argv.isEmpty()) {
    return false;
  }

  const QString program = QDir::toNativeSeparators(item.exec_argv.first());
  const QString workdir = QDir::toNativeSeparators(
      item.working_dir.isEmpty() ? QDir::homePath() : item.working_dir);
  if (item.exec_argv.size() == 1) {
    const std::wstring wprog = program.toStdWString();
    const std::wstring wdir = workdir.toStdWString();
    HINSTANCE res = ::ShellExecuteW(nullptr, L"open", wprog.c_str(), nullptr,
                                    wdir.c_str(), SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(res) > 32;
  }

  QStringList args = item.exec_argv.mid(1);
  qint64 pid = 0;
  return QProcess::startDetached(program, args, workdir, &pid);
}

bool WinPlatform::OpenUrl(QStringView url) const {
  if (!IsAllowedWebUrl(url)) {
    return false;
  }
  return QDesktopServices::openUrl(QUrl(url.trimmed().toString()));
}

bool WinPlatform::RevealInFileManager(QStringView path) const {
  const QString native = QDir::toNativeSeparators(path.toString());
  return QProcess::startDetached(QStringLiteral("explorer.exe"),
                                 {QStringLiteral("/select,") + native});
}

bool WinPlatform::OpenInTerminal(QStringView dir_path) const {
  const QString native = QDir::toNativeSeparators(dir_path.toString());
  if (!QStandardPaths::findExecutable(QStringLiteral("wt.exe")).isEmpty()) {
    return QProcess::startDetached(QStringLiteral("wt.exe"),
                                   {QStringLiteral("-d"), native});
  }
  for (const char* shell : {"pwsh.exe", "powershell.exe", "cmd.exe"}) {
    const QString exe =
        QStandardPaths::findExecutable(QString::fromLatin1(shell));
    if (exe.isEmpty()) continue;
    qint64 pid = 0;
    return QProcess::startDetached(exe, {}, native, &pid);
  }
  return false;
}

bool WinPlatform::MoveToTrash(QStringView path) const {
  const QString native = QDir::toNativeSeparators(path.toString());
  std::wstring wide = native.toStdWString();
  wide.push_back(L'\0');
  wide.push_back(L'\0');

  SHFILEOPSTRUCTW op{};
  op.wFunc = FO_DELETE;
  op.pFrom = wide.c_str();
  op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
  return ::SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted;
}

bool WinPlatform::ExecuteSystemCommand(QStringView command_id) const {
  if (command_id == QLatin1StringView("sys:lock")) {
    return ::LockWorkStation() != FALSE;
  }
  if (command_id == QLatin1StringView("sys:suspend")) {
    return QProcess::startDetached(
        QStringLiteral("rundll32.exe"),
        {QStringLiteral("powrprof.dll,SetSuspendState"),
         QStringLiteral("0,1,0")});
  }
  if (command_id == QLatin1StringView("sys:empty_trash")) {
    return ::SHEmptyRecycleBinW(nullptr, nullptr,
                                SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI |
                                    SHERB_NOSOUND) == S_OK;
  }
  if (command_id == QLatin1StringView("sys:logout")) {
    return ::ExitWindowsEx(EWX_LOGOFF, 0) != FALSE;
  }
  if (command_id == QLatin1StringView("sys:reboot")) {
    return QProcess::startDetached(
        QStringLiteral("shutdown.exe"),
        {QStringLiteral("/r"), QStringLiteral("/t"), QStringLiteral("0")});
  }
  if (command_id == QLatin1StringView("sys:shutdown")) {
    return QProcess::startDetached(
        QStringLiteral("shutdown.exe"),
        {QStringLiteral("/s"), QStringLiteral("/t"), QStringLiteral("0")});
  }
  if (command_id == QLatin1StringView("sys:toggle_gnome_dark")) {
    QSettings reg(
        QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\"
                       "CurrentVersion\\Themes\\Personalize"),
        QSettings::NativeFormat);
    const int current_light =
        reg.value(QStringLiteral("AppsUseLightTheme"), 1).toInt();
    const int next_val = (current_light == 0) ? 1 : 0;
    reg.setValue(QStringLiteral("AppsUseLightTheme"), next_val);
    reg.setValue(QStringLiteral("SystemUsesLightTheme"), next_val);
    reg.sync();
    ::SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
                          reinterpret_cast<LPARAM>(L"ImmersiveColorSet"),
                          SMTO_ABORTIFHUNG, 500, nullptr);
    return true;
  }
  return false;
}

void WinPlatform::CopyToClipboard(QStringView text) const {
  if (QClipboard* cb = QGuiApplication::clipboard()) {
    cb->setText(text.toString());
  }
}

bool WinPlatform::IsAutostartEnabled() const {
  (void)kRunRegPath;
  const QSettings run(QString::fromLatin1(kRunRegGroup),
                      QSettings::NativeFormat);
  return !run.value(QString::fromLatin1(kRunKeyName)).toString().isEmpty();
}

bool WinPlatform::SetAutostartEnabled(bool enabled) const {
  QSettings run(QString::fromLatin1(kRunRegGroup), QSettings::NativeFormat);
  const QString key = QString::fromLatin1(kRunKeyName);
  if (!enabled) {
    run.remove(key);
    run.sync();
    return run.status() == QSettings::NoError;
  }
  QString exe = QCoreApplication::applicationFilePath();
  if (exe.isEmpty()) {
    exe = QStringLiteral("launchy.exe");
  }
  const QString cmd =
      QStringLiteral("\"%1\" --hidden").arg(QDir::toNativeSeparators(exe));
  run.setValue(key, cmd);
  run.sync();
  return run.status() == QSettings::NoError;
}

}  // namespace launchy
