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

}  // namespace
}  // namespace launchy
