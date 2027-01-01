#include "platform/windows/win_platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <knownfolders.h>
#include <propkey.h>
#include <shlguid.h>
// clang-format on

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>
#include <cstring>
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

bool IsLnkFile(const QFileInfo& info) {
  return info.suffix().compare(QLatin1StringView("lnk"), Qt::CaseInsensitive) ==
         0;
}

bool IsUrlFile(const QFileInfo& info) {
  return info.suffix().compare(QLatin1StringView("url"), Qt::CaseInsensitive) ==
         0;
}

QString DisplayTitleForFile(const QString& name, const QFileInfo& info) {
  if (!info.isDir() && (IsLnkFile(info) || IsUrlFile(info))) {
    const QString base = info.completeBaseName();
    if (!base.isEmpty()) {
      return base;
    }
  }
  return name;
}

void ParseInternetShortcutFile(const QString& path, QString* url_out,
                               QString* icon_file_out) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
    return;
  }
  const QByteArray data = f.read(16 * 1024);
  const QString text = QString::fromUtf8(data);
  bool in_section = false;
  const QStringList lines = text.split(u'\n');
  for (const QString& raw_line : lines) {
    const QString line = raw_line.trimmed();
    if (line.isEmpty() || line.startsWith(u';') || line.startsWith(u'#')) {
      continue;
    }
    if (line.startsWith(u'[') && line.endsWith(u']')) {
      in_section = (line.compare(QLatin1StringView("[InternetShortcut]"),
                                 Qt::CaseInsensitive) == 0);
      continue;
    }
    if (!in_section) continue;
    const qsizetype eq = line.indexOf(u'=');
    if (eq <= 0) continue;
    const QString key = line.left(eq).trimmed();
    const QString val = line.mid(eq + 1).trimmed();
    if (url_out && key.compare(QLatin1StringView("URL"),
                               Qt::CaseInsensitive) == 0) {
      *url_out = val;
    } else if (icon_file_out &&
               key.compare(QLatin1StringView("IconFile"),
                           Qt::CaseInsensitive) == 0) {
      *icon_file_out = val;
    }
  }
}

bool IsExistingDiskEntry(const QString& path) {
  const std::wstring wpath = QDir::toNativeSeparators(path).toStdWString();
  const DWORD attrs = ::GetFileAttributesW(wpath.c_str());
  return attrs != INVALID_FILE_ATTRIBUTES &&
         (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool IsWindowsJunkFileName(const QString& name) {
  return name.compare(QLatin1StringView("desktop.ini"), Qt::CaseInsensitive) ==
             0 ||
         name.compare(QLatin1StringView("thumbs.db"), Qt::CaseInsensitive) == 0;
}

bool IsWindowsElevatableFile(const QFileInfo& info) {
  const QString ext = info.suffix().toLower();
  return ext == QLatin1StringView("lnk") || ext == QLatin1StringView("exe") ||
         ext == QLatin1StringView("bat") || ext == QLatin1StringView("cmd") ||
         ext == QLatin1StringView("com") || ext == QLatin1StringView("msi") ||
         ext == QLatin1StringView("msc") || ext == QLatin1StringView("ps1");
}

const QList<ItemAction>& SharedWinFileActions(bool is_dir,
                                                const QFileInfo& info) {
  auto make_file_actions = [](bool elevatable, bool is_lnk) {
    QList<ItemAction> actions;
    actions.append({"open_file", "Open File", "Enter", false});
    if (elevatable) {
      actions.append(
          {"run_as_admin", "Run as Administrator", "Ctrl+Shift+Enter", false});
    }
    actions.append(
        {"reveal_file", "Open Containing Folder", "Ctrl+Enter", false});
    if (is_lnk) {
      actions.append({"reveal_shortcut", "Open Shortcut Folder", "", false});
    }
    actions.append({"copy_path", "Copy Path", "Ctrl+C", false});
    actions.append({"open_terminal", "Open in Terminal", "", false});
    actions.append({"move_to_trash", "Move to Recycle Bin", "", true});
    return actions;
  };
  static const QList<ItemAction> dir_actions = {
      {"open_file", "Open Folder", "Enter", false},
      {"reveal_file", "Open Containing Folder", "Ctrl+Enter", false},
      {"copy_path", "Copy Path", "Ctrl+C", false},
      {"open_terminal", "Open in Terminal", "", false},
      {"move_to_trash", "Move to Recycle Bin", "", true},
  };
  static const QList<ItemAction> plain_file = make_file_actions(false, false);
  static const QList<ItemAction> elev_file = make_file_actions(true, false);
  static const QList<ItemAction> lnk_file = make_file_actions(true, true);

  if (is_dir) return dir_actions;
  if (IsLnkFile(info)) return lnk_file;
  if (IsWindowsElevatableFile(info)) return elev_file;
  return plain_file;
}

const QList<ItemAction>& SharedUwpAppActions() {
  static const QList<ItemAction> actions = {
      {"launch", "Open", "Enter", false},
      {"copy_target", "Copy App ID", "Ctrl+C", false},
  };
  return actions;
}

const QList<ItemAction>& SharedWinAppActions(bool elevatable, bool is_lnk) {
  auto make_app_actions = [](bool elev, bool lnk) {
    QList<ItemAction> actions = {
        {"launch", "Open", "Enter", false},
    };
    if (elev) {
      actions.append(
          {"run_as_admin", "Run as Administrator", "Ctrl+Shift+Enter", false});
    }
    actions.append(
        {"reveal_desktop", "Open Containing Folder", "Ctrl+Enter", false});
    if (lnk) {
      actions.append({"reveal_shortcut", "Open Shortcut Folder", "", false});
    }
    actions.append({"copy_target", "Copy Path", "Ctrl+C", false});
    return actions;
  };
  static const QList<ItemAction> plain = make_app_actions(false, false);
  static const QList<ItemAction> elev_only = make_app_actions(true, false);
  static const QList<ItemAction> elev_lnk = make_app_actions(true, true);
  static const QList<ItemAction> plain_lnk = make_app_actions(false, true);
  if (elevatable && is_lnk) return elev_lnk;
  if (elevatable) return elev_only;
  if (is_lnk) return plain_lnk;
  return plain;
}

QString FileTabPlaceholder(const QString& name, bool is_dir,
                           const QFileInfo& info) {
  if (is_dir) {
    return QStringLiteral("Browse ") + name + QStringLiteral("...");
  }
  const QString ext = info.suffix().toLower();
  if (ext == QLatin1StringView("exe") || ext == QLatin1StringView("bat") ||
      ext == QLatin1StringView("cmd") || ext == QLatin1StringView("com")) {
    static const QString exec_ph = QStringLiteral("Action or arguments...");
    return exec_ph;
  }
  static const QString default_ph = QStringLiteral("Action...");
  return default_ph;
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

  const QDir::Filters filter =
      spec.dirs_only
          ? (QDir::Dirs | QDir::NoDotAndDotDot)
          : (QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot);
  const QFileInfoList entries =
      dir.entryInfoList(filter, QDir::DirsFirst | QDir::Name);
  for (const QFileInfo& info : entries) {
    if (out->size() >= max_items) return;
    const QString name = info.fileName();
    if (name.startsWith('.')) continue;

    const bool is_dir = info.isDir();
    if (!is_dir && IsWindowsJunkFileName(name)) continue;
    if (is_dir && IsIgnoredDirectoryName(name)) continue;

    const QString full_path = info.absoluteFilePath();
    if (!is_dir && !info.exists() &&
        !(IsLnkFile(info) && IsExistingDiskEntry(full_path))) {
      continue;
    }
    const QString canon_key = full_path.toLower();
    if (!seen_paths->contains(canon_key)) {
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
        seen_paths->insert(canon_key);
        const QString native_path = QDir::toNativeSeparators(full_path);
        CatalogItem item;
        item.id = "file:" + canon_key;
        item.title = DisplayTitleForFile(name, info);
        item.subtitle = native_path;
        item.keywords = dir_path;
        item.target = full_path;
        item.copy_text = native_path;
        item.icon_name = "mime:" + full_path;
        if (!is_dir && IsUrlFile(info)) {
          QString icon_file;
          ParseInternetShortcutFile(full_path, nullptr, &icon_file);
          if (!icon_file.isEmpty() && QFileInfo::exists(icon_file)) {
            item.icon_name = icon_file;
          }
        }
        item.kind = is_dir ? ItemKind::kDirectory : ItemKind::kFile;
        item.supports_tab_chain = true;
        item.tab_placeholder = FileTabPlaceholder(name, is_dir, info);
        item.actions = SharedWinFileActions(is_dir, info);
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

struct ComInitGuard {
  HRESULT hr = E_FAIL;
  ComInitGuard()
      : hr(::CoInitializeEx(
            nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)) {}
  ~ComInitGuard() {
    if (SUCCEEDED(hr)) {
      ::CoUninitialize();
    }
  }
  bool Ok() const { return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE; }
};

QString System32BinaryPath(const wchar_t* filename) {
  UINT cap = MAX_PATH;
  std::wstring buf(cap, L'\0');
  UINT len = ::GetSystemDirectoryW(buf.data(), cap);
  if (len > cap) {
    buf.resize(len);
    len = ::GetSystemDirectoryW(buf.data(), len);
  }
  if (len == 0 || len >= buf.size()) {
    return {};
  }
  buf.resize(len);
  const QString dir = QString::fromStdWString(buf);
  return QDir::toNativeSeparators(dir + u'/' + QString::fromWCharArray(filename));
}

bool ShellExecuteWithCom(const wchar_t* verb, const QString& target,
                         const QString& args, const QString& workdir) {
  ComInitGuard com;
  if (!com.Ok()) return false;

  const std::wstring wtarget = target.toStdWString();
  const std::wstring wargs = args.toStdWString();
  const std::wstring wdir = workdir.toStdWString();

  SHELLEXECUTEINFOW sei{};
  sei.cbSize = sizeof(sei);
  sei.fMask = 0;
  sei.hwnd = nullptr;
  sei.lpVerb = verb;
  sei.lpFile = wtarget.c_str();
  sei.lpParameters = wargs.empty() ? nullptr : wargs.c_str();
  sei.lpDirectory = wdir.empty() ? nullptr : wdir.c_str();
  sei.nShow = SW_SHOWNORMAL;
  return ::ShellExecuteExW(&sei) != FALSE;
}

bool ShellOpenWithCom(const QString& target, const QString& args,
                      const QString& workdir) {
  return ShellExecuteWithCom(L"open", target, args, workdir);
}

bool ResolveShellLink(const QString& lnk_path, QString* target_out,
                      QString* args_out, QString* workdir_out) {
  ComInitGuard com;
  if (!com.Ok()) return false;

  IShellLinkW* psl = nullptr;
  HRESULT hr = ::CoCreateInstance(CLSID_ShellLink, nullptr,
                                  CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&psl));
  if (FAILED(hr) || !psl) return false;

  IPersistFile* ppf = nullptr;
  hr = psl->QueryInterface(IID_PPV_ARGS(&ppf));
  if (SUCCEEDED(hr) && ppf) {
    const std::wstring wlnk = lnk_path.toStdWString();
    hr = ppf->Load(wlnk.c_str(), STGM_READ);
    if (SUCCEEDED(hr)) {
      wchar_t target_buf[MAX_PATH] = {};
      wchar_t args_buf[1024] = {};
      wchar_t dir_buf[MAX_PATH] = {};
      if (SUCCEEDED(psl->GetPath(target_buf, MAX_PATH, nullptr, 0))) {
        *target_out = QString::fromWCharArray(target_buf);
      }
      if (SUCCEEDED(psl->GetArguments(args_buf, 1024))) {
        *args_out = QString::fromWCharArray(args_buf);
      }
      if (SUCCEEDED(psl->GetWorkingDirectory(dir_buf, MAX_PATH))) {
        *workdir_out = QString::fromWCharArray(dir_buf);
      }
    }
    ppf->Release();
  }
  psl->Release();
  return SUCCEEDED(hr) && !target_out->isEmpty();
}

QString QuoteWinCmdArg(const QString& arg) {
  QString clean = arg;
  clean.remove(QChar(u'\0'));
  const bool needs_quotes = clean.isEmpty() || clean.contains(u' ') ||
                            clean.contains(u'\t') || clean.contains(u'"');
  if (!needs_quotes) {
    return clean;
  }
  QString out;
  out.reserve(clean.size() + 4);
  out.append(u'"');
  int backslashes = 0;
  for (QChar ch : clean) {
    if (ch == u'\\') {
      ++backslashes;
    } else if (ch == u'"') {
      out.append(QString(backslashes * 2 + 1, u'\\'));
      out.append(u'"');
      backslashes = 0;
    } else {
      if (backslashes > 0) {
        out.append(QString(backslashes, u'\\'));
        backslashes = 0;
      }
      out.append(ch);
    }
  }
  if (backslashes > 0) {
    out.append(QString(backslashes * 2, u'\\'));
  }
  out.append(u'"');
  return out;
}

QString JoinWinCmdArgs(const QStringList& args) {
  QStringList quoted;
  quoted.reserve(args.size());
  for (const QString& a : args) {
    quoted.append(QuoteWinCmdArg(a));
  }
  return quoted.join(u' ');
}

QString WindowsDirBinaryPath(const wchar_t* filename) {
  UINT cap = MAX_PATH;
  std::wstring buf(cap, L'\0');
  UINT len = ::GetWindowsDirectoryW(buf.data(), cap);
  if (len > cap) {
    buf.resize(len);
    len = ::GetWindowsDirectoryW(buf.data(), len);
  }
  if (len == 0 || len >= buf.size()) {
    return {};
  }
  buf.resize(len);
  const QString dir = QString::fromStdWString(buf);
  return QDir::toNativeSeparators(dir + u'/' + QString::fromWCharArray(filename));
}

bool LaunchAppsFolderItem(const QString& aumid, const QString& args_str) {
  if (aumid.isEmpty() || aumid.contains(QChar(u'\0')) ||
      aumid.contains(u'\r') || aumid.contains(u'\n')) {
    return false;
  }

  {
    ComInitGuard com;
    if (com.Ok()) {
      IApplicationActivationManager* mgr = nullptr;
      HRESULT hr = ::CoCreateInstance(
          CLSID_ApplicationActivationManager, nullptr, CLSCTX_LOCAL_SERVER,
          IID_PPV_ARGS(&mgr));
      if (SUCCEEDED(hr) && mgr) {
        const std::wstring waumid = aumid.toStdWString();
        const std::wstring wargs = args_str.toStdWString();
        DWORD pid = 0;
        hr = mgr->ActivateApplication(
            waumid.c_str(), wargs.empty() ? nullptr : wargs.c_str(), AO_NONE,
            &pid);
        mgr->Release();
        if (SUCCEEDED(hr)) {
          return true;
        }
      }
    }
  }

  const QString shell_target = QStringLiteral("shell:AppsFolder\\") + aumid;
  if (ShellOpenWithCom(shell_target, args_str, QString())) {
    return true;
  }

  const QString explorer_exe = WindowsDirBinaryPath(L"explorer.exe");
  if (!explorer_exe.isEmpty() && QFileInfo::exists(explorer_exe)) {
    qint64 pid = 0;
    return QProcess::startDetached(explorer_exe, {shell_target}, {}, &pid);
  }
  return false;
}

void ScanAppsFolder(QSet<QString>* seen_names, QList<CatalogItem>* out) {
  ComInitGuard com;
  if (!com.Ok()) return;

  IShellItem* apps_folder = nullptr;
  HRESULT hr = ::SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT,
                                      nullptr, IID_PPV_ARGS(&apps_folder));
  if (FAILED(hr) || !apps_folder) {
    return;
  }

  IEnumShellItems* enum_items = nullptr;
  hr = apps_folder->BindToHandler(nullptr, BHID_EnumItems,
                                  IID_PPV_ARGS(&enum_items));
  if (FAILED(hr) || !enum_items) {
    apps_folder->Release();
    return;
  }

  QSet<QString> seen_aumids;
  IShellItem* child = nullptr;
  while (enum_items->Next(1, &child, nullptr) == S_OK) {
    if (!child) continue;

    LPWSTR raw_name = nullptr;
    QString title;
    if (SUCCEEDED(child->GetDisplayName(SIGDN_NORMALDISPLAY, &raw_name)) &&
        raw_name) {
      title = QString::fromWCharArray(raw_name).trimmed();
      ::CoTaskMemFree(raw_name);
    }

    const QString lower_title = title.toLower();
    const bool skip_title =
        title.isEmpty() ||
        lower_title.contains(QLatin1StringView("uninstall")) ||
        lower_title == QLatin1StringView("launchy") ||
        seen_names->contains(lower_title);

    QString aumid;
    if (!skip_title) {
      IShellItem2* item2 = nullptr;
      if (SUCCEEDED(child->QueryInterface(IID_PPV_ARGS(&item2))) && item2) {
        LPWSTR raw_aumid = nullptr;
        if (SUCCEEDED(item2->GetString(PKEY_AppUserModel_ID, &raw_aumid)) &&
            raw_aumid) {
          aumid = QString::fromWCharArray(raw_aumid).trimmed();
          ::CoTaskMemFree(raw_aumid);
        }
        item2->Release();
      }
      if (aumid.isEmpty()) {
        LPWSTR raw_rel = nullptr;
        if (SUCCEEDED(child->GetDisplayName(SIGDN_PARENTRELATIVEPARSING,
                                            &raw_rel)) &&
            raw_rel) {
          aumid = QString::fromWCharArray(raw_rel).trimmed();
          ::CoTaskMemFree(raw_rel);
        }
      }
    }

    child->Release();
    child = nullptr;

    if (skip_title || aumid.isEmpty() || aumid.contains(QChar(u'\0')) ||
        aumid.contains(u'\r') || aumid.contains(u'\n')) {
      continue;
    }

    const QString lower_aumid = aumid.toLower();
    if (seen_aumids.contains(lower_aumid)) {
      continue;
    }
    seen_aumids.insert(lower_aumid);
    seen_names->insert(lower_title);

    const QString shell_target = QStringLiteral("shell:AppsFolder\\") + aumid;
    static const QString app_sub = QStringLiteral("Application");
    static const QString app_tab_ph = QStringLiteral("Action or arguments...");
    CatalogItem app;
    app.id = QStringLiteral("uwp:") + lower_aumid;
    app.title = title;
    app.subtitle = app_sub;
    app.keywords = aumid;
    app.target = shell_target;
    app.exec_argv = {shell_target};
    app.icon_name = QStringLiteral("uwp:") + aumid;
    app.copy_text = shell_target;
    app.kind = ItemKind::kApplication;
    app.supports_tab_chain = true;
    app.tab_placeholder = app_tab_ph;
    app.actions = SharedUwpAppActions();
    out->append(std::move(app));
  }

  enum_items->Release();
  apps_folder->Release();
}

}  // namespace

QList<CatalogItem> WinPlatform::ScanApplications() const {
  QList<CatalogItem> items;
  QSet<QString> seen_names;

  const QStringList filters = {QStringLiteral("*.lnk"), QStringLiteral("*.exe"),
                               QStringLiteral("*.url")};
  for (const QString& root : StartMenuRoots()) {
    QDirIterator it(root, filters, QDir::Files | QDir::System,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
      const QString full_path = it.next();
      const QFileInfo info(full_path);
      if (!info.exists() &&
          !(IsLnkFile(info) && IsExistingDiskEntry(full_path))) {
        continue;
      }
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

      static const QString app_sub = QStringLiteral("Application");
      static const QString app_tab_ph = QStringLiteral("Action or arguments...");
      CatalogItem app;
      app.id = "app:" + full_path.toLower();
      app.title = title;
      app.subtitle = app_sub;
      app.keywords = info.fileName();
      app.target = full_path;
      app.exec_argv = {full_path};
      app.icon_name = "mime:" + full_path;
      app.copy_text = QDir::toNativeSeparators(full_path);
      app.kind = ItemKind::kApplication;
      app.supports_tab_chain = true;
      app.tab_placeholder = app_tab_ph;
      app.actions =
          SharedWinAppActions(IsWindowsElevatableFile(info), IsLnkFile(info));
      items.append(std::move(app));
    }
  }
  ScanAppsFolder(&seen_names, &items);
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
    const QString native_target =
        QDir::toNativeSeparators(target_info.absoluteFilePath());
    CatalogItem item;
    item.id = "recent:" + lower_target;
    item.title = DisplayTitleForFile(target_info.fileName(), target_info);
    item.subtitle = native_target;
    item.keywords = target_info.absolutePath();
    item.target = target_info.absoluteFilePath();
    item.copy_text = native_target;
    item.icon_name = "mime:" + item.target;
    item.kind = is_dir ? ItemKind::kDirectory : ItemKind::kFile;
    item.supports_tab_chain = true;
    item.tab_placeholder =
        FileTabPlaceholder(item.title, is_dir, target_info);
    item.actions = SharedWinFileActions(is_dir, target_info);
    out.append(std::move(item));
  }
  return out;
}

QList<CatalogItem> WinPlatform::ScanBookmarks() const {
  const QStringList browser_roots = GetBookmarkWatchPaths();
  if (browser_roots.isEmpty()) return {};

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

QStringList WinPlatform::GetBookmarkWatchPaths() const {
  const QString local_app = qEnvironmentVariable("LOCALAPPDATA");
  if (local_app.isEmpty()) return {};

  return {
      local_app + QStringLiteral("/Google/Chrome/User Data"),
      local_app + QStringLiteral("/Microsoft/Edge/User Data"),
      local_app + QStringLiteral("/BraveSoftware/Brave-Browser/User Data"),
      local_app + QStringLiteral("/Chromium/User Data"),
  };
}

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
  if (action_id == QLatin1StringView("reveal_shortcut")) {
    return RevealInFileManager(item.target);
  }
  if (action_id == QLatin1StringView("reveal_desktop") ||
      action_id == QLatin1StringView("reveal_file")) {
    if (item.target.endsWith(QLatin1StringView(".lnk"), Qt::CaseInsensitive)) {
      QString resolved_target;
      QString resolved_args;
      QString resolved_dir;
      if (ResolveShellLink(item.target, &resolved_target, &resolved_args,
                           &resolved_dir) &&
          !resolved_target.isEmpty() && QFileInfo::exists(resolved_target)) {
        return RevealInFileManager(resolved_target);
      }
    }
    return RevealInFileManager(item.target);
  }
  if (action_id == QLatin1StringView("run_as_admin")) {
    const QString program =
        !item.exec_argv.isEmpty() ? item.exec_argv.first() : item.target;
    if (program.isEmpty() ||
        program.startsWith(QLatin1StringView("shell:AppsFolder\\"),
                           Qt::CaseInsensitive)) {
      return false;
    }
    const QString args_str = item.exec_argv.size() > 1
                                 ? JoinWinCmdArgs(item.exec_argv.mid(1))
                                 : QString();
    QString workdir = item.working_dir;
    if (workdir.isEmpty()) {
      const QFileInfo pinfo(program);
      if (!pinfo.absolutePath().isEmpty() && pinfo.exists()) {
        workdir = pinfo.absolutePath();
      } else {
        workdir = QDir::homePath();
      }
    }
    return ShellExecuteWithCom(L"runas", QDir::toNativeSeparators(program),
                               args_str, QDir::toNativeSeparators(workdir));
  }
  if (action_id == QLatin1StringView("open_terminal")) {
    QFileInfo info(item.target);
    QString dir = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
    return OpenInTerminal(dir);
  }
  if (action_id == QLatin1StringView("move_to_trash")) {
    return MoveToTrash(item.target);
  }
  if (action_id != QLatin1StringView("run_with_args") &&
      (action_id == QLatin1StringView("open_file") ||
       item.kind == ItemKind::kFile || item.kind == ItemKind::kDirectory)) {
    const QFileInfo info(item.target);
    const QString workdir = QDir::toNativeSeparators(
        info.isDir() ? info.absoluteFilePath() : info.absolutePath());
    return ShellOpenWithCom(QDir::toNativeSeparators(item.target), QString(),
                            workdir);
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

  constexpr QLatin1StringView kAppsPrefix("shell:AppsFolder\\");
  if (item.exec_argv.first().startsWith(kAppsPrefix, Qt::CaseInsensitive)) {
    const QString aumid = item.exec_argv.first().mid(kAppsPrefix.size());
    const QString args_str = item.exec_argv.size() > 1
                                 ? JoinWinCmdArgs(item.exec_argv.mid(1))
                                 : QString();
    return LaunchAppsFolderItem(aumid, args_str);
  }

  const QString program = QDir::toNativeSeparators(item.exec_argv.first());
  const QString workdir = QDir::toNativeSeparators(
      !item.working_dir.isEmpty()
          ? item.working_dir
          : (item.kind == ItemKind::kFile
                 ? QFileInfo(item.target).absolutePath()
                 : QDir::homePath()));
  if (item.exec_argv.size() == 1) {
    return ShellOpenWithCom(program, QString(), workdir);
  }

  QStringList args = item.exec_argv.mid(1);
  if (program.endsWith(QLatin1StringView(".lnk"), Qt::CaseInsensitive)) {
    QString target;
    QString lnk_args;
    QString lnk_dir;
    if (ResolveShellLink(program, &target, &lnk_args, &lnk_dir)) {
      const QFileInfo target_info(target);
      const QString ext = target_info.suffix().toLower();
      const bool is_exec =
          target_info.isFile() &&
          (ext == QLatin1StringView("exe") || ext == QLatin1StringView("com") ||
           ext == QLatin1StringView("bat") || ext == QLatin1StringView("cmd"));
      if (is_exec && lnk_args.isEmpty()) {
        const QString eff_dir = !item.working_dir.isEmpty()
                                    ? workdir
                                    : (!lnk_dir.isEmpty() ? lnk_dir : workdir);
        return ShellOpenWithCom(QDir::toNativeSeparators(target),
                                JoinWinCmdArgs(args),
                                QDir::toNativeSeparators(eff_dir));
      }
    }
    return ShellOpenWithCom(program, JoinWinCmdArgs(args), workdir);
  }

  return ShellOpenWithCom(program, JoinWinCmdArgs(args), workdir);
}

bool WinPlatform::OpenUrl(QStringView url) const {
  if (!IsAllowedWebUrl(url)) {
    return false;
  }
  return ShellOpenWithCom(url.trimmed().toString(), QString(), QString());
}

bool WinPlatform::RevealInFileManager(QStringView path) const {
  const QString raw = path.toString().trimmed();
  if (raw.isEmpty() || raw.contains(QChar(u'\0'))) {
    return false;
  }
  ComInitGuard com;
  if (!com.Ok()) return false;

  const QString native = QDir::toNativeSeparators(raw);
  const std::wstring wpath = native.toStdWString();
  PIDLIST_ABSOLUTE pidl = ::ILCreateFromPathW(wpath.c_str());
  if (!pidl) {
    return false;
  }
  const HRESULT hr = ::SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
  ::ILFree(pidl);
  return SUCCEEDED(hr);
}

bool WinPlatform::OpenInTerminal(QStringView dir_path) const {
  const QString native = QDir::toNativeSeparators(dir_path.toString());
  const QString wt_path =
      QStandardPaths::findExecutable(QStringLiteral("wt.exe"));
  if (!wt_path.isEmpty()) {
    return ShellOpenWithCom(wt_path, QStringLiteral("-d ."), native);
  }
  for (const char* shell : {"pwsh.exe", "powershell.exe"}) {
    const QString exe =
        QStandardPaths::findExecutable(QString::fromLatin1(shell));
    if (exe.isEmpty()) continue;
    return ShellOpenWithCom(exe, QString(), native);
  }
  const QString cmd_exe = System32BinaryPath(L"cmd.exe");
  if (!cmd_exe.isEmpty() && QFileInfo::exists(cmd_exe)) {
    return ShellOpenWithCom(cmd_exe, QString(), native);
  }
  return false;
}

bool WinPlatform::MoveToTrash(QStringView path) const {
  const QString raw = path.toString();
  if (raw.isEmpty() || raw.contains(QChar(u'\0')) || raw.contains(u'*') ||
      raw.contains(u'?') || !QFileInfo(raw).isAbsolute()) {
    return false;
  }

  ComInitGuard com;
  if (!com.Ok()) return false;

  IFileOperation* pfo = nullptr;
  HRESULT hr = ::CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(&pfo));
  if (FAILED(hr) || !pfo) {
    return false;
  }

#ifndef FOFX_RECYCLEONDELETE
#define FOFX_RECYCLEONDELETE 0x00080000
#endif
  const DWORD flags = FOFX_RECYCLEONDELETE | FOF_ALLOWUNDO | FOF_SILENT |
                      FOF_NOCONFIRMATION | FOF_NOERRORUI;
  hr = pfo->SetOperationFlags(flags);
  if (SUCCEEDED(hr)) {
    IShellItem* psi = nullptr;
    const QString native = QDir::toNativeSeparators(QDir::cleanPath(raw));
    const std::wstring wpath = native.toStdWString();
    hr = ::SHCreateItemFromParsingName(wpath.c_str(), nullptr,
                                       IID_PPV_ARGS(&psi));
    if (SUCCEEDED(hr) && psi) {
      hr = pfo->DeleteItem(psi, nullptr);
      psi->Release();
    }
  }
  if (SUCCEEDED(hr)) {
    hr = pfo->PerformOperations();
  }
  BOOL aborted = FALSE;
  if (SUCCEEDED(hr)) {
    pfo->GetAnyOperationsAborted(&aborted);
  }
  pfo->Release();
  return SUCCEEDED(hr) && !aborted;
}

bool WinPlatform::ExecuteSystemCommand(QStringView command_id) const {
  if (command_id == QLatin1StringView("sys:lock")) {
    return ::LockWorkStation() != FALSE;
  }
  if (command_id == QLatin1StringView("sys:suspend")) {
    HMODULE mod = ::LoadLibraryExW(L"powrprof.dll", nullptr,
                                   LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!mod) {
      return false;
    }
    using SetSuspendStateFn = BOOLEAN(WINAPI*)(BOOLEAN, BOOLEAN, BOOLEAN);
    const FARPROC raw_proc = ::GetProcAddress(mod, "SetSuspendState");
    SetSuspendStateFn fn = nullptr;
    if (raw_proc) {
      static_assert(sizeof(fn) == sizeof(raw_proc));
      std::memcpy(&fn, &raw_proc, sizeof(fn));
    }
    bool ok = false;
    if (fn) {
      ok = (fn(FALSE, FALSE, FALSE) != FALSE);
    }
    ::FreeLibrary(mod);
    return ok;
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
    const QString shutdown_exe = System32BinaryPath(L"shutdown.exe");
    if (shutdown_exe.isEmpty() || !QFileInfo::exists(shutdown_exe)) {
      return false;
    }
    return QProcess::startDetached(
        shutdown_exe, {QStringLiteral("/r"), QStringLiteral("/t"),
                       QStringLiteral("0")});
  }
  if (command_id == QLatin1StringView("sys:shutdown")) {
    const QString shutdown_exe = System32BinaryPath(L"shutdown.exe");
    if (shutdown_exe.isEmpty() || !QFileInfo::exists(shutdown_exe)) {
      return false;
    }
    return QProcess::startDetached(
        shutdown_exe, {QStringLiteral("/s"), QStringLiteral("/t"),
                       QStringLiteral("0")});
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
