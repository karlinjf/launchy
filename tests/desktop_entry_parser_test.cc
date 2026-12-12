#include "platform/linux/desktop_entry_parser.h"

#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>

namespace launchy {
namespace {

TEST(DesktopEntryParserTest, ParsesValidAppAndStripsFieldCodes) {
  const QString content = QStringLiteral(R"(
[Desktop Entry]
Type=Application
Name=Firefox Web Browser
Comment=Browse the World Wide Web
Exec=/usr/bin/firefox --new-tab %u
Icon=firefox
Terminal=false

[Desktop Action new-window]
Name=Open a New Window
Exec=/usr/bin/firefox --new-window
)");

  auto item = ParseDesktopEntryContent(
      content, u"/usr/share/applications/firefox.desktop", u"firefox.desktop",
      u"ubuntu:GNOME", [](QStringView) { return true; });
  ASSERT_TRUE(item.has_value());
  EXPECT_EQ(item->id, "app:firefox.desktop");
  EXPECT_EQ(item->title, "Firefox Web Browser");
  EXPECT_EQ(item->subtitle, "Browse the World Wide Web");
  EXPECT_EQ(item->icon_name, "firefox");
  EXPECT_EQ(item->exec_argv, (QStringList{"/usr/bin/firefox", "--new-tab"}));

  bool found_new_window = false;
  for (const ItemAction& act : item->actions) {
    if (act.id == "new_window") {
      found_new_window = true;
      EXPECT_EQ(act.shortcut_hint, "Ctrl+Enter");
      EXPECT_EQ(act.exec_argv,
                (QStringList{"/usr/bin/firefox", "--new-window"}));
    } else if (act.id == "reveal_desktop") {
      EXPECT_TRUE(act.shortcut_hint.isEmpty());
    }
  }
  EXPECT_TRUE(found_new_window);
}

TEST(DesktopEntryParserTest, RespectsNoDisplayAndOnlyShowInAndTryExec) {
  const QString hidden = QStringLiteral(R"(
[Desktop Entry]
Type=Application
Name=Hidden App
Exec=hidden
NoDisplay=true
)");
  EXPECT_FALSE(ParseDesktopEntryContent(hidden, u"/tmp/h.desktop", u"h.desktop",
                                        u"GNOME", nullptr)
                   .has_value());

  const QString kde_only = QStringLiteral(R"(
[Desktop Entry]
Type=Application
Name=KDE Only
Exec=kdeapp
OnlyShowIn=KDE;
)");
  EXPECT_FALSE(ParseDesktopEntryContent(kde_only, u"/tmp/k.desktop",
                                        u"k.desktop", u"ubuntu:GNOME", nullptr)
                   .has_value());
  EXPECT_TRUE(ParseDesktopEntryContent(kde_only, u"/tmp/k.desktop",
                                       u"k.desktop", u"KDE", nullptr)
                  .has_value());

  const QString missing_tryexec = QStringLiteral(R"(
[Desktop Entry]
Type=Application
Name=Missing
Exec=foo
TryExec=/nonexistent/bin
)");
  EXPECT_FALSE(ParseDesktopEntryContent(missing_tryexec, u"/tmp/m.desktop",
                                        u"m.desktop", u"GNOME",
                                        [](QStringView) { return false; })
                   .has_value());
}

TEST(DesktopEntryParserTest, UnquotesExecWithSpacesAndEscapes) {
  const QString content = QStringLiteral(R"(
[Desktop Entry]
Type=Application
Name=Quoted App
Exec="/opt/My App/run" --flag="hello world" %F
)");
  auto item = ParseDesktopEntryContent(content, u"/tmp/q.desktop", u"q.desktop",
                                       u"GNOME", nullptr);
  ASSERT_TRUE(item.has_value());
  EXPECT_EQ(item->exec_argv,
            (QStringList{"/opt/My App/run", "--flag=hello world"}));
}

TEST(DesktopEntryParserTest, RespectsHiddenAndNotShowInAndType) {
  const QString hidden = QStringLiteral(R"(
[Desktop Entry]
Type=Application
Name=Hidden App
Exec=foo
Hidden=true
)");
  EXPECT_FALSE(ParseDesktopEntryContent(hidden, u"/tmp/h.desktop", u"h.desktop",
                                        u"GNOME", nullptr)
                   .has_value());

  const QString not_gnome = QStringLiteral(R"(
[Desktop Entry]
Type=Application
Name=Not Gnome
Exec=foo
NotShowIn=GNOME;
)");
  EXPECT_FALSE(ParseDesktopEntryContent(not_gnome, u"/tmp/n.desktop",
                                        u"n.desktop", u"ubuntu:GNOME", nullptr)
                   .has_value());

  const QString link_type = QStringLiteral(R"(
[Desktop Entry]
Type=Link
Name=Docs
URL=https://example.com
)");
  EXPECT_FALSE(ParseDesktopEntryContent(link_type, u"/tmp/l.desktop",
                                        u"l.desktop", u"GNOME", nullptr)
                   .has_value());
}

TEST(DesktopEntryParserTest, HandlesSingleQuotedExecAndCompositeFieldCodes) {
  const QString content = QStringLiteral(R"(
[Desktop Entry]
Type=Application
Name=Single Quoted App
Exec='/opt/My App/run' --flag='hello world' --file=%f --uri=%U --pct=100%% --keep
)");
  auto item = ParseDesktopEntryContent(content, u"/tmp/sq.desktop",
                                       u"sq.desktop", u"GNOME", nullptr);
  ASSERT_TRUE(item.has_value());
  EXPECT_EQ(item->exec_argv, (QStringList{"/opt/My App/run",
                                          "--flag=hello world", "--pct=100%",
                                          "--keep"}));
}

TEST(DesktopEntryParserTest, RejectsOversizedDesktopEntryFile) {
  QTemporaryDir tmp;
  ASSERT_TRUE(tmp.isValid());

  const QString valid_path = tmp.path() + "/valid.desktop";
  {
    QFile f(valid_path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("[Desktop Entry]\nType=Application\nName=Small\nExec=/bin/true\n");
  }
  EXPECT_TRUE(
      ParseDesktopEntryFile(valid_path, u"valid.desktop", u"GNOME", nullptr)
          .has_value());

  const QString big_path = tmp.path() + "/oversized.desktop";
  {
    QFile f(big_path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("[Desktop Entry]\nType=Application\nName=Big\nExec=/bin/true\n");
    f.write(QByteArray(260 * 1024, 'a'));
  }
  EXPECT_FALSE(
      ParseDesktopEntryFile(big_path, u"oversized.desktop", u"GNOME", nullptr)
          .has_value());
}

TEST(DesktopEntryParserTest,
     ParsesDesktopActionsNewWindowChromeFallbackAndDesktopFilters) {
  const QString chrome = QStringLiteral(R"(
[Desktop Entry]
Type=Application
Name=Google Chrome
Exec=/usr/bin/google-chrome-stable %U
Actions=new-window;new-private-window;kde-only;

[Desktop Action new-window]
Name=New Window
Exec=/usr/bin/google-chrome-stable

[Desktop Action new-private-window]
Name=New Incognito Window
Exec=/usr/bin/google-chrome-stable --incognito

[Desktop Action kde-only]
Name=KDE Action
Exec=/usr/bin/google-chrome-stable --kde
OnlyShowIn=KDE;
)");

  auto chrome_item = ParseDesktopEntryContent(
      chrome, u"/usr/share/applications/google-chrome.desktop",
      u"google-chrome.desktop", u"ubuntu:GNOME", nullptr);
  ASSERT_TRUE(chrome_item.has_value());
  ASSERT_EQ(chrome_item->actions.size(), 5);
  EXPECT_EQ(chrome_item->actions[0].id, "launch");
  EXPECT_EQ(chrome_item->actions[1].id, "new_window");
  EXPECT_EQ(chrome_item->actions[1].shortcut_hint, "Ctrl+Enter");
  EXPECT_EQ(chrome_item->actions[1].exec_argv,
            (QStringList{"/usr/bin/google-chrome-stable", "--new-window"}));
  EXPECT_EQ(chrome_item->actions[2].id, "desktop_action:new-private-window");
  EXPECT_EQ(chrome_item->actions[2].exec_argv,
            (QStringList{"/usr/bin/google-chrome-stable", "--incognito"}));
  EXPECT_EQ(chrome_item->actions[3].id, "reveal_desktop");
  EXPECT_TRUE(chrome_item->actions[3].shortcut_hint.isEmpty());

  const QString vscode = QStringLiteral(R"(
[Desktop Entry]
Type=Application
Name=Visual Studio Code
Exec=/usr/share/code/code %F
Actions=new-empty-window;

[Desktop Action new-empty-window]
Name=New Empty Window
Exec=/usr/share/code/code --new-window %F
)");
  auto code_item =
      ParseDesktopEntryContent(vscode, u"/usr/share/applications/code.desktop",
                               u"code.desktop", u"GNOME", nullptr);
  ASSERT_TRUE(code_item.has_value());
  EXPECT_EQ(code_item->actions[1].id, "new_window");
  EXPECT_EQ(code_item->actions[1].exec_argv,
            (QStringList{"/usr/share/code/code", "--new-window"}));

  const QString simple = QStringLiteral(R"(
[Desktop Entry]
Type=Application
Name=Simple Tool
Exec=/usr/bin/simple
)");
  auto simple_item = ParseDesktopEntryContent(
      simple, u"/tmp/simple.desktop", u"simple.desktop", u"GNOME", nullptr);
  ASSERT_TRUE(simple_item.has_value());
  ASSERT_EQ(simple_item->actions.size(), 3);
  EXPECT_EQ(simple_item->actions[1].id, "reveal_desktop");
  EXPECT_EQ(simple_item->actions[1].shortcut_hint, "Ctrl+Enter");
}

}  // namespace
}  // namespace launchy
