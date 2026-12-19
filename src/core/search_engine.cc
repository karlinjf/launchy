#include "core/search_engine.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>

#include "core/calculator.h"
#include "core/emoji_catalog.h"
#include "core/fuzzy_matcher.h"
#include "core/path_browser.h"
#include "core/time_date.h"

namespace launchy {
namespace {

QString SectionForKind(ItemKind kind) {
  switch (kind) {
    case ItemKind::kApplication:
      return QStringLiteral("Applications");
    case ItemKind::kQuicklink:
      return QStringLiteral("Quicklinks");
    case ItemKind::kRunner:
      return QStringLiteral("Runner");
    case ItemKind::kCommand:
      return QStringLiteral("Commands");
    case ItemKind::kSystemCommand:
      return QStringLiteral("System");
    case ItemKind::kFile:
    case ItemKind::kDirectory:
      return QStringLiteral("Files");
    case ItemKind::kBookmark:
      return QStringLiteral("Bookmarks");
    case ItemKind::kClipboard:
      return QStringLiteral("Clipboard History");
    case ItemKind::kEmoji:
      return QStringLiteral("Emoji & Symbols");
    case ItemKind::kInstantAnswer:
      return QStringLiteral("Instant Answer");
    case ItemKind::kWebSearch:
      return QStringLiteral("Web Search");
    case ItemKind::kUrl:
      return QStringLiteral("Web");
  }
  return QStringLiteral("Results");
}

QString NormalizeItemId(const QString& id) {
  if (id.startsWith(QLatin1StringView("path:"))) {
    return QStringLiteral("file:") + id.mid(5);
  }
  return id;
}

bool IsRunnableExecutableFile(const CatalogItem& item) {
  if (item.kind == ItemKind::kApplication) {
    return true;
  }
  if (item.kind != ItemKind::kFile) {
    return false;
  }
  return item.target.endsWith(QLatin1StringView(".exe"), Qt::CaseInsensitive) ||
         item.target.endsWith(QLatin1StringView(".bat"), Qt::CaseInsensitive) ||
         item.target.endsWith(QLatin1StringView(".cmd"), Qt::CaseInsensitive) ||
         item.target.endsWith(QLatin1StringView(".com"), Qt::CaseInsensitive);
}

CatalogItem MakeChainedActionItem(const CatalogItem& base,
                                  const ItemAction& act) {
  CatalogItem out = base;
  out.title = act.label;
  out.subtitle = base.subtitle.isEmpty()
                     ? base.title
                     : (base.title + QStringLiteral(" — ") + base.subtitle);
  out.actions = {act};
  out.supports_tab_chain = false;
  out.requires_confirmation = base.requires_confirmation || act.is_destructive ||
                              act.id == QLatin1StringView("move_to_trash");
  return out;
}

CatalogItem BuildRunnerRunItem(const RunnerCommand& cmd,
                               const QString& arg_text) {
  const QStringList argv = BuildRunnerArgv(cmd, arg_text);
  const QString display_name =
      !cmd.name.trimmed().isEmpty() ? cmd.name.trimmed() : cmd.keyword.trimmed();
  const QString prog = argv.isEmpty() ? cmd.program.trimmed() : argv.first();
  const QFileInfo prog_info(prog);

  CatalogItem out;
  out.id = cmd.id + QStringLiteral(":run");
  out.title = arg_text.isEmpty() ? display_name
                                 : (display_name + QLatin1Char(' ') + arg_text);
  out.subtitle = argv.join(u' ');
  out.keywords = cmd.keyword;
  out.target = prog;
  out.exec_argv = argv;
  out.copy_text = argv.join(u' ');
  out.icon_name = prog_info.isAbsolute() ? (QStringLiteral("mime:") + prog)
                                         : QStringLiteral("builtin:cmd");
  out.kind = ItemKind::kRunner;
  out.actions = {
      {"launch", "Run Command", "Enter", false},
  };
#ifdef Q_OS_WIN
  out.actions.append(
      {"run_as_admin", "Run as Administrator", "Ctrl+Shift+Enter", false});
#endif
  if (prog_info.isAbsolute()) {
    out.actions.append(
        {"reveal_file", "Open Containing Folder", "Ctrl+Enter", false});
  }
  out.actions.append({"copy_target", "Copy Command", "Ctrl+C", false});
  return out;
}

CatalogItem BuildQuicklinkRunItem(const Quicklink& link, const QString& rest) {
  CatalogItem out;
  out.id = link.id + ":run";
  out.icon_name = link.icon_name;
  out.kind = ItemKind::kWebSearch;

  const bool has_query =
      link.url_template.contains(QLatin1StringView("{query}"));
  if (has_query) {
    const QString url = BuildQuicklinkUrl(link, rest);
    out.title = rest.isEmpty()
                    ? QString("Open %1").arg(link.name)
                    : QString("Search %1 for \"%2\"").arg(link.name, rest);
    out.subtitle = url;
    out.target = url;
    out.copy_text = url;
    out.actions = {
        {"open_url", "Open in Browser", "Enter", false},
        {"copy_target", "Copy URL", "Ctrl+C", false},
    };
  } else if (rest.isEmpty()) {
    out.title = QString("Open %1").arg(link.name);
    out.subtitle = link.url_template;
    out.target = link.url_template;
    out.copy_text = link.url_template;
    out.actions = {
        {"open_url", "Open in Browser", "Enter", false},
        {"copy_target", "Copy URL", "Ctrl+C", false},
    };
  } else {
    out.title = QString("Open %1 & copy prompt").arg(link.name);
    out.subtitle =
        QString("Copies \"%1\" to clipboard · %2").arg(rest, link.url_template);
    out.target = link.url_template;
    out.copy_text = rest;
    out.actions = {
        {"open_and_copy", "Open & Copy Prompt", "Enter", false},
        {"copy_target", "Copy Prompt Only", "Ctrl+C", false},
        {"open_url", "Open URL Only", "", false},
    };
  }
  return out;
}

}  // namespace

SearchEngine::SearchEngine()
    : quicklinks_(DefaultQuicklinks()),
      quicklink_items_(BuildQuicklinkItems()),
      commands_(BuildBuiltinCommands()),
      system_commands_(BuildSystemCommands()) {}

void SearchEngine::SetApplications(QList<CatalogItem> apps) {
  applications_ = std::move(apps);
}

void SearchEngine::SetCatalogFiles(QList<CatalogItem> files) {
  catalog_files_ = std::move(files);
}

void SearchEngine::SetRecentFiles(QList<CatalogItem> recent_files) {
  recent_files_ = std::move(recent_files);
}

void SearchEngine::SetBookmarks(QList<CatalogItem> bookmarks) {
  bookmarks_ = std::move(bookmarks);
}

void SearchEngine::SetClipboardItems(QList<CatalogItem> items) {
  clipboard_items_ = std::move(items);
}

void SearchEngine::SetClipboardHistoryEnabled(bool enabled) {
  clipboard_history_enabled_ = enabled;
}

void SearchEngine::SetQuicklinks(QList<Quicklink> quicklinks) {
  quicklinks_.clear();
  quicklinks_.reserve(quicklinks.size());
  for (auto& link : quicklinks) {
    if (IsAllowedWebUrl(link.url_template)) {
      quicklinks_.append(std::move(link));
    }
  }
  quicklink_items_ = BuildQuicklinkItems();
}

void SearchEngine::SetRunnerCommands(QList<RunnerCommand> commands) {
  runner_commands_.clear();
  runner_commands_.reserve(commands.size());
  for (auto& cmd : commands) {
    if (IsValidRunnerCommand(cmd)) {
      runner_commands_.append(std::move(cmd));
    }
  }
  runner_items_ = BuildRunnerItems();
}

void SearchEngine::SetFallbackQuicklinkId(QString id) {
  fallback_quicklink_id_ = std::move(id);
}

void SearchEngine::SetUsageStats(QHash<QString, UsageStats> stats) {
  usage_stats_.clear();
  for (auto it = stats.cbegin(); it != stats.cend(); ++it) {
    const QString norm_id = NormalizeItemId(it.key());
    auto& dst = usage_stats_[norm_id];
    dst.launch_count += it.value().launch_count;
    dst.last_used_epoch =
        std::max(dst.last_used_epoch, it.value().last_used_epoch);
    dst.demotions += it.value().demotions;
  }
}

void SearchEngine::SetQueryChoices(QHash<QString, QString> choices) {
  query_choices_.clear();
  for (auto it = choices.cbegin(); it != choices.cend(); ++it) {
    query_choices_.insert(it.key(), NormalizeItemId(it.value()));
  }
}

void SearchEngine::SetRecentIds(QStringList recent_ids) {
  recent_ids_.clear();
  recent_ids_.reserve(recent_ids.size());
  for (const QString& id : recent_ids) {
    const QString norm = NormalizeItemId(id);
    if (!recent_ids_.contains(norm)) {
      recent_ids_.append(norm);
    }
  }
}

void SearchEngine::RecordLaunch(QStringView query, const CatalogItem& item,
                                int64_t now_epoch) {
  if (item.id.isEmpty() || item.kind == ItemKind::kInstantAnswer ||
      item.kind == ItemKind::kWebSearch || item.kind == ItemKind::kUrl ||
      item.kind == ItemKind::kClipboard || item.kind == ItemKind::kEmoji) {
    return;
  }

  const QString norm_id = NormalizeItemId(item.id);
  auto& stats = usage_stats_[norm_id];
  stats.launch_count += 1;
  stats.last_used_epoch = now_epoch;

  QString lower_q = query.trimmed().toString().toLower();
  if (!lower_q.isEmpty()) {
    query_choices_.insert(lower_q, norm_id);
  }

  recent_ids_.removeAll(norm_id);
  recent_ids_.prepend(norm_id);
  if (recent_ids_.size() > 20) {
    recent_ids_.resize(20);
  }
}

void SearchEngine::RecordDemotion(const QString& item_id) {
  if (item_id.isEmpty()) {
    return;
  }
  usage_stats_[NormalizeItemId(item_id)].demotions += 1;
}

QList<CatalogItem> SearchEngine::BuildQuicklinkItems() const {
  QList<CatalogItem> items;
  items.reserve(quicklinks_.size());
  for (const auto& link : quicklinks_) {
    const bool has_query =
        link.url_template.contains(QLatin1StringView("{query}"));
    CatalogItem item;
    item.id = link.id;
    item.title = link.name;
    item.subtitle =
        has_query ? QString("Type \"%1 query\" or press Tab to search")
                        .arg(link.keyword)
                  : QString("Type \"%1 prompt\" or press Tab to open & copy")
                        .arg(link.keyword);
    item.keywords = link.keyword;
    item.target = link.url_template;
    item.icon_name = link.icon_name;
    item.copy_text = link.url_template;
    item.kind = ItemKind::kQuicklink;
    item.supports_tab_chain = true;
    item.tab_placeholder = has_query
                               ? QString("Search %1...").arg(link.name)
                               : QString("Prompt for %1...").arg(link.name);
    item.actions = {
        {"chain",
         has_query ? ("Search with " + link.name) : ("Prompt " + link.name),
         "Tab", false},
        {"open_home", "Open URL Template", "Enter", false},
        {"copy_target", "Copy URL Template", "Ctrl+C", false},
    };
    items.append(std::move(item));
  }
  return items;
}

QList<CatalogItem> SearchEngine::BuildRunnerItems() const {
  QList<CatalogItem> items;
  items.reserve(runner_commands_.size());
  for (const auto& cmd : runner_commands_) {
    const bool has_placeholder = HasRunnerPlaceholder(cmd);
    const QString display_name = !cmd.name.trimmed().isEmpty()
                                     ? cmd.name.trimmed()
                                     : cmd.keyword.trimmed();
    const QStringList argv = BuildRunnerArgv(cmd, {});
    const QString prog = argv.isEmpty() ? cmd.program.trimmed() : argv.first();
    const QFileInfo prog_info(prog);

    CatalogItem item;
    item.id = cmd.id;
    item.title = display_name;
    item.subtitle =
        has_placeholder
            ? QString("Type \"%1 args\" or press Tab to run").arg(cmd.keyword)
            : (cmd.arguments.isEmpty() ? prog
                                       : (prog + QLatin1Char(' ') + cmd.arguments));
    item.keywords = cmd.keyword;
    item.target = prog;
    item.exec_argv = argv;
    item.copy_text =
        cmd.arguments.isEmpty() ? prog : (prog + QLatin1Char(' ') + cmd.arguments);
    item.icon_name = prog_info.isAbsolute() ? (QStringLiteral("mime:") + prog)
                                            : QStringLiteral("builtin:cmd");
    item.kind = ItemKind::kRunner;
    item.supports_tab_chain = true;
    item.tab_placeholder = QString("Arguments for %1...").arg(display_name);
    if (has_placeholder) {
      item.actions = {
          {"chain", "Run " + display_name + "...", "Tab", false},
          {"launch", "Run Without Arguments", "Enter", false},
      };
    } else {
      item.actions = {
          {"launch", "Run Command", "Enter", false},
      };
    }
#ifdef Q_OS_WIN
    item.actions.append(
        {"run_as_admin", "Run as Administrator", "Ctrl+Shift+Enter", false});
#endif
    if (prog_info.isAbsolute()) {
      item.actions.append(
          {"reveal_file", "Open Containing Folder", "Ctrl+Enter", false});
    }
    item.actions.append({"copy_target", "Copy Command", "Ctrl+C", false});
    items.append(std::move(item));
  }
  return items;
}

QList<CatalogItem> SearchEngine::BuildBuiltinCommands() const {
  return {
      CatalogItem{
          .id = "cmd:settings",
          .title = "Launchy Settings",
          .subtitle = "Configure theme, catalog folders, and quicklinks",
          .keywords = "preferences options config settings",
          .target = "settings",
          .exec_argv = {},
          .working_dir = "",
          .icon_name = "builtin:settings",
          .copy_text = "",
          .kind = ItemKind::kCommand,
          .supports_tab_chain = false,
          .requires_confirmation = false,
          .tab_placeholder = "",
          .actions = {{"launch", "Open Settings", "Ctrl+,", false}},
      },
      CatalogItem{
          .id = "cmd:preview_toggle",
          .title = "Toggle Preview Pane",
          .subtitle = "Show or hide the Spotlight-style detail pane",
          .keywords = "preview split pane details inspect",
          .target = "toggle_preview",
          .exec_argv = {},
          .working_dir = "",
          .icon_name = "builtin:cmd",
          .copy_text = "",
          .kind = ItemKind::kCommand,
          .supports_tab_chain = false,
          .requires_confirmation = false,
          .tab_placeholder = "",
          .actions = {{"launch", "Toggle Preview", "Ctrl+P", false}},
      },
      CatalogItem{
          .id = "cmd:rebuild",
          .title = "Rebuild Catalog",
          .subtitle = "Rescan apps, files, recent files, and bookmarks",
          .keywords = "rescan refresh index update",
          .target = "rebuild",
          .exec_argv = {},
          .working_dir = "",
          .icon_name = "builtin:cmd",
          .copy_text = "",
          .kind = ItemKind::kCommand,
          .supports_tab_chain = false,
          .requires_confirmation = false,
          .tab_placeholder = "",
          .actions = {{"launch", "Rebuild Now", "Enter", false}},
      },
      CatalogItem{
          .id = "cmd:hotkey",
          .title = "Configure Global Hotkey",
          .subtitle = "Open system shortcut configuration dialog",
          .keywords = "shortcut keybind portal alt+space ctrl+space",
          .target = "configure_hotkey",
          .exec_argv = {},
          .working_dir = "",
          .icon_name = "builtin:cmd",
          .copy_text = "",
          .kind = ItemKind::kCommand,
          .supports_tab_chain = false,
          .requires_confirmation = false,
          .tab_placeholder = "",
          .actions = {{"launch", "Configure Shortcut", "Enter", false}},
      },
      CatalogItem{
          .id = "cmd:theme_toggle",
          .title = "Toggle Dark / Light Mode",
          .subtitle = "Switch Launchy between dark and light themes",
          .keywords = "theme dark light mode appearance switch",
          .target = "theme_toggle",
          .exec_argv = {},
          .working_dir = "",
          .icon_name = "builtin:theme",
          .copy_text = "",
          .kind = ItemKind::kCommand,
          .supports_tab_chain = false,
          .requires_confirmation = false,
          .tab_placeholder = "",
          .actions = {{"launch", "Toggle Theme", "Enter", false}},
      },
      CatalogItem{
          .id = "cmd:theme_dark",
          .title = "Switch to Dark Mode",
          .subtitle = "Use dark appearance for Launchy",
          .keywords = "theme dark mode appearance",
          .target = "theme_dark",
          .exec_argv = {},
          .working_dir = "",
          .icon_name = "builtin:theme",
          .copy_text = "",
          .kind = ItemKind::kCommand,
          .supports_tab_chain = false,
          .requires_confirmation = false,
          .tab_placeholder = "",
          .actions = {{"launch", "Use Dark Mode", "Enter", false}},
      },
      CatalogItem{
          .id = "cmd:theme_light",
          .title = "Switch to Light Mode",
          .subtitle = "Use light appearance for Launchy",
          .keywords = "theme light mode appearance",
          .target = "theme_light",
          .exec_argv = {},
          .working_dir = "",
          .icon_name = "builtin:theme",
          .copy_text = "",
          .kind = ItemKind::kCommand,
          .supports_tab_chain = false,
          .requires_confirmation = false,
          .tab_placeholder = "",
          .actions = {{"launch", "Use Light Mode", "Enter", false}},
      },
      CatalogItem{
          .id = "cmd:theme_system",
          .title = "Use System Theme (Auto)",
          .subtitle = "Follow GNOME / desktop light or dark mode",
          .keywords = "theme system auto follow gnome appearance",
          .target = "theme_system",
          .exec_argv = {},
          .working_dir = "",
          .icon_name = "builtin:theme",
          .copy_text = "",
          .kind = ItemKind::kCommand,
          .supports_tab_chain = false,
          .requires_confirmation = false,
          .tab_placeholder = "",
          .actions = {{"launch", "Follow System Theme", "Enter", false}},
      },
      CatalogItem{
          .id = "cmd:clipboard",
          .title = "Clipboard History",
          .subtitle = "Type \"cb\" or press Tab to search copied text",
          .keywords = "cb clip clipboard history paste",
          .target = "clipboard",
          .exec_argv = {},
          .working_dir = "",
          .icon_name = "builtin:clipboard",
          .copy_text = "",
          .kind = ItemKind::kCommand,
          .supports_tab_chain = true,
          .requires_confirmation = false,
          .tab_placeholder = "Filter clipboard history...",
          .actions = {{"chain", "Browse Clipboard History", "Tab", false}},
      },
      CatalogItem{
          .id = "cmd:clear_clipboard",
          .title = "Clear Clipboard History",
          .subtitle = "Remove all remembered clipboard entries",
          .keywords = "cb clip clipboard clear wipe purge",
          .target = "clear_clipboard",
          .exec_argv = {},
          .working_dir = "",
          .icon_name = "builtin:clipboard",
          .copy_text = "",
          .kind = ItemKind::kCommand,
          .supports_tab_chain = false,
          .requires_confirmation = false,
          .tab_placeholder = "",
          .actions = {{"launch", "Clear History", "Enter", true}},
      },
      CatalogItem{
          .id = "cmd:quit",
          .title = "Quit Launchy",
          .subtitle = "Exit background daemon",
          .keywords = "exit close shutdown daemon",
          .target = "quit",
          .exec_argv = {},
          .working_dir = "",
          .icon_name = "builtin:cmd",
          .copy_text = "",
          .kind = ItemKind::kCommand,
          .supports_tab_chain = false,
          .requires_confirmation = false,
          .tab_placeholder = "",
          .actions = {{"launch", "Quit Launchy", "Enter", true}},
      },
  };
}

QList<CatalogItem> SearchEngine::BuildSystemCommands() const {
  auto make_sys = [](QString id, QString title, QString sub, QString kw,
                     bool confirm) {
    return CatalogItem{
        .id = id,
        .title = title,
        .subtitle = sub,
        .keywords = kw,
        .target = id,
        .exec_argv = {},
        .working_dir = "",
        .icon_name = QStringLiteral("builtin:system"),
        .copy_text = "",
        .kind = ItemKind::kSystemCommand,
        .supports_tab_chain = false,
        .requires_confirmation = confirm,
        .tab_placeholder = "",
        .actions = {{"launch", title, "Enter", confirm}},
    };
  };
  return {
      make_sys("sys:lock", "Lock Screen", "Lock the current desktop session",
               "lock screen security", false),
      make_sys("sys:suspend", "Suspend", "Put the computer to sleep",
               "sleep suspend standby", false),
      make_sys("sys:toggle_gnome_dark", "Toggle System Dark Mode",
               "Toggle GNOME desktop light / dark appearance",
               "gnome dark light system color scheme", false),
      make_sys("sys:empty_trash", "Empty Trash",
               "Permanently delete all items in Trash",
               "trash bin delete clean", true),
      make_sys("sys:logout", "Log Out", "End the current GNOME session",
               "logout sign out session", true),
      make_sys("sys:reboot", "Reboot", "Restart the computer",
               "restart reboot system", true),
      make_sys("sys:shutdown", "Shut Down", "Power off the computer",
               "poweroff shutdown turn off", true),
  };
}

int SearchEngine::ComputeBoost(const QString& item_id,
                               const QString& lower_query,
                               int64_t now_epoch) const {
  const QString norm_id = NormalizeItemId(item_id);
  int boost = 0;
  if (!lower_query.isEmpty()) {
    auto qit = query_choices_.constFind(lower_query);
    if (qit != query_choices_.constEnd() && *qit == norm_id) {
      boost += 150;
    }
  }

  auto sit = usage_stats_.constFind(norm_id);
  if (sit != usage_stats_.constEnd()) {
    const UsageStats& st = *sit;
    if (st.launch_count > 0) {
      boost += static_cast<int>(std::log2(1.0 + st.launch_count) * 18.0);
    }
    if (now_epoch > 0 && st.last_used_epoch > 0) {
      int64_t age = std::max<int64_t>(0, now_epoch - st.last_used_epoch);
      if (age < 3600) {
        boost += 24;
      } else if (age < 86400) {
        boost += 14;
      } else if (age < 7 * 86400) {
        boost += 6;
      }
    }
    boost -= st.demotions * 80;
  }
  return boost;
}

QList<SearchResult> SearchEngine::Search(
    QStringView query, const std::optional<CatalogItem>& chained_item,
    bool show_recent_on_empty, int64_t now_epoch) const {
  QString trimmed = query.trimmed().toString();
  QList<SearchResult> results;

  if (chained_item.has_value()) {
    const CatalogItem& base = *chained_item;
    if (base.id == QLatin1StringView("cmd:clipboard")) {
      return SearchClipboard(trimmed);
    }
    if (base.kind == ItemKind::kQuicklink) {
      Quicklink link{base.id, base.title, base.keywords, base.target,
                     base.icon_name};
      results.append(SearchResult{BuildQuicklinkRunItem(link, trimmed),
                                  1000,
                                  {},
                                  QStringLiteral("Quicklink")});
    } else if (base.kind == ItemKind::kRunner) {
      const RunnerCommand* found = nullptr;
      for (const RunnerCommand& rc : runner_commands_) {
        if (rc.id == base.id) {
          found = &rc;
          break;
        }
      }
      if (found) {
        if (trimmed.isEmpty() && !HasRunnerPlaceholder(*found)) {
          CatalogItem run_item = BuildRunnerRunItem(*found, QString());
          for (int i = 0; i < run_item.actions.size(); ++i) {
            const ItemAction& act = run_item.actions[i];
            CatalogItem action_entry = run_item;
            action_entry.title = act.label;
            action_entry.subtitle = run_item.subtitle;
            action_entry.actions = {act};
            action_entry.supports_tab_chain = false;
            results.append(SearchResult{std::move(action_entry), 1000 - i, {},
                                        QStringLiteral("Runner")});
          }
        } else {
          results.append(SearchResult{BuildRunnerRunItem(*found, trimmed), 1000,
                                      {}, QStringLiteral("Runner")});
        }
      }
    } else if (base.kind == ItemKind::kApplication ||
               base.kind == ItemKind::kFile) {
      if (trimmed.isEmpty()) {
        if (base.actions.isEmpty()) {
          if (base.kind == ItemKind::kApplication) {
            CatalogItem out = base;
            out.title = base.title;
            out.subtitle = QStringLiteral("Run with arguments");
            out.supports_tab_chain = false;
            results.append(SearchResult{std::move(out), 1000, {},
                                        QStringLiteral("Run Command")});
          }
          return results;
        }
        QList<ItemAction> reveal_acts;
        QList<ItemAction> shortcut_acts;
        QList<ItemAction> middle_acts;
        QList<ItemAction> default_acts;
        for (const ItemAction& act : base.actions) {
          if (act.id == QLatin1StringView("reveal_file") ||
              (act.id == QLatin1StringView("reveal_desktop") &&
               act.label == QLatin1StringView("Open Containing Folder"))) {
            reveal_acts.append(act);
          } else if (act.id == QLatin1StringView("reveal_shortcut")) {
            shortcut_acts.append(act);
          } else if (act.id == QLatin1StringView("launch") ||
                     act.id == QLatin1StringView("open_file")) {
            default_acts.append(act);
          } else {
            middle_acts.append(act);
          }
        }
        QList<ItemAction> ordered;
        ordered.append(reveal_acts);
        ordered.append(shortcut_acts);
        ordered.append(middle_acts);
        ordered.append(default_acts);
        for (int i = 0; i < ordered.size(); ++i) {
          results.append(SearchResult{
              MakeChainedActionItem(base, ordered[i]), 1000 - i, {},
              QStringLiteral("Actions")});
        }
      } else {
        for (const ItemAction& act : base.actions) {
          if (auto match = FuzzyMatchString(trimmed, act.label)) {
            results.append(SearchResult{
                MakeChainedActionItem(base, act), 2000 + match->score,
                std::move(match->positions), QStringLiteral("Actions")});
          }
        }
        if (IsRunnableExecutableFile(base)) {
          CatalogItem out = base;
          static const QRegularExpression ws_re("\\s+");
          const QStringList extra = trimmed.split(ws_re, Qt::SkipEmptyParts);
          if (out.exec_argv.isEmpty() && !out.target.isEmpty()) {
            out.exec_argv = {out.target};
          }
          out.exec_argv.append(extra);
          out.title = base.title + QLatin1Char(' ') + trimmed;
          out.subtitle = QStringLiteral("Run with arguments");
          out.actions = {
              {"run_with_args", "Run with Arguments", "Enter", false}};
          out.supports_tab_chain = false;
          results.append(SearchResult{std::move(out), 900, {},
                                      QStringLiteral("Run Command")});
        }
        std::stable_sort(results.begin(), results.end(),
                         [](const SearchResult& a, const SearchResult& b) {
                           return a.score > b.score;
                         });
      }
    }
    return results;
  }

  if (!trimmed.isEmpty() && IsPathQuery(trimmed)) {
    return BrowsePathQuery(trimmed, 30);
  }

  if (trimmed.isEmpty()) {
    if (!show_recent_on_empty) {
      return results;
    }

    auto find_by_id = [&](const QString& id) -> const CatalogItem* {
      for (const auto& app : applications_) {
        if (app.id == id) return &app;
      }
      for (const auto& f : recent_files_) {
        if (f.id == id) return &f;
      }
      for (const auto& f : catalog_files_) {
        if (f.id == id) return &f;
      }
      for (const auto& bm : bookmarks_) {
        if (bm.id == id) return &bm;
      }
      for (const auto& ql : quicklink_items_) {
        if (ql.id == id) return &ql;
      }
      for (const auto& rc : runner_items_) {
        if (rc.id == id) return &rc;
      }
      for (const auto& cmd : commands_) {
        if (cmd.id == id) return &cmd;
      }
      for (const auto& sc : system_commands_) {
        if (sc.id == id) return &sc;
      }
      return nullptr;
    };

    QSet<QString> added_ids;
    QSet<QString> added_targets;
    for (const QString& rid : recent_ids_) {
      if (const CatalogItem* item = find_by_id(rid)) {
        added_ids.insert(item->id);
        if (!item->target.isEmpty()) {
          added_targets.insert(item->target);
        }
        results.append(SearchResult{*item, 100, {}, "Recent Launches"});
        if (results.size() >= 6) break;
      }
    }
    if (results.size() < 6) {
      for (const auto& rf : recent_files_) {
        if (added_ids.contains(rf.id) ||
            (!rf.target.isEmpty() && added_targets.contains(rf.target))) {
          continue;
        }
        added_ids.insert(rf.id);
        if (!rf.target.isEmpty()) {
          added_targets.insert(rf.target);
        }
        results.append(SearchResult{rf, 60, {}, "Recent Files"});
        if (results.size() >= 8) break;
      }
    }
    if (results.isEmpty()) {
      for (const auto& app : applications_) {
        results.append(SearchResult{app, 50, {}, "Applications"});
        if (results.size() >= 7) break;
      }
    }
    return results;
  }

  QString lower_query = trimmed.toLower();

  if (lower_query == QLatin1StringView("cb") ||
      lower_query == QLatin1StringView("clip") ||
      lower_query == QLatin1StringView("clipboard")) {
    return SearchClipboard(QStringView());
  }
  for (const char* prefix : {"cb ", "clip ", "clipboard "}) {
    const QLatin1StringView pv(prefix);
    if (lower_query.startsWith(pv)) {
      const QStringView tail = QStringView(trimmed).mid(pv.size());
      if (pv == QLatin1StringView("cb ")) {
        return SearchClipboard(tail);
      }
      if (clipboard_history_enabled_ && !clipboard_items_.isEmpty()) {
        QList<SearchResult> cb_res = SearchClipboard(tail);
        if (!cb_res.isEmpty()) {
          return cb_res;
        }
      }
      break;
    }
  }

  if (IsEmojiQuery(trimmed)) {
    QList<SearchResult> emoji_res = SearchEmojiCatalog(trimmed, 12);
    if (!emoji_res.isEmpty()) {
      return emoji_res;
    }
  }

  bool matched_space_quicklink = false;
  const qsizetype space_idx = trimmed.indexOf(u' ');
  if (space_idx > 0) {
    const QString kw = trimmed.left(space_idx).toLower();
    const QString rest = trimmed.mid(space_idx + 1).trimmed();
    if (!rest.isEmpty()) {
      for (const auto& cmd : runner_commands_) {
        if (!cmd.keyword.isEmpty() && cmd.keyword.toLower() == kw) {
          results.append(SearchResult{BuildRunnerRunItem(cmd, rest),
                                      11000,
                                      {},
                                      QStringLiteral("Runner")});
          matched_space_quicklink = true;
          break;
        }
      }
      if (!matched_space_quicklink) {
        for (const auto& link : quicklinks_) {
          if (!link.keyword.isEmpty() && link.keyword.toLower() == kw) {
            results.append(SearchResult{BuildQuicklinkRunItem(link, rest),
                                        11000,
                                        {},
                                        QStringLiteral("Quicklink")});
            matched_space_quicklink = true;
            break;
          }
        }
      }
    }
  }

  std::optional<CalcAnswer> calc = EvaluateCalculator(trimmed);
  bool has_instant_answer = false;
  if (calc.has_value()) {
    has_instant_answer = true;
    CatalogItem ans;
    ans.id = "calc:answer";
    ans.title = calc->value;
    ans.subtitle = calc->subtitle;
    ans.target = calc->copy_text;
    ans.copy_text = calc->copy_text;
    ans.icon_name =
        calc->color_hex.isEmpty() ? "builtin:calc" : "color:" + calc->color_hex;
    ans.kind = ItemKind::kInstantAnswer;
    ans.actions = {
        {"copy_answer", "Copy Answer", "Enter", false},
        {"copy_expr", "Copy Expression", "Ctrl+C", false},
    };
    ans.keywords = trimmed;
    results.append(SearchResult{std::move(ans), 10000, {}, "Instant Answer"});
  } else if (std::optional<TimeDateAnswer> td =
                 EvaluateTimeDate(trimmed, now_epoch)) {
    has_instant_answer = true;
    CatalogItem ans;
    ans.id = QStringLiteral("timedate:answer");
    ans.title = td->title;
    ans.subtitle = td->subtitle;
    ans.target = td->copy_text;
    ans.copy_text = td->copy_text;
    ans.icon_name = QStringLiteral("builtin:clock");
    ans.kind = ItemKind::kInstantAnswer;
    ans.actions = {
        {"copy_answer", "Copy Answer", "Enter", false},
    };
    ans.keywords = trimmed;
    results.append(SearchResult{std::move(ans), 10000, {}, "Instant Answer"});
  }

  std::optional<CatalogItem> schemeless_url_item;
  if (auto url = NormalizeDirectUrl(trimmed)) {
    CatalogItem item;
    item.id = "url:direct";
    item.title = "Open " + *url;
    item.subtitle = "Open URL in default browser";
    item.target = *url;
    item.copy_text = *url;
    item.icon_name = "builtin:url";
    item.kind = ItemKind::kUrl;
    item.actions = {
        {"open_url", "Open URL", "Enter", false},
        {"copy_target", "Copy URL", "Ctrl+C", false},
    };
    const bool explicit_url =
        lower_query.startsWith(QLatin1StringView("https://")) ||
        lower_query.startsWith(QLatin1StringView("http://")) ||
        lower_query.startsWith(QLatin1StringView("www."));
    if (explicit_url) {
      results.append(SearchResult{std::move(item), 9000, {}, "Web"});
    } else {
      schemeless_url_item = std::move(item);
    }
  }

  QList<SearchResult> local_matches;
  QSet<QString> seen_file_paths;
  static const QRegularExpression ws_split_re(QStringLiteral("\\s+"));
  const QStringList query_tokens =
      trimmed.split(ws_split_re, Qt::SkipEmptyParts);

  auto score_pool = [&](const QList<CatalogItem>& pool, int bonus,
                        QString section_override, bool dedup_paths) {
    for (const auto& item : pool) {
      if (dedup_paths && !item.target.isEmpty()) {
        if (seen_file_paths.contains(item.target)) {
          continue;
        }
      }

      std::optional<FuzzyMatch> title_match =
          FuzzyMatchString(trimmed, item.title);
      std::optional<int> base_score;
      QList<int> positions;
      auto update_base = [&](int s) {
        if (!base_score.has_value() || s > *base_score) {
          base_score = s;
        }
      };

      if (title_match.has_value()) {
        base_score = title_match->score;
        positions = std::move(title_match->positions);
      }

      if (!item.keywords.isEmpty()) {
        if (item.keywords.toLower() == lower_query) {
          update_base(260);
        } else if (auto kw = FuzzyMatchString(trimmed, item.keywords)) {
          update_base(kw->score - 15);
        }
      }

      if (!base_score.has_value() && !item.subtitle.isEmpty()) {
        if (auto sub = FuzzyMatchString(trimmed, item.subtitle)) {
          base_score = sub->score - 35;
        }
      }

      // Cross-field multi-word matching: every token must match in at least
      // one of title, keywords, or subtitle.
      if (!base_score.has_value() && query_tokens.size() >= 2) {
        int cross_score = 0;
        bool all_matched = true;
        QList<int> title_positions;

        for (const QString& tok : query_tokens) {
          std::optional<int> best_tok;
          auto update_tok = [&](int s) {
            if (!best_tok.has_value() || s > *best_tok) {
              best_tok = s;
            }
          };
          if (auto tm = FuzzyMatchString(tok, item.title)) {
            update_tok(tm->score);
            for (int p : tm->positions) {
              title_positions.append(p);
            }
          }
          if (!item.keywords.isEmpty()) {
            if (auto km = FuzzyMatchString(tok, item.keywords)) {
              update_tok(km->score - 15);
            }
          }
          if (!item.subtitle.isEmpty()) {
            if (auto sm = FuzzyMatchString(tok, item.subtitle)) {
              update_tok(sm->score - 35);
            }
          }
          if (!best_tok.has_value()) {
            all_matched = false;
            break;
          }
          cross_score += *best_tok;
        }

        if (all_matched) {
          std::sort(title_positions.begin(), title_positions.end());
          title_positions.erase(
              std::unique(title_positions.begin(), title_positions.end()),
              title_positions.end());
          base_score = cross_score - 25;
          positions = std::move(title_positions);
        }
      }

      if (!base_score.has_value()) {
        continue;
      }

      if (dedup_paths && !item.target.isEmpty()) {
        seen_file_paths.insert(item.target);
      }

      int total_score =
          *base_score + bonus + ComputeBoost(item.id, lower_query, now_epoch);
      QString section = section_override.isEmpty() ? SectionForKind(item.kind)
                                                   : section_override;
      local_matches.append(
          SearchResult{item, total_score, std::move(positions), section});
    }
  };

  score_pool(applications_, 0, {}, false);
  score_pool(recent_files_, 18, QStringLiteral("Recent Files"), true);
  score_pool(catalog_files_, 0, QStringLiteral("Files"), true);
  score_pool(bookmarks_, -6, QStringLiteral("Bookmarks"), false);
  score_pool(runner_items_, 10, {}, false);
  score_pool(quicklink_items_, 0, {}, false);
  score_pool(commands_, 0, {}, false);
  score_pool(system_commands_, -4, {}, false);

  std::sort(local_matches.begin(), local_matches.end(),
            [](const SearchResult& a, const SearchResult& b) {
              if (a.score != b.score) {
                return a.score > b.score;
              }
              return a.item.title < b.item.title;
            });

  constexpr qsizetype kMaxLocalResults = 14;
  if (local_matches.size() > kMaxLocalResults) {
    local_matches.resize(kMaxLocalResults);
  }

  if (!local_matches.isEmpty()) {
    qsizetype start_group_idx = 0;
    if (!has_instant_answer && !matched_space_quicklink) {
      local_matches[0].section = QStringLiteral("Top Hit");
      results.append(std::move(local_matches[0]));
      start_group_idx = 1;
    }

    // Group remaining items by section (ordered by each section's best score)
    // so section headers never repeat.
    QList<QString> section_order;
    QHash<QString, QList<SearchResult>> grouped;
    for (qsizetype i = start_group_idx; i < local_matches.size(); ++i) {
      const QString& sec = local_matches[i].section;
      if (!grouped.contains(sec)) {
        section_order.append(sec);
      }
      grouped[sec].append(std::move(local_matches[i]));
    }
    for (const QString& sec : section_order) {
      results.append(grouped[sec]);
    }
  }

  if (schemeless_url_item.has_value()) {
    const int url_score = local_matches.isEmpty() ? 9000 : 400;
    results.append(SearchResult{std::move(*schemeless_url_item), url_score, {},
                                QStringLiteral("Web")});
  }

  const Quicklink* fallback = nullptr;
  for (const auto& link : quicklinks_) {
    if (link.id == fallback_quicklink_id_) {
      fallback = &link;
      break;
    }
  }
  if (!fallback && !quicklinks_.isEmpty()) {
    fallback = &quicklinks_.first();
  }
  if (fallback) {
    QString url = BuildQuicklinkUrl(*fallback, trimmed);
    CatalogItem fb;
    fb.id = "fallback:" + fallback->id;
    fb.title = QString("Search %1 for \"%2\"").arg(fallback->name, trimmed);
    fb.subtitle = url;
    fb.target = url;
    fb.copy_text = url;
    fb.icon_name = fallback->icon_name;
    fb.kind = ItemKind::kWebSearch;
    fb.actions = {
        {"open_url", "Search in Browser", "Enter", false},
        {"copy_target", "Copy Search URL", "Ctrl+C", false},
    };
    results.append(SearchResult{std::move(fb), -1000, {}, "Web Search"});
  }

  return results;
}

QList<SearchResult> SearchEngine::SearchClipboard(QStringView filter) const {
  QList<SearchResult> out;
  if (!clipboard_history_enabled_) {
    CatalogItem item;
    item.id = QStringLiteral("cmd:settings");
    item.title = QStringLiteral("Clipboard history is disabled");
    item.subtitle = QStringLiteral(
        "Press Enter to enable in Settings → General → Clipboard History");
    item.target = QStringLiteral("settings");
    item.icon_name = QStringLiteral("builtin:settings");
    item.kind = ItemKind::kCommand;
    item.actions = {{"launch", "Open Settings", "Enter", false}};
    out.append(SearchResult{
        std::move(item), 1000, {}, QStringLiteral("Clipboard History")});
    return out;
  }

  if (clipboard_items_.isEmpty()) {
    CatalogItem item;
    item.id = QStringLiteral("clip:empty");
    item.title = QStringLiteral("No clipboard history yet");
    item.subtitle =
        QStringLiteral("Copy text in any app while Launchy is running");
    item.icon_name = QStringLiteral("builtin:clipboard");
    item.kind = ItemKind::kClipboard;
    out.append(SearchResult{
        std::move(item), 1000, {}, QStringLiteral("Clipboard History")});
    return out;
  }

  const QString q = filter.trimmed().toString();
  if (q.isEmpty()) {
    out.reserve(clipboard_items_.size());
    for (qsizetype i = 0; i < clipboard_items_.size(); ++i) {
      out.append(SearchResult{clipboard_items_[i],
                              1000 - static_cast<int>(i),
                              {},
                              QStringLiteral("Clipboard History")});
    }
    return out;
  }

  for (qsizetype i = 0; i < clipboard_items_.size(); ++i) {
    const CatalogItem& item = clipboard_items_[i];
    std::optional<int> score;
    QList<int> positions;
    if (auto m = FuzzyMatchString(q, item.title)) {
      score = m->score + 20;
      positions = std::move(m->positions);
    }
    if (auto full_m = FuzzyMatchString(q, item.keywords)) {
      if (!score.has_value() || full_m->score > *score) {
        score = full_m->score;
      }
    }
    if (score.has_value()) {
      // Slightly prefer newer entries on tie.
      out.append(SearchResult{item, *score * 10 - static_cast<int>(i),
                              std::move(positions),
                              QStringLiteral("Clipboard History")});
    }
  }
  std::stable_sort(out.begin(), out.end(),
                   [](const SearchResult& a, const SearchResult& b) {
                     return a.score > b.score;
                   });
  return out;
}

}  // namespace launchy
