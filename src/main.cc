#include <QApplication>
#include <QIcon>
#include <QThreadPool>
#include <cstdio>
#include <memory>
#include <string_view>

#include "app/config_store.h"
#include "app/history_db.h"
#include "app/translator.h"
#include "platform/linux/ipc_server.h"
#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "platform/windows/win_global_hotkey.h"
#include "platform/windows/win_platform.h"
#else
#include "platform/linux/global_shortcuts_portal.h"
#include "platform/linux/linux_platform.h"
#endif
#include "ui/launcher_window.h"

namespace {

void PrintUsage() {
  std::puts(
      "Launchy\n"
      "\n"
      "Usage:\n"
      "  launchy               Start daemon and show bar (or toggle if "
      "running)\n"
      "  launchy --hidden      Start daemon hidden in background\n"
      "  launchy --scan-stats  Print indexed apps/files/recent/bookmarks and "
      "exit\n"
      "  launchy toggle        Toggle running daemon window\n"
      "  launchy quit          Stop running daemon");
}

}  // namespace

int main(int argc, char* argv[]) {
#ifdef Q_OS_WIN
  ::SetDllDirectoryW(L"");
#endif
  bool start_hidden = false;
  if (argc > 1) {
    std::string_view arg(argv[1]);
    if (arg == "-h" || arg == "--help") {
      PrintUsage();
      return 0;
    }
    if (arg == "--scan-stats") {
      const bool verbose =
          argc > 2 && std::string_view(argv[2]) == "--verbose";
      QCoreApplication cli_app(argc, argv);
      launchy::AppConfig config = launchy::ConfigStore::LoadOrCreateDefault();
#ifdef Q_OS_WIN
      launchy::WinPlatform platform;
#else
      launchy::LinuxPlatform platform;
#endif
      const auto apps = config.index_applications
                            ? platform.ScanApplications()
                            : QList<launchy::CatalogItem>{};
      const auto files = platform.ScanUserCatalog(config.catalog_directories);
      const auto recent = config.index_recent_files
                              ? platform.ScanRecentFiles()
                              : QList<launchy::CatalogItem>{};
      const auto bookmarks = config.index_bookmarks
                                 ? platform.ScanBookmarks()
                                 : QList<launchy::CatalogItem>{};
      std::printf("apps=%lld files=%lld recent=%lld bookmarks=%lld\n",
                  static_cast<long long>(apps.size()),
                  static_cast<long long>(files.size()),
                  static_cast<long long>(recent.size()),
                  static_cast<long long>(bookmarks.size()));
      if (verbose) {
        for (const auto& item : apps) {
          std::printf("app\t%s\t%s\t%s\n", qPrintable(item.id),
                      qPrintable(item.title), qPrintable(item.target));
        }
        for (const auto& item : files) {
          std::printf("file\t%s\t%s\t%s\n", qPrintable(item.id),
                      qPrintable(item.title), qPrintable(item.target));
        }
      }
      return 0;
    }
    if (arg == "toggle") {
      QCoreApplication cli_app(argc, argv);
      QString err;
      if (!launchy::SendIpcCommand("toggle", &err)) {
        std::fprintf(stderr, "%s\n", qPrintable(err));
        return 1;
      }
      return 0;
    }
    if (arg == "quit") {
      QCoreApplication cli_app(argc, argv);
      QString err;
      if (!launchy::SendIpcCommand("quit", &err)) {
        std::fprintf(stderr, "%s\n", qPrintable(err));
        return 1;
      }
      return 0;
    }
    if (arg == "--hidden") {
      start_hidden = true;
    } else {
      std::fprintf(stderr, "Unknown argument: %s\n", argv[1]);
      PrintUsage();
      return 2;
    }
  }

  int rc = 0;
  {
    QApplication::setApplicationName("Launchy");
    QApplication::setDesktopFileName("net.launchy.Launchy");
    QApplication app(argc, argv);

    // Single-instance check: if daemon is already running, toggle it (unless
    // --hidden).
    if (!launchy::SendIpcCommand(start_hidden ? "noop" : "toggle")) {
      app.setQuitOnLastWindowClosed(false);
#ifndef Q_OS_WIN
      QIcon app_icon = QIcon::fromTheme(QStringLiteral("net.launchy.Launchy"));
      if (app_icon.isNull()) {
        app_icon = QIcon(QStringLiteral(":/icons/net.launchy.Launchy.svg"));
      }
#else
      QIcon app_icon(QStringLiteral(":/icons/net.launchy.Launchy.svg"));
#endif
      if (!app_icon.isNull()) {
        app.setWindowIcon(app_icon);
      }

      {
        launchy::AppConfig config = launchy::ConfigStore::LoadOrCreateDefault();
        launchy::TranslationManager::ApplyLanguage(config.language);
        const QString initial_hotkey = config.global_hotkey;
        launchy::HistoryDb history_db;
        history_db.Open();

        launchy::IpcServer ipc_server;
        QString ipc_err;
        if (!ipc_server.Start(&ipc_err)) {
          std::fprintf(stderr, "[ipc] warning: %s\n", qPrintable(ipc_err));
        }

#ifdef Q_OS_WIN
        launchy::WinGlobalHotkey hotkey(initial_hotkey);
        auto platform = std::make_unique<launchy::WinPlatform>();
#else
        (void)initial_hotkey;
        launchy::GlobalShortcutsPortal hotkey;
        auto platform = std::make_unique<launchy::LinuxPlatform>();
#endif

        launchy::LauncherWindow window(std::move(platform), std::move(config),
                                       &history_db);

        auto handle_quit = [&ipc_server, &app]() {
          ipc_server.Stop();
          app.quit();
        };
        QObject::connect(&ipc_server, &launchy::IpcServer::ToggleRequested,
                         &window,
                         [&window]() { window.ToggleLauncher("ipc toggle", ""); });
        QObject::connect(&ipc_server, &launchy::IpcServer::QuitRequested, &app,
                         handle_quit, Qt::QueuedConnection);

#ifdef Q_OS_WIN
        QObject::connect(&hotkey, &launchy::WinGlobalHotkey::Activated, &window,
                         [&window](const QString& /*id*/,
                                   const QString& token) {
                           window.ToggleLauncher("hotkey", token);
                         });
        QObject::connect(&hotkey, &launchy::WinGlobalHotkey::StatusChanged,
                         &window, &launchy::LauncherWindow::SetPortalStatus);
        QObject::connect(&hotkey, &launchy::WinGlobalHotkey::ConfigureNotice,
                         &window,
                         &launchy::LauncherWindow::OnHotkeyConfigureNotice);
        QObject::connect(&hotkey, &launchy::WinGlobalHotkey::HotkeyPersisted,
                         &window, &launchy::LauncherWindow::SetGlobalHotkey);
        QObject::connect(&window,
                         &launchy::LauncherWindow::ConfigureHotkeyRequested,
                         &hotkey,
                         &launchy::WinGlobalHotkey::ConfigureShortcuts);
#else
        QObject::connect(&hotkey, &launchy::GlobalShortcutsPortal::Activated,
                         &window,
                         [&window](const QString& /*id*/,
                                   const QString& token) {
                           window.ToggleLauncher("portal shortcut", token);
                         });
        QObject::connect(&hotkey, &launchy::GlobalShortcutsPortal::StatusChanged,
                         &window, &launchy::LauncherWindow::SetPortalStatus);
        QObject::connect(
            &hotkey, &launchy::GlobalShortcutsPortal::ConfigureNotice, &window,
            &launchy::LauncherWindow::OnHotkeyConfigureNotice);
        QObject::connect(&window,
                         &launchy::LauncherWindow::ConfigureHotkeyRequested,
                         &hotkey,
                         &launchy::GlobalShortcutsPortal::ConfigureShortcuts);
#endif
        QObject::connect(&window, &launchy::LauncherWindow::QuitRequested, &app,
                         handle_quit, Qt::QueuedConnection);

        hotkey.Initialize();

        if (!start_hidden) {
          window.ShowLauncher("startup", "");
        } else {
          std::fprintf(stderr, "[daemon] started hidden\n");
        }

        rc = app.exec();
        ipc_server.Stop();
      }

      QThreadPool::globalInstance()->waitForDone(2000);
    }
  }
  std::fflush(nullptr);
#ifdef Q_OS_WIN
  // All app objects (SQLite DB, IPC server, hotkey, tray, QApplication) have
  // already been cleanly destroyed above. Bypass MinGW/Qt6 DLL_PROCESS_DETACH
  // teardown where QThreadPool worker threads can deadlock on the Windows
  // loader lock.
  ::TerminateProcess(::GetCurrentProcess(), static_cast<UINT>(rc));
#endif
  return rc;
}
