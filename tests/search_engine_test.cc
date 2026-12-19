#include "core/search_engine.h"

#include <gtest/gtest.h>

#include <QSet>

namespace launchy {
namespace {

CatalogItem MakeApp(QString id, QString title) {
  CatalogItem item;
  item.id = std::move(id);
  item.title = std::move(title);
  item.subtitle = QStringLiteral("Application");
  item.kind = ItemKind::kApplication;
  item.exec_argv = {QStringLiteral("/bin/true")};
  item.supports_tab_chain = true;
  return item;
}

TEST(SearchEngineTest, MuscleMemoryAndDemotionInfluenceRanking) {
  SearchEngine engine;
  engine.SetApplications({
      MakeApp("app:files", "Files"),
      MakeApp("app:firefox", "Firefox"),
  });

  engine.RecordLaunch(u"fi", MakeApp("app:files", "Files"), 1000);
  auto res = engine.Search(u"fi", std::nullopt, false, 1005);
  ASSERT_FALSE(res.isEmpty());
  EXPECT_EQ(res[0].item.id, "app:files");
  EXPECT_EQ(res[0].section, "Top Hit");

  engine.RecordDemotion("app:files");
  engine.RecordDemotion("app:files");
  engine.RecordDemotion("app:files");
  auto after_demote = engine.Search(u"fi", std::nullopt, false, 1010);
  ASSERT_FALSE(after_demote.isEmpty());
  EXPECT_EQ(after_demote[0].item.id, "app:firefox");
}

TEST(SearchEngineTest, InstantAnswerAndFallbackWebSearchWork) {
  SearchEngine engine;
  auto res = engine.Search(u"12 * 12", std::nullopt, false, 1000);
  ASSERT_GE(res.size(), 2);
  EXPECT_EQ(res[0].item.kind, ItemKind::kInstantAnswer);
  EXPECT_EQ(res[0].item.title, "144");
  EXPECT_EQ(res.last().item.kind, ItemKind::kWebSearch);
}

TEST(SearchEngineTest, TabChainedQuicklinkBuildsUrl) {
  SearchEngine engine;
  CatalogItem google_ql;
  google_ql.id = QStringLiteral("quicklink:google");
  google_ql.title = QStringLiteral("Google Search");
  google_ql.kind = ItemKind::kQuicklink;
  google_ql.target = QStringLiteral("https://www.google.com/search?q={query}");

  auto res = engine.Search(u"wayland portal", google_ql, false, 1000);
  ASSERT_EQ(res.size(), 1);
  EXPECT_EQ(res[0].item.kind, ItemKind::kWebSearch);
  EXPECT_EQ(res[0].item.target,
            "https://www.google.com/search?q=wayland+portal");
}

TEST(SearchEngineTest, ThemeCommandsAreSearchable) {
  SearchEngine engine;

  auto dark_res = engine.Search(u"dark", std::nullopt, false, 1000);
  ASSERT_FALSE(dark_res.isEmpty());
  bool found_dark = false;
  for (const auto& r : dark_res) {
    if (r.item.id == "cmd:theme_dark" || r.item.id == "cmd:theme_toggle") {
      found_dark = true;
      break;
    }
  }
  EXPECT_TRUE(found_dark);

  auto light_res = engine.Search(u"light", std::nullopt, false, 1000);
  bool found_light = false;
  for (const auto& r : light_res) {
    if (r.item.id == "cmd:theme_light") {
      found_light = true;
      break;
    }
  }
  EXPECT_TRUE(found_light);

  auto toggle_res = engine.Search(u"toggle dark", std::nullopt, false, 1000);
  ASSERT_FALSE(toggle_res.isEmpty());
  EXPECT_EQ(toggle_res[0].item.id, "cmd:theme_toggle");
}

TEST(SearchEngineTest,
     SectionsAreGroupedWithoutRepeatingAndSystemCommandsConfirm) {
  SearchEngine engine;
  engine.SetApplications({
      MakeApp("app:sysmon", "System Monitor"),
      MakeApp("app:settings", "System Settings"),
  });

  CatalogItem bm;
  bm.id = "bookmark:https://example.com";
  bm.title = "Example Site";
  bm.target = "https://example.com";
  bm.kind = ItemKind::kBookmark;
  engine.SetBookmarks({bm});

  auto res = engine.Search(u"re", std::nullopt, false, 1000);
  ASSERT_FALSE(res.isEmpty());

  // Verify section headers appear contiguously (never interleaved).
  QString prev_sec;
  QSet<QString> finished_sections;
  for (const auto& r : res) {
    if (r.section != prev_sec) {
      EXPECT_FALSE(finished_sections.contains(r.section));
      if (!prev_sec.isEmpty()) finished_sections.insert(prev_sec);
      prev_sec = r.section;
    }
  }

  auto reboot_res = engine.Search(u"reboot", std::nullopt, false, 1000);
  ASSERT_FALSE(reboot_res.isEmpty());
  EXPECT_EQ(reboot_res[0].item.kind, ItemKind::kSystemCommand);
  EXPECT_TRUE(reboot_res[0].item.requires_confirmation);
}

TEST(SearchEngineTest, SpaceTriggeredQuicklinksAndAiMode) {
  SearchEngine engine;

  auto google_res = engine.Search(u"g hello world", std::nullopt, false, 1000);
  ASSERT_FALSE(google_res.isEmpty());
  EXPECT_EQ(google_res[0].section, "Quicklink");
  EXPECT_EQ(google_res[0].item.kind, ItemKind::kWebSearch);
  EXPECT_EQ(google_res[0].item.target,
            "https://www.google.com/search?q=hello+world");

  auto ai_res = engine.Search(u"ai explain epoll", std::nullopt, false, 1000);
  ASSERT_FALSE(ai_res.isEmpty());
  EXPECT_EQ(ai_res[0].section, "Quicklink");
  EXPECT_EQ(ai_res[0].item.kind, ItemKind::kWebSearch);
  EXPECT_EQ(ai_res[0].item.target,
            "https://www.google.com/search?udm=50&q=explain+epoll");
  ASSERT_FALSE(ai_res[0].item.actions.isEmpty());
  EXPECT_EQ(ai_res[0].item.actions[0].id, "open_url");

  auto maps_res = engine.Search(u"maps coffee shop", std::nullopt, false, 1000);
  ASSERT_FALSE(maps_res.isEmpty());
  EXPECT_EQ(maps_res[0].section, "Quicklink");
  EXPECT_EQ(maps_res[0].item.target,
            "https://www.google.com/maps/search/coffee%20shop");

  CatalogItem ai_ql;
  ai_ql.id = QStringLiteral("quicklink:ai_mode");
  ai_ql.title = QStringLiteral("Google AI Mode");
  ai_ql.kind = ItemKind::kQuicklink;
  ai_ql.target =
      QStringLiteral("https://www.google.com/search?udm=50&q={query}");

  auto chained_ai = engine.Search(u"summarize diff", ai_ql, false, 1000);
  ASSERT_EQ(chained_ai.size(), 1);
  EXPECT_EQ(chained_ai[0].item.target,
            "https://www.google.com/search?udm=50&q=summarize+diff");
  EXPECT_EQ(chained_ai[0].item.actions[0].id, "open_url");

  // Custom user-added quicklink without {query} still falls back to
  // open_and_copy.
  CatalogItem custom_ql;
  custom_ql.id = QStringLiteral("quicklink:custom");
  custom_ql.title = QStringLiteral("Custom App");
  custom_ql.kind = ItemKind::kQuicklink;
  custom_ql.target = QStringLiteral("https://example.com/chat");

  auto chained_empty = engine.Search(u"", custom_ql, false, 1000);
  ASSERT_EQ(chained_empty.size(), 1);
  EXPECT_EQ(chained_empty[0].item.title, "Open Custom App");
  EXPECT_EQ(chained_empty[0].item.actions[0].id, "open_url");

  auto chained_prompt = engine.Search(u"hello", custom_ql, false, 1000);
  ASSERT_EQ(chained_prompt.size(), 1);
  EXPECT_EQ(chained_prompt[0].item.title, "Open Custom App & copy prompt");
  EXPECT_EQ(chained_prompt[0].item.copy_text, "hello");
  EXPECT_EQ(chained_prompt[0].item.actions[0].id, "open_and_copy");
}

TEST(SearchEngineTest, EmptyQueryDeduplicatesRecentFilesAgainstRecentLaunches) {
  SearchEngine engine;
  CatalogItem catalog_file;
  catalog_file.id = QStringLiteral("file:/tmp/notes.txt");
  catalog_file.title = QStringLiteral("notes.txt");
  catalog_file.target = QStringLiteral("/tmp/notes.txt");
  catalog_file.kind = ItemKind::kFile;

  CatalogItem recent_file = catalog_file;
  recent_file.id = QStringLiteral("recent:/tmp/notes.txt");

  CatalogItem other_recent = catalog_file;
  other_recent.id = QStringLiteral("recent:/tmp/other.txt");
  other_recent.title = QStringLiteral("other.txt");
  other_recent.target = QStringLiteral("/tmp/other.txt");

  engine.SetCatalogFiles({catalog_file});
  engine.SetRecentFiles({recent_file, other_recent});
  engine.SetRecentIds({catalog_file.id});

  auto res = engine.Search(u"", std::nullopt, true, 1000);
  ASSERT_EQ(res.size(), 2);
  EXPECT_EQ(res[0].item.target, "/tmp/notes.txt");
  EXPECT_EQ(res[0].section, "Recent Launches");
  EXPECT_EQ(res[1].item.target, "/tmp/other.txt");
  EXPECT_EQ(res[1].section, "Recent Files");
}

TEST(SearchEngineTest, ClipboardEmojiAndTimeDateSearchWork) {
  SearchEngine engine;

  CatalogItem clip;
  clip.id = QStringLiteral("clip:1");
  clip.title = QStringLiteral("cmake --build build");
  clip.subtitle = QStringLiteral("Just now · 19 chars");
  clip.keywords = QStringLiteral("cmake --build build");
  clip.target = QStringLiteral("cmake --build build");
  clip.copy_text = QStringLiteral("cmake --build build");
  clip.kind = ItemKind::kClipboard;
  engine.SetClipboardItems({clip});

  auto cb_res = engine.Search(u"cb cmake", std::nullopt, false, 1000);
  ASSERT_EQ(cb_res.size(), 1);
  EXPECT_EQ(cb_res[0].item.kind, ItemKind::kClipboard);
  EXPECT_EQ(cb_res[0].item.copy_text, "cmake --build build");

  auto emoji_res = engine.Search(u":fire", std::nullopt, false, 1000);
  ASSERT_FALSE(emoji_res.isEmpty());
  EXPECT_EQ(emoji_res[0].item.kind, ItemKind::kEmoji);
  EXPECT_EQ(emoji_res[0].item.copy_text, "🔥");

  auto time_res =
      engine.Search(u"time in tokyo", std::nullopt, false, 1796410800LL);
  ASSERT_FALSE(time_res.isEmpty());
  EXPECT_EQ(time_res[0].item.kind, ItemKind::kInstantAnswer);
  EXPECT_EQ(time_res[0].item.icon_name, "builtin:clock");
}

TEST(SearchEngineTest, MultiWordOutOfOrderCrossFieldAndTypoSearch) {
  SearchEngine engine;
  CatalogItem chrome = MakeApp("app:chrome", "Google Chrome");
  chrome.keywords = QStringLiteral("web browser internet");
  CatalogItem sysmon = MakeApp("app:sysmon", "System Monitor");
  CatalogItem firefox = MakeApp("app:firefox", "Firefox");
  engine.SetApplications({chrome, sysmon, firefox});

  auto typo_res = engine.Search(u"friefox", std::nullopt, false, 1000);
  ASSERT_FALSE(typo_res.isEmpty());
  EXPECT_EQ(typo_res[0].item.id, "app:firefox");

  auto reversed_res = engine.Search(u"monitor sys", std::nullopt, false, 1000);
  ASSERT_FALSE(reversed_res.isEmpty());
  EXPECT_EQ(reversed_res[0].item.id, "app:sysmon");

  auto cross_res = engine.Search(u"chrome browser", std::nullopt, false, 1000);
  ASSERT_FALSE(cross_res.isEmpty());
  EXPECT_EQ(cross_res[0].item.id, "app:chrome");
}

TEST(SearchEngineTest, ClipboardDisabledEmptyTabChainingAndDirectUrls) {
  SearchEngine engine;

  engine.SetClipboardHistoryEnabled(false);
  auto disabled_res = engine.Search(u"cb", std::nullopt, false, 1000);
  ASSERT_EQ(disabled_res.size(), 1);
  EXPECT_EQ(disabled_res[0].item.id, "cmd:settings");

  engine.SetClipboardHistoryEnabled(true);
  auto empty_res = engine.Search(u"cb", std::nullopt, false, 1000);
  ASSERT_EQ(empty_res.size(), 1);
  EXPECT_EQ(empty_res[0].item.id, "clip:empty");

  CatalogItem c1;
  c1.id = QStringLiteral("clip:1");
  c1.title = QStringLiteral("alpha beta");
  c1.keywords = QStringLiteral("alpha beta");
  c1.target = QStringLiteral("alpha beta");
  c1.copy_text = QStringLiteral("alpha beta");
  c1.kind = ItemKind::kClipboard;
  CatalogItem c2 = c1;
  c2.id = QStringLiteral("clip:2");
  c2.title = QStringLiteral("gamma delta");
  c2.keywords = QStringLiteral("gamma delta");
  c2.target = QStringLiteral("gamma delta");
  c2.copy_text = QStringLiteral("gamma delta");
  engine.SetClipboardItems({c1, c2});

  CatalogItem cb_cmd;
  cb_cmd.id = QStringLiteral("cmd:clipboard");
  cb_cmd.title = QStringLiteral("Clipboard History");
  cb_cmd.kind = ItemKind::kCommand;
  auto chained_cb = engine.Search(u"gamma", cb_cmd, false, 1000);
  ASSERT_EQ(chained_cb.size(), 1);
  EXPECT_EQ(chained_cb[0].item.id, "clip:2");

  CatalogItem app = MakeApp("app:term", "Terminal");
  auto chained_app = engine.Search(u"-e htop", app, false, 1000);
  ASSERT_EQ(chained_app.size(), 1);
  EXPECT_EQ(chained_app[0].item.exec_argv,
            (QStringList{"/bin/true", "-e", "htop"}));

  auto url_res = engine.Search(u"example.com/docs", std::nullopt, false, 1000);
  ASSERT_FALSE(url_res.isEmpty());
  EXPECT_EQ(url_res[0].item.kind, ItemKind::kUrl);
  EXPECT_EQ(url_res[0].item.target, "https://example.com/docs");
}

TEST(SearchEngineTest,
     PreservesNegativeScoreMatchesAndRanksLocalAboveSchemelessUrl) {
  SearchEngine engine;
  engine.SetQuicklinks({});
  CatalogItem long_app = MakeApp("app:long", "App");
  long_app.subtitle =
      QString(120, u'x') + QStringLiteral("z") + QString(5, u'y') +
      QStringLiteral("q");
  engine.SetApplications({long_app});

  auto late_res = engine.Search(u"zq", std::nullopt, false, 1000);
  ASSERT_FALSE(late_res.isEmpty());
  EXPECT_EQ(late_res[0].item.id, "app:long");
  EXPECT_LT(late_res[0].score, 0);

  // Local app matching a schemeless domain-like query beats schemeless URL,
  // while explicit https:// stays first.
  engine.SetApplications({MakeApp("app:readme", "readme.io")});
  auto schemeless = engine.Search(u"readme.io", std::nullopt, false, 1000);
  ASSERT_GE(schemeless.size(), 2);
  EXPECT_EQ(schemeless[0].item.id, "app:readme");
  bool found_url = false;
  for (const auto& r : schemeless) {
    if (r.item.kind == ItemKind::kUrl) {
      found_url = true;
      EXPECT_LT(r.score, schemeless[0].score);
    }
  }
  EXPECT_TRUE(found_url);

  auto explicit_url =
      engine.Search(u"https://readme.io", std::nullopt, false, 1000);
  ASSERT_FALSE(explicit_url.isEmpty());
  EXPECT_EQ(explicit_url[0].item.kind, ItemKind::kUrl);
}

TEST(SearchEngineTest,
     ValidatesQuicklinksFallsThroughClipPrefixAndNormalizesPathIds) {
  SearchEngine engine;
  engine.SetQuicklinks({
      {"ql:bad", "Bad", "bad", "javascript:alert(1)", "builtin:web"},
      {"ql:good", "Good", "good", "https://example.com/?q={query}",
       "builtin:web"},
  });
  auto bad_ql = engine.Search(u"bad test", std::nullopt, false, 1000);
  ASSERT_FALSE(bad_ql.isEmpty());
  EXPECT_NE(bad_ql[0].item.id, "ql:bad:run");

  // "clip " / "clipboard " falls through to normal search if 0 clipboard items
  // match, while "clip" alone lists clipboard history.
  CatalogItem clip;
  clip.id = QStringLiteral("clip:1");
  clip.title = QStringLiteral("cmake --build");
  clip.keywords = QStringLiteral("cmake --build");
  clip.target = QStringLiteral("cmake --build");
  clip.copy_text = QStringLiteral("cmake --build");
  clip.kind = ItemKind::kClipboard;
  engine.SetClipboardItems({clip});
  engine.SetApplications({MakeApp("app:clipart", "Clip Art Studio")});

  auto clip_empty_tail = engine.Search(u"clip", std::nullopt, false, 1000);
  ASSERT_EQ(clip_empty_tail.size(), 1);
  EXPECT_EQ(clip_empty_tail[0].item.kind, ItemKind::kClipboard);

  auto clip_fallthrough = engine.Search(u"clip art", std::nullopt, false, 1000);
  ASSERT_FALSE(clip_fallthrough.isEmpty());
  EXPECT_EQ(clip_fallthrough[0].item.id, "app:clipart");

  // path:... IDs normalize to file:... for boost and recent matching.
  CatalogItem cat_file;
  cat_file.id = QStringLiteral("file:/tmp/report.pdf");
  cat_file.title = QStringLiteral("report.pdf");
  cat_file.target = QStringLiteral("/tmp/report.pdf");
  cat_file.kind = ItemKind::kFile;

  CatalogItem other_file;
  other_file.id = QStringLiteral("file:/tmp/report_old.pdf");
  other_file.title = QStringLiteral("report_old.pdf");
  other_file.target = QStringLiteral("/tmp/report_old.pdf");
  other_file.kind = ItemKind::kFile;

  engine.SetCatalogFiles({other_file, cat_file});

  CatalogItem path_launched = cat_file;
  path_launched.id = QStringLiteral("path:/tmp/report.pdf");
  engine.RecordLaunch(u"rep", path_launched, 1000);

  auto boosted = engine.Search(u"rep", std::nullopt, false, 1005);
  ASSERT_FALSE(boosted.isEmpty());
  EXPECT_EQ(boosted[0].item.id, "file:/tmp/report.pdf");
}

TEST(SearchEngineTest, TabChainingListsAndFiltersActionsForFilesAndApps) {
  SearchEngine engine;

  CatalogItem exe_file;
  exe_file.id = QStringLiteral("file:c:/tools/app.exe");
  exe_file.title = QStringLiteral("app.exe");
  exe_file.subtitle = QStringLiteral("C:\\Tools\\app.exe");
  exe_file.target = QStringLiteral("C:/Tools/app.exe");
  exe_file.kind = ItemKind::kFile;
  exe_file.supports_tab_chain = true;
  exe_file.actions = {
      {"open_file", "Open File", "Enter", false},
      {"reveal_file", "Open Containing Folder", "Ctrl+Enter", false},
      {"copy_path", "Copy Path", "Ctrl+C", false},
  };

  auto file_actions = engine.Search(u"", exe_file, false, 1000);
  ASSERT_EQ(file_actions.size(), 3);
  EXPECT_EQ(file_actions[0].item.title, "Open Containing Folder");
  EXPECT_EQ(file_actions[0].item.actions[0].id, "reveal_file");
  EXPECT_EQ(file_actions[1].item.title, "Copy Path");
  EXPECT_EQ(file_actions[2].item.title, "Open File");

  auto folder_filter = engine.Search(u"folder", exe_file, false, 1000);
  ASSERT_FALSE(folder_filter.isEmpty());
  EXPECT_EQ(folder_filter[0].item.title, "Open Containing Folder");
  EXPECT_EQ(folder_filter[0].item.actions[0].id, "reveal_file");

  auto exe_args = engine.Search(u"--version", exe_file, false, 1000);
  ASSERT_EQ(exe_args.size(), 1);
  EXPECT_EQ(exe_args[0].item.subtitle, "Run with arguments");
  EXPECT_EQ(exe_args[0].item.actions[0].id, "run_with_args");
  EXPECT_EQ(exe_args[0].item.exec_argv,
            (QStringList{"C:/Tools/app.exe", "--version"}));

  CatalogItem app = MakeApp("app:term", "Terminal");
  app.actions = {
      {"launch", "Open", "Enter", false},
      {"reveal_desktop", "Open Containing Folder", "Ctrl+Enter", false},
      {"copy_target", "Copy Path", "Ctrl+C", false},
  };

  auto app_actions = engine.Search(u"", app, false, 1000);
  ASSERT_EQ(app_actions.size(), 3);
  EXPECT_EQ(app_actions[0].item.title, "Open Containing Folder");
  EXPECT_EQ(app_actions[0].item.actions[0].id, "reveal_desktop");

  auto app_folder = engine.Search(u"open", app, false, 1000);
  ASSERT_GE(app_folder.size(), 2);
  EXPECT_EQ(app_folder[0].item.title, "Open");

  auto app_containing = engine.Search(u"folder", app, false, 1000);
  ASSERT_FALSE(app_containing.isEmpty());
  EXPECT_EQ(app_containing[0].item.title, "Open Containing Folder");

  auto app_args = engine.Search(u"-e htop", app, false, 1000);
  ASSERT_EQ(app_args.size(), 1);
  EXPECT_EQ(app_args[0].item.exec_argv,
            (QStringList{"/bin/true", "-e", "htop"}));

  // Linux .desktop apps keep "Reveal .desktop File" behind real app actions
  // like New Window on empty Tab chaining.
  CatalogItem linux_app = MakeApp("app:chrome", "Google Chrome");
  linux_app.actions = {
      {"launch", "Launch Application", "Enter", false},
      {"new_window", "New Window", "Ctrl+Enter", false},
      {"reveal_desktop", "Reveal .desktop File", "", false},
      {"copy_path", "Copy .desktop Path", "Ctrl+C", false},
  };
  auto linux_chained = engine.Search(u"", linux_app, false, 1000);
  ASSERT_EQ(linux_chained.size(), 4);
  EXPECT_EQ(linux_chained[0].item.title, "New Window");
  EXPECT_EQ(linux_chained[1].item.title, "Reveal .desktop File");
  EXPECT_EQ(linux_chained[2].item.title, "Copy .desktop Path");
  EXPECT_EQ(linux_chained[3].item.title, "Launch Application");

  // Windows .lnk shortcuts rank "Open Containing Folder" first and "Open
  // Shortcut Folder" second, and allow filtering to Shortcut Folder.
  CatalogItem win_lnk = MakeApp("app:c:/start/cmd.lnk", "Command Prompt");
  win_lnk.actions = {
      {"launch", "Open", "Enter", false},
      {"run_as_admin", "Run as Administrator", "Ctrl+Shift+Enter", false},
      {"reveal_desktop", "Open Containing Folder", "Ctrl+Enter", false},
      {"reveal_shortcut", "Open Shortcut Folder", "", false},
      {"copy_target", "Copy Path", "Ctrl+C", false},
  };
  auto win_chained = engine.Search(u"", win_lnk, false, 1000);
  ASSERT_EQ(win_chained.size(), 5);
  EXPECT_EQ(win_chained[0].item.title, "Open Containing Folder");
  EXPECT_EQ(win_chained[0].item.actions[0].id, "reveal_desktop");
  EXPECT_EQ(win_chained[1].item.title, "Open Shortcut Folder");
  EXPECT_EQ(win_chained[1].item.actions[0].id, "reveal_shortcut");

  auto shortcut_filter = engine.Search(u"short", win_lnk, false, 1000);
  ASSERT_FALSE(shortcut_filter.isEmpty());
  EXPECT_EQ(shortcut_filter[0].item.title, "Open Shortcut Folder");
  EXPECT_EQ(shortcut_filter[0].item.actions[0].id, "reveal_shortcut");
}

TEST(SearchEngineTest, RunnerCommandsSupportSpaceArgsAndTabChaining) {
  SearchEngine engine;
  engine.SetRunnerCommands({
      {"runner:ping", "ping", "ping", "/bin/ping", "-c 2 $$"},
      {"runner:status", "status", "status", "/usr/bin/uptime", "-p"},
  });

  auto direct = engine.Search(u"ping 8.8.8.8", std::nullopt, false, 1000);
  ASSERT_FALSE(direct.isEmpty());
  EXPECT_EQ(direct[0].item.kind, ItemKind::kRunner);
  EXPECT_EQ(direct[0].section, "Runner");
  EXPECT_EQ(direct[0].item.exec_argv,
            (QStringList{"/bin/ping", "-c", "2", "8.8.8.8"}));

  auto kw_match = engine.Search(u"ping", std::nullopt, false, 1000);
  ASSERT_FALSE(kw_match.isEmpty());
  EXPECT_EQ(kw_match[0].item.kind, ItemKind::kRunner);
  EXPECT_EQ(kw_match[0].item.actions[0].id, "chain");

  auto chained = engine.Search(u"1.1.1.1", kw_match[0].item, false, 1000);
  ASSERT_EQ(chained.size(), 1);
  EXPECT_EQ(chained[0].item.exec_argv,
            (QStringList{"/bin/ping", "-c", "2", "1.1.1.1"}));

  auto no_arg_match = engine.Search(u"status", std::nullopt, false, 1000);
  ASSERT_FALSE(no_arg_match.isEmpty());
  EXPECT_EQ(no_arg_match[0].item.kind, ItemKind::kRunner);
  EXPECT_EQ(no_arg_match[0].item.actions[0].id, "launch");
  EXPECT_EQ(no_arg_match[0].item.exec_argv,
            (QStringList{"/usr/bin/uptime", "-p"}));
}

}  // namespace
}  // namespace launchy
