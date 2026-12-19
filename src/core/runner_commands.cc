#include "core/runner_commands.h"

#include <QDir>
#include <QStandardPaths>

namespace launchy {
namespace {

struct ParsedArgToken {
  QString text;
  bool quoted = false;
};

QString ExpandProgramPath(const QString& raw) {
  const QString p = raw.trimmed();
  if (p == u"~") return QDir::homePath();
  if (p.startsWith(QLatin1StringView("~/")) ||
      p.startsWith(QLatin1StringView("~\\"))) {
    return QDir::homePath() + p.mid(1);
  }
  return p;
}

QList<ParsedArgToken> TokenizeArgs(QStringView raw) {
  QList<ParsedArgToken> tokens;
  QString cur;
  bool in_token = false;
  bool was_quoted = false;
  char16_t quote_char = 0;

  for (qsizetype i = 0; i < raw.size(); ++i) {
    const char16_t ch = raw[i].unicode();
    if (quote_char != 0) {
      if (quote_char == u'"' && ch == u'\\' && i + 1 < raw.size() &&
          raw[i + 1].unicode() == u'"') {
        cur.append(u'"');
        ++i;
      } else if (ch == quote_char) {
        quote_char = 0;
      } else {
        cur.append(QChar(ch));
      }
      continue;
    }

    if (QChar(ch).isSpace()) {
      if (in_token) {
        tokens.append(ParsedArgToken{std::move(cur), was_quoted});
        cur.clear();
        in_token = false;
        was_quoted = false;
      }
      continue;
    }

    in_token = true;
    if (ch == u'"' || ch == u'\'') {
      quote_char = ch;
      was_quoted = true;
    } else {
      cur.append(QChar(ch));
    }
  }

  if (in_token) {
    tokens.append(ParsedArgToken{std::move(cur), was_quoted});
  }
  return tokens;
}

bool ContainsControlChars(QStringView s) {
  for (QChar ch : s) {
    const char16_t u = ch.unicode();
    if (u == 0 || u == u'\r' || u == u'\n') {
      return true;
    }
  }
  return false;
}

}  // namespace

bool IsValidRunnerCommand(const RunnerCommand& cmd) {
  const QString kw = cmd.keyword.trimmed();
  const QString prog = cmd.program.trimmed();
  if (kw.isEmpty() || prog.isEmpty()) {
    return false;
  }
  if (ContainsControlChars(kw) || ContainsControlChars(prog) ||
      ContainsControlChars(cmd.arguments)) {
    return false;
  }
  for (QChar ch : kw) {
    if (ch.isSpace()) {
      return false;
    }
  }
  return true;
}

bool HasRunnerPlaceholder(const RunnerCommand& cmd) {
  return cmd.arguments.contains(QLatin1StringView("$$")) ||
         cmd.arguments.contains(QLatin1StringView("{query}"));
}

QList<RunnerCommand> DefaultRunnerCommands() {
#ifdef Q_OS_WIN
  return {
      {QStringLiteral("runner:cmd"), QStringLiteral("cmd"),
       QStringLiteral("cmd"),
       QStringLiteral("C:\\Windows\\System32\\cmd.exe"),
       QStringLiteral("/K $$")},
      {QStringLiteral("runner:ps"), QStringLiteral("ps"),
       QStringLiteral("ps"), QStringLiteral("powershell.exe"),
       QStringLiteral("-NoExit -Command $$")},
  };
#else
  struct TerminalCandidate {
    const char* binary;
    const char* args;
  };
  static constexpr TerminalCandidate kCandidates[] = {
      {"ptyxis", "-- bash -c \"$$; exec bash\""},
      {"gnome-terminal", "-- bash -c \"$$; exec bash\""},
      {"kitty", "sh -c \"$$; exec sh\""},
      {"alacritty", "-e sh -c \"$$; exec sh\""},
      {"x-terminal-emulator", "-e sh -c \"$$; exec sh\""},
  };
  for (const TerminalCandidate& c : kCandidates) {
    const QString bin = QString::fromLatin1(c.binary);
    if (!QStandardPaths::findExecutable(bin).isEmpty()) {
      return {
          {QStringLiteral("runner:cmd"), QStringLiteral("cmd"),
           QStringLiteral("cmd"), bin, QString::fromLatin1(c.args)},
      };
    }
  }
  return {
      {QStringLiteral("runner:cmd"), QStringLiteral("cmd"),
       QStringLiteral("cmd"), QStringLiteral("/usr/bin/xterm"),
       QStringLiteral("-hold -e $$")},
  };
#endif
}

QStringList SplitCommandArgs(QStringView raw) {
  const QList<ParsedArgToken> parsed = TokenizeArgs(raw);
  QStringList out;
  out.reserve(parsed.size());
  for (const ParsedArgToken& tok : parsed) {
    out.append(tok.text);
  }
  return out;
}

QStringList BuildRunnerArgv(const RunnerCommand& cmd, QStringView query) {
  QStringList argv;
  const QString prog = ExpandProgramPath(cmd.program);
  if (prog.isEmpty()) {
    return argv;
  }
  argv.append(prog);

  const QString qtrimmed = query.trimmed().toString();
  const QStringList qsplit =
      qtrimmed.isEmpty() ? QStringList{} : SplitCommandArgs(qtrimmed);
  const QList<ParsedArgToken> parsed = TokenizeArgs(cmd.arguments);
  const bool has_placeholder = HasRunnerPlaceholder(cmd);

  for (const ParsedArgToken& tok : parsed) {
    if (!tok.quoted && (tok.text == QLatin1StringView("$$") ||
                        tok.text == QLatin1StringView("{query}"))) {
      argv.append(qsplit);
    } else if (tok.text.contains(QLatin1StringView("$$")) ||
               tok.text.contains(QLatin1StringView("{query}"))) {
      QString expanded = tok.text;
      expanded.replace(QLatin1StringView("$$"), qtrimmed);
      expanded.replace(QLatin1StringView("{query}"), qtrimmed);
      argv.append(std::move(expanded));
    } else {
      argv.append(tok.text);
    }
  }

  if (!has_placeholder && !qsplit.isEmpty()) {
    argv.append(qsplit);
  }
  return argv;
}

}  // namespace launchy
