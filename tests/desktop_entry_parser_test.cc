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

}  // namespace
}  // namespace launchy
