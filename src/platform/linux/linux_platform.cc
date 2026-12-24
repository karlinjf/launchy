#include "platform/linux/linux_platform.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>

#include "core/bookmark_parser.h"
#include "core/quicklinks.h"
#include "platform/linux/desktop_entry_parser.h"
#include "platform/linux/recent_files_parser.h"

namespace launchy {
namespace {

bool ExecutableExists(QStringView cmd) {
  QString qcmd = cmd.toString();
  if (qcmd.contains(u'/')) {
    QFileInfo info(qcmd);
    return info.exists() && info.isExecutable();
  }
  return !QStandardPaths::findExecutable(qcmd).isEmpty();
}

QString ExpandHomePath(QString path) {
  if (path == "~") return QDir::homePath();
  if (path.startsWith("~/")) return QDir::homePath() + path.mid(1);
  return path;
}

bool IsIgnoredDirectoryName(const QString& name) {
  return name == ".git" || name == "node_modules" || name == "target" ||
         name == "build" || name == "__pycache__" || name == ".cache" ||
         name == ".venv";
}

QStringList ApplicationSearchRoots() {
  QStringList roots;
  auto add_unique = [&](const QString& dir) {
    QString clean = QDir::cleanPath(dir);
    if (!roots.contains(clean) && QDir(clean).exists()) {
      roots.append(clean);
    }
  };

  for (const QString& dir : QStandardPaths::standardLocations(
           QStandardPaths::ApplicationsLocation)) {
    add_unique(dir);
  }

  const QString home = QDir::homePath();
  add_unique(home + "/.local/share/applications");
  add_unique(home + "/.local/share/flatpak/exports/share/applications");
  add_unique("/var/lib/flatpak/exports/share/applications");
  add_unique("/var/lib/snapd/desktop/applications");
  add_unique("/usr/local/share/applications");
  add_unique("/usr/share/applications");
  return roots;
}

const QList<ItemAction>& SharedLinuxFileActions(bool is_dir) {
  static const QList<ItemAction> dir_actions = {
      {"open_file", "Open Folder", "Enter", false},
      {"reveal_file", "Open Containing Folder", "Ctrl+Enter", false},
      {"copy_path", "Copy Path", "Ctrl+C", false},
      {"open_terminal", "Open in Terminal", "", false},
      {"move_to_trash", "Move to Trash", "", true},
  };
  static const QList<ItemAction> file_actions = {
      {"open_file", "Open File", "Enter", false},
      {"reveal_file", "Open Containing Folder", "Ctrl+Enter", false},
      {"copy_path", "Copy Path", "Ctrl+C", false},
      {"open_terminal", "Open in Terminal", "", false},
      {"move_to_trash", "Move to Trash", "", true},
  };
  return is_dir ? dir_actions : file_actions;
}

const QString& SharedActionPlaceholder() {
  static const QString placeholder = QStringLiteral("Action...");
  return placeholder;
}

void WalkCatalogDir(const QString& dir_path, int depth_remaining,
                    const CatalogDirectory& spec, QSet<QString>* seen_paths,
                    QList<CatalogItem>* out, int max_items) {
  if (out->size() >= max_items) return;

  QDir dir(dir_path);
  if (!dir.exists()) return;

  const QDir::Filters filter =
      spec.dirs_only ? (QDir::Dirs | QDir::NoDotAndDotDot)
                     : (QDir::AllEntries | QDir::NoDotAndDotDot);
  const QFileInfoList entries =
      dir.entryInfoList(filter, QDir::DirsFirst | QDir::Name);
  for (const QFileInfo& info : entries) {
    if (out->size() >= max_items) return;
    const QString name = info.fileName();
    if (name.startsWith('.')) continue;

    const bool is_dir = info.isDir();
    if (is_dir && IsIgnoredDirectoryName(name)) continue;

    const QString full_path = info.absoluteFilePath();
    if (!seen_paths->contains(full_path)) {
      bool include = false;
      if (is_dir) {
        include = spec.dirs_only || spec.include_dirs;
      } else if (spec.dirs_only) {
        include = false;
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
        seen_paths->insert(full_path);
        CatalogItem item;
        item.id = "file:" + full_path;
        item.title = name;
        item.subtitle = full_path;
        item.keywords = dir_path;
        item.target = full_path;
        item.copy_text = full_path;
        item.icon_name = "mime:" + full_path;
        item.kind = is_dir ? ItemKind::kDirectory : ItemKind::kFile;
        item.supports_tab_chain = true;
        item.tab_placeholder = is_dir ? ("Browse " + name + "...")
                                      : SharedActionPlaceholder();
        item.actions = SharedLinuxFileActions(is_dir);
        out->append(std::move(item));
      }
    }

    if (is_dir && !info.isSymLink() && depth_remaining > 0) {
      WalkCatalogDir(full_path, depth_remaining - 1, spec, seen_paths, out,
                     max_items);
    }
  }
}

}  // namespace

LinuxPlatform::LinuxPlatform()
    : current_desktop_(QString::fromUtf8(qgetenv("XDG_CURRENT_DESKTOP"))) {}

QList<CatalogItem> LinuxPlatform::ScanApplications() const {
  QList<CatalogItem> items;
  QSet<QString> seen_ids;

  for (const QString& root : ApplicationSearchRoots()) {
    QDir root_dir(root);
    QDirIterator it(root, QStringList() << "*.desktop",
                    QDir::Files | QDir::Readable, QDirIterator::Subdirectories);
    while (it.hasNext()) {
      QString full_path = it.next();
      QString desktop_id = root_dir.relativeFilePath(full_path);
      desktop_id.replace(u'/', u'-');

      if (desktop_id == QLatin1StringView("net.launchy.Launchy.desktop") ||
          seen_ids.contains(desktop_id)) {
        continue;
      }
      seen_ids.insert(desktop_id);

      std::optional<CatalogItem> parsed = ParseDesktopEntryFile(
          full_path, desktop_id, current_desktop_, ExecutableExists);
      if (parsed.has_value()) {
        items.append(std::move(*parsed));
      }
    }
  }
  return items;
}

QList<CatalogItem> LinuxPlatform::ScanUserCatalog(
    const QList<CatalogDirectory>& dirs, int max_items) const {
  QList<CatalogItem> out;
  QSet<QString> seen_paths;
  for (const CatalogDirectory& spec : dirs) {
    QString expanded = ExpandHomePath(spec.path);
    WalkCatalogDir(expanded, spec.max_depth, spec, &seen_paths, &out,
                   max_items);
    if (out.size() >= max_items) break;
  }
  return out;
}

QList<CatalogItem> LinuxPlatform::ScanRecentFiles(int max_items) const {
  return ParseRecentlyUsedXbelFile(RecentFilesWatchPath(), max_items);
}

QList<CatalogItem> LinuxPlatform::ScanBookmarks() const {
  QList<CatalogItem> out;
  QSet<QString> seen_urls;

  for (const QString& browser_dir : GetBookmarkWatchPaths()) {
    QDir bdir(browser_dir);
    if (!bdir.exists()) continue;
    for (const QFileInfo& prof :
         bdir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
      QString bm_path = prof.absoluteFilePath() + "/Bookmarks";
      if (!QFileInfo::exists(bm_path)) continue;
      for (CatalogItem& item :
           ParseChromiumBookmarksFile(bm_path, prof.fileName())) {
        if (!seen_urls.contains(item.target)) {
          seen_urls.insert(item.target);
          out.append(std::move(item));
        }
      }
    }
  }
  return out;
}

QStringList LinuxPlatform::GetApplicationWatchDirectories() const {
  return ApplicationSearchRoots();
}

QString LinuxPlatform::RecentFilesWatchPath() const {
  QString data_home =
      QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
  if (data_home.isEmpty()) {
    data_home = QDir::homePath() + "/.local/share";
  }
  return data_home + "/recently-used.xbel";
}

QStringList LinuxPlatform::GetBookmarkWatchPaths() const {
  const QString config_home = QDir::homePath() + QStringLiteral("/.config");
  return {
      config_home + QStringLiteral("/google-chrome"),
      config_home + QStringLiteral("/chromium"),
      config_home + QStringLiteral("/BraveSoftware/Brave-Browser"),
  };
}

bool LinuxPlatform::LaunchItem(const CatalogItem& item,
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
  if (action_id == QLatin1StringView("new_window") ||
      action_id.startsWith(QLatin1StringView("desktop_action:"))) {
    for (const ItemAction& act : item.actions) {
      if (act.id == action_id && !act.exec_argv.isEmpty()) {
        const QString workdir =
            item.working_dir.isEmpty() ? QDir::homePath() : item.working_dir;
        qint64 pid = 0;
        return QProcess::startDetached(act.exec_argv.first(),
                                       act.exec_argv.mid(1), workdir, &pid);
      }
    }
    return false;
  }
  if (action_id != QLatin1StringView("run_with_args") &&
      (action_id == QLatin1StringView("open_file") ||
       item.kind == ItemKind::kFile || item.kind == ItemKind::kDirectory)) {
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

  const QString program = item.exec_argv.first();
  QStringList args = item.exec_argv.mid(1);
  QString workdir = item.working_dir;
  if (workdir.isEmpty()) {
    workdir = item.kind == ItemKind::kFile ? QFileInfo(item.target).absolutePath()
                                           : QDir::homePath();
  }

  qint64 pid = 0;
  return QProcess::startDetached(program, args, workdir, &pid);
}

bool LinuxPlatform::OpenUrl(QStringView url) const {
  if (!IsAllowedWebUrl(url)) {
    return false;
  }
  return QDesktopServices::openUrl(QUrl(url.trimmed().toString()));
}

bool LinuxPlatform::RevealInFileManager(QStringView path) const {
  QString qpath = path.toString();
  QString uri = QUrl::fromLocalFile(qpath).toString();

  QDBusMessage msg = QDBusMessage::createMethodCall(
      "org.freedesktop.FileManager1", "/org/freedesktop/FileManager1",
      "org.freedesktop.FileManager1", "ShowItems");
  msg << QStringList{uri} << QString();

  QDBusMessage reply =
      QDBusConnection::sessionBus().call(msg, QDBus::Block, 2000);
  if (reply.type() != QDBusMessage::ErrorMessage) {
    return true;
  }

  QFileInfo info(qpath);
  return QDesktopServices::openUrl(QUrl::fromLocalFile(info.absolutePath()));
}

bool LinuxPlatform::OpenInTerminal(QStringView dir_path) const {
  const QString dir = dir_path.toString();
  for (const char* term : {"ptyxis", "gnome-terminal", "kitty", "alacritty",
                           "x-terminal-emulator"}) {
    QString exe = QStandardPaths::findExecutable(QString::fromLatin1(term));
    if (exe.isEmpty()) continue;
    qint64 pid = 0;
    return QProcess::startDetached(exe, {}, dir, &pid);
  }
  return false;
}

bool LinuxPlatform::MoveToTrash(QStringView path) const {
  QString gio = QStandardPaths::findExecutable("gio");
  if (gio.isEmpty()) return false;
  return QProcess::startDetached(gio, {"trash", "--", path.toString()});
}

bool LinuxPlatform::ExecuteSystemCommand(QStringView command_id) const {
  if (command_id == QLatin1StringView("sys:lock")) {
    return QProcess::startDetached("loginctl", {"lock-session"});
  }
  if (command_id == QLatin1StringView("sys:suspend")) {
    return QProcess::startDetached("systemctl", {"suspend"});
  }
  if (command_id == QLatin1StringView("sys:empty_trash")) {
    return QProcess::startDetached("gio", {"trash", "--empty"});
  }
  if (command_id == QLatin1StringView("sys:logout")) {
    return QProcess::startDetached("gnome-session-quit",
                                   {"--logout", "--no-prompt"});
  }
  if (command_id == QLatin1StringView("sys:reboot")) {
    return QProcess::startDetached("systemctl", {"reboot"});
  }
  if (command_id == QLatin1StringView("sys:shutdown")) {
    return QProcess::startDetached("systemctl", {"poweroff"});
  }
  if (command_id == QLatin1StringView("sys:toggle_gnome_dark")) {
    QProcess proc;
    proc.start("gsettings",
               {"get", "org.gnome.desktop.interface", "color-scheme"});
    proc.waitForFinished(1500);
    QString current = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
    QString next = current.contains("prefer-dark") ? "default" : "prefer-dark";
    return QProcess::startDetached(
        "gsettings",
        {"set", "org.gnome.desktop.interface", "color-scheme", next});
  }
  return false;
}

void LinuxPlatform::CopyToClipboard(QStringView text) const {
  if (QClipboard* cb = QGuiApplication::clipboard()) {
    cb->setText(text.toString());
  }
}

namespace {

QString AutostartDesktopFilePath() {
  QString config_home =
      QStandardPaths::writableLocation(QStandardPaths::ConfigLocation);
  if (config_home.isEmpty()) {
    config_home = QDir::homePath() + QStringLiteral("/.config");
  }
  return config_home +
         QStringLiteral("/autostart/net.launchy.Launchy.desktop");
}

QString FindSystemAutostartDesktopFile() {
  QString raw = qEnvironmentVariable("XDG_CONFIG_DIRS");
  if (raw.isEmpty()) {
    raw = QStringLiteral("/etc/xdg");
  }
  for (const QString& dir : raw.split(u':', Qt::SkipEmptyParts)) {
    const QString candidate =
        QDir::cleanPath(dir) +
        QStringLiteral("/autostart/net.launchy.Launchy.desktop");
    if (QFileInfo::exists(candidate)) {
      return candidate;
    }
  }
  return {};
}

bool IsDesktopAutostartEnabledFile(const QString& path) {
  QFile f(path);
  if (!f.exists() || !f.open(QIODevice::ReadOnly | QIODevice::Text)) {
    return false;
  }
  const QString content = QString::fromUtf8(f.readAll());
  for (const QString& raw_line : content.split(u'\n')) {
    const QString line = raw_line.trimmed();
    if (line.compare(QLatin1StringView("Hidden=true"), Qt::CaseInsensitive) ==
            0 ||
        line.compare(QLatin1StringView("X-GNOME-Autostart-enabled=false"),
                     Qt::CaseInsensitive) == 0) {
      return false;
    }
  }
  return true;
}

QString QuoteExecArg(const QString& exe) {
  QString clean;
  clean.reserve(exe.size());
  for (QChar ch : exe) {
    if (ch == u'\r' || ch == u'\n' || ch == QChar(u'\0')) {
      continue;
    }
    if (ch == u'%') {
      clean.append(QStringLiteral("%%"));
    } else {
      clean.append(ch);
    }
  }
  if (clean.isEmpty()) {
    return QStringLiteral("\"\"");
  }

  static constexpr QStringView kReservedChars = u" \t\"'\\><~|&;$*?#()`";
  bool needs_quotes = false;
  for (QChar ch : clean) {
    if (kReservedChars.contains(ch)) {
      needs_quotes = true;
      break;
    }
  }
  if (!needs_quotes) {
    return clean;
  }

  // Two-pass Desktop Entry escaping inside double quotes:
  // pass 2 escapes \, ", $, ` with \; pass 1 doubles every \ for string
  // unescaping.
  QString out;
  out.reserve(clean.size() + 8);
  out.append(u'"');
  for (QChar ch : clean) {
    if (ch == u'\\' || ch == u'"' || ch == u'$' || ch == u'`') {
      out.append(QStringLiteral("\\\\"));
      if (ch != u'\\') {
        out.append(ch);
      } else {
        out.append(QStringLiteral("\\\\"));
      }
    } else {
      out.append(ch);
    }
  }
  out.append(u'"');
  return out;
}

bool WriteAutostartFile(const QString& path, const QString& content) {
  QFileInfo info(path);
  if (!QDir().mkpath(info.absolutePath())) {
    return false;
  }
  QSaveFile out(path);
  if (!out.open(QIODevice::WriteOnly | QIODevice::Text)) {
    return false;
  }
  const QByteArray bytes = content.toUtf8();
  if (out.write(bytes) != bytes.size()) {
    out.cancelWriting();
    return false;
  }
  return out.commit();
}

}  // namespace

bool LinuxPlatform::IsAutostartEnabled() const {
  const QString user_path = AutostartDesktopFilePath();
  if (QFileInfo::exists(user_path)) {
    return IsDesktopAutostartEnabledFile(user_path);
  }
  const QString sys_path = FindSystemAutostartDesktopFile();
  if (!sys_path.isEmpty()) {
    return IsDesktopAutostartEnabledFile(sys_path);
  }
  return false;
}

bool LinuxPlatform::SetAutostartEnabled(bool enabled) const {
  const QString path = AutostartDesktopFilePath();
  const QString sys_path = FindSystemAutostartDesktopFile();
  if (!enabled) {
    if (!sys_path.isEmpty()) {
      const QString disabled_desktop = QStringLiteral(
          "[Desktop Entry]\n"
          "Type=Application\n"
          "Name=Launchy\n"
          "Hidden=true\n"
          "X-GNOME-Autostart-enabled=false\n");
      return WriteAutostartFile(path, disabled_desktop);
    }
    QFile f(path);
    return !f.exists() || f.remove();
  }

  QString exe = QCoreApplication::applicationFilePath();
  if (exe.isEmpty()) {
    exe = QStringLiteral("launchy");
  }
  if (exe.contains(u'\r') || exe.contains(u'\n') ||
      exe.contains(QChar(u'\0'))) {
    return false;
  }

  const QString desktop = QStringLiteral(
                              "[Desktop Entry]\n"
                              "Type=Application\n"
                              "Name=Launchy\n"
                              "Comment=Modern Keyboard Launcher\n"
                              "Exec=%1 --hidden\n"
                              "Icon=net.launchy.Launchy\n"
                              "Terminal=false\n"
                              "Hidden=false\n"
                              "Categories=Utility;\n"
                              "X-GNOME-Autostart-enabled=true\n")
                              .arg(QuoteExecArg(exe));
  return WriteAutostartFile(path, desktop);
}

}  // namespace launchy
