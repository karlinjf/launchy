#include "core/runner_commands.h"

#include <gtest/gtest.h>

#include <QDir>

namespace launchy {
namespace {

TEST(RunnerCommandsTest, ValidatesKeywordAndProgram) {
  EXPECT_TRUE(IsValidRunnerCommand(
      {"r:1", "Ping", "ping", "/bin/ping", "-c 2 $$"}));
  EXPECT_FALSE(
      IsValidRunnerCommand({"r:1", "Bad", "two words", "/bin/ping", "$$"}));
  EXPECT_FALSE(IsValidRunnerCommand({"r:1", "Bad", "", "/bin/ping", "$$"}));
  EXPECT_FALSE(IsValidRunnerCommand({"r:1", "Bad", "kw", "", "$$"}));
  EXPECT_FALSE(
      IsValidRunnerCommand({"r:1", "Bad", "kw", "/bin/echo\nrm", "$$"}));
  EXPECT_FALSE(
      IsValidRunnerCommand({"r:1", "Bad", "kw", "/bin/echo", "foo\nbar"}));
}

TEST(RunnerCommandsTest, SplitsQuotedAndEscapedArgs) {
  EXPECT_EQ(SplitCommandArgs(u"  -n 5 \"hello world\" 'single arg' "),
            (QStringList{"-n", "5", "hello world", "single arg"}));
  EXPECT_EQ(SplitCommandArgs(u"\"say \\\"hi\\\"\""),
            (QStringList{"say \"hi\""}));
}

TEST(RunnerCommandsTest, ExpandsPlaceholdersAndHomePath) {
  RunnerCommand with_dollars{"r:ping", "ping", "ping", "/bin/ping",
                             "-c 3 $$"};
  EXPECT_TRUE(HasRunnerPlaceholder(with_dollars));
  EXPECT_EQ(BuildRunnerArgv(with_dollars, u"1.1.1.1"),
            (QStringList{"/bin/ping", "-c", "3", "1.1.1.1"}));
  EXPECT_EQ(BuildRunnerArgv(with_dollars, u""),
            (QStringList{"/bin/ping", "-c", "3"}));

  RunnerCommand with_quoted{"r:note", "note", "note", "~/bin/note.sh",
                            "--msg \"$$\""};
  EXPECT_EQ(
      BuildRunnerArgv(with_quoted, u"buy milk"),
      (QStringList{QDir::homePath() + "/bin/note.sh", "--msg", "buy milk"}));

  RunnerCommand with_braces{"r:echo", "echo", "say", "cmd.exe",
                            "/c echo {query}"};
  EXPECT_TRUE(HasRunnerPlaceholder(with_braces));
  EXPECT_EQ(BuildRunnerArgv(with_braces, u"hello world"),
            (QStringList{"cmd.exe", "/c", "echo", "hello", "world"}));

  RunnerCommand no_placeholder{"r:fixed", "fixed", "fx", "/usr/bin/tool",
                               "--flag"};
  EXPECT_FALSE(HasRunnerPlaceholder(no_placeholder));
  EXPECT_EQ(BuildRunnerArgv(no_placeholder, u""),
            (QStringList{"/usr/bin/tool", "--flag"}));
  EXPECT_EQ(BuildRunnerArgv(no_placeholder, u"extra"),
            (QStringList{"/usr/bin/tool", "--flag", "extra"}));
}

TEST(RunnerCommandsTest, ProvidesValidDefaultCommands) {
  const QList<RunnerCommand> defaults = DefaultRunnerCommands();
  ASSERT_FALSE(defaults.isEmpty());
  for (const RunnerCommand& cmd : defaults) {
    EXPECT_TRUE(IsValidRunnerCommand(cmd)) << cmd.keyword.toStdString();
  }
  EXPECT_EQ(defaults[0].keyword, "cmd");
  EXPECT_TRUE(HasRunnerPlaceholder(defaults[0]));
}

}  // namespace
}  // namespace launchy
