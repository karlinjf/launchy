#include "platform/linux/desktop_entry_parser.h"

#ifndef Q_OS_WIN
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#endif

#include <QFile>
#include <QFileInfo>
#include <QStringList>

namespace launchy {
namespace {

bool ContainsDesktop(const QStringList& list,
                     const QStringList& current_desktops) {
  for (const QString& item : list) {
    QString lower_item = item.trimmed().toLower();
    if (lower_item.isEmpty()) continue;
    for (const QString& cur : current_desktops) {
      if (lower_item == cur) {
        return true;
      }
    }
  }
  return false;
}

QStringList ParseExecArgv(QStringView exec_line) {
  QStringList raw_tokens;
  QString current;
  bool in_token = false;
  bool in_double_quotes = false;
  bool in_single_quotes = false;

  auto unescape_desktop_char = [](QChar next) -> QChar {
    if (next == u's') return u' ';
    if (next == u'n') return u'\n';
    if (next == u't') return u'\t';
    if (next == u'r') return u'\r';
    return next;
  };

  for (qsizetype i = 0; i < exec_line.size(); ++i) {
    QChar ch = exec_line[i];
    if (in_double_quotes) {
      if (ch == u'\\' && i + 1 < exec_line.size()) {
        current.append(unescape_desktop_char(exec_line[++i]));
      } else if (ch == u'"') {
        in_double_quotes = false;
      } else {
        current.append(ch);
      }
      continue;
    }
    if (in_single_quotes) {
      if (ch == u'\'') {
        in_single_quotes = false;
      } else {
        current.append(ch);
      }
      continue;
    }

    if (ch.isSpace()) {
      if (in_token) {
        raw_tokens.append(std::move(current));
        current.clear();
        in_token = false;
      }
      continue;
    }

    in_token = true;
    if (ch == u'"') {
      in_double_quotes = true;
    } else if (ch == u'\'') {
      in_single_quotes = true;
    } else if (ch == u'\\' && i + 1 < exec_line.size()) {
      current.append(unescape_desktop_char(exec_line[++i]));
    } else {
      current.append(ch);
    }
  }
  if (in_token) {
    raw_tokens.append(std::move(current));
  }

  auto is_field_code = [](QChar code) {
    return code == u'f' || code == u'F' || code == u'u' || code == u'U' ||
           code == u'i' || code == u'c' || code == u'k' || code == u'd' ||
           code == u'D' || code == u'n' || code == u'N' || code == u'v' ||
           code == u'm';
  };

  QStringList argv;
  argv.reserve(raw_tokens.size());
  for (const QString& tok : raw_tokens) {
    bool has_field_code = false;
    QString cleaned;
    cleaned.reserve(tok.size());
    for (qsizetype i = 0; i < tok.size(); ++i) {
      if (tok[i] == u'%' && i + 1 < tok.size()) {
        QChar code = tok[i + 1];
        if (code == u'%') {
          cleaned.append(u'%');
          ++i;
          continue;
        }
        if (is_field_code(code)) {
          has_field_code = true;
          break;
        }
      }
      cleaned.append(tok[i]);
    }
    if (!has_field_code && !cleaned.isEmpty()) {
      argv.append(std::move(cleaned));
    }
  }
  return argv;
}

bool IsVisibleForDesktop(QStringView only_show_in, QStringView not_show_in,
                         const QStringList& desktops) {
  if (desktops.isEmpty()) {
    return true;
  }
  if (!only_show_in.isEmpty()) {
    if (!ContainsDesktop(only_show_in.toString().split(u';', Qt::SkipEmptyParts),
                         desktops)) {
      return false;
    }
  }
  if (!not_show_in.isEmpty()) {
    if (ContainsDesktop(not_show_in.toString().split(u';', Qt::SkipEmptyParts),
                        desktops)) {
      return false;
    }
  }
  return true;
}

bool IsNewWindowAction(QStringView id, QStringView name) {
  QString norm_id = id.trimmed().toString().toLower();
  norm_id.remove(u'-');
  norm_id.remove(u'_');
  norm_id.remove(u' ');
  if (norm_id == QLatin1StringView("newwindow") ||
      norm_id == QLatin1StringView("newemptywindow") ||
      norm_id == QLatin1StringView("opennewwindow")) {
    return true;
  }
  const QString lower_name = name.trimmed().toString().toLower();
  return lower_name == QLatin1StringView("new window") ||
         lower_name == QLatin1StringView("open a new window") ||
         lower_name == QLatin1StringView("new empty window");
}

struct DesktopActionDraft {
  QString id;
  QString name;
  QString exec_line;
  QString only_show_in;
  QString not_show_in;
};

}  // namespace

std::optional<CatalogItem> ParseDesktopEntryContent(
    QStringView content, QStringView file_path, QStringView desktop_id,
    QStringView current_desktop,
    const std::function<bool(QStringView)>& executable_exists) {
  enum class Section { kNone, kDesktopEntry, kDesktopAction, kOther };
  Section section = Section::kNone;

  QString type;
  QString name;
  QString generic_name;
  QString comment;
  QString exec_line;
  QString try_exec;
  QString icon;
  QString working_dir;
  QString categories;
  QString keywords;
  QString only_show_in;
  QString not_show_in;
  QString actions_list;
  bool no_display = false;
  bool hidden = false;
  bool terminal = false;

  QList<DesktopActionDraft> action_drafts;
  qsizetype current_action_idx = -1;

  qsizetype pos = 0;
  while (pos < content.size()) {
    qsizetype eol = content.indexOf(u'\n', pos);
    if (eol < 0) {
      eol = content.size();
    }
    QString line = content.sliced(pos, eol - pos).trimmed().toString();
    pos = eol + 1;

    if (line.isEmpty() || line.startsWith(u'#')) {
      continue;
    }
    if (line.startsWith(u'[') && line.endsWith(u']')) {
      if (line == QLatin1StringView("[Desktop Entry]")) {
        section = Section::kDesktopEntry;
        current_action_idx = -1;
      } else if (line.startsWith(QLatin1StringView("[Desktop Action ")) &&
                 line.size() > 17) {
        const QString action_id =
            line.mid(16, line.size() - 17).trimmed();
        if (!action_id.isEmpty()) {
          section = Section::kDesktopAction;
          current_action_idx = -1;
          for (qsizetype i = 0; i < action_drafts.size(); ++i) {
            if (action_drafts[i].id == action_id) {
              current_action_idx = i;
              break;
            }
          }
          if (current_action_idx < 0) {
            action_drafts.append(DesktopActionDraft{action_id, {}, {}, {}, {}});
            current_action_idx = action_drafts.size() - 1;
          }
        } else {
          section = Section::kOther;
          current_action_idx = -1;
        }
      } else {
        section = Section::kOther;
        current_action_idx = -1;
      }
      continue;
    }
    if (section != Section::kDesktopEntry &&
        section != Section::kDesktopAction) {
      continue;
    }

    qsizetype eq = line.indexOf(u'=');
    if (eq < 0) {
      continue;
    }
    QString key = line.left(eq).trimmed();
    QString val = line.mid(eq + 1).trimmed();

    if (section == Section::kDesktopAction && current_action_idx >= 0) {
      DesktopActionDraft& draft = action_drafts[current_action_idx];
      if (key == "Name") {
        draft.name = std::move(val);
      } else if (key == "Exec") {
        draft.exec_line = std::move(val);
      } else if (key == "OnlyShowIn") {
        draft.only_show_in = std::move(val);
      } else if (key == "NotShowIn") {
        draft.not_show_in = std::move(val);
      }
      continue;
    }

    if (key == "Type") {
      type = std::move(val);
    } else if (key == "Name") {
      name = std::move(val);
    } else if (key == "GenericName") {
      generic_name = std::move(val);
    } else if (key == "Comment") {
      comment = std::move(val);
    } else if (key == "Exec") {
      exec_line = std::move(val);
    } else if (key == "TryExec") {
      try_exec = std::move(val);
    } else if (key == "Icon") {
      icon = std::move(val);
    } else if (key == "Path") {
      working_dir = std::move(val);
    } else if (key == "Categories") {
      categories = std::move(val);
    } else if (key == "Keywords") {
      keywords = std::move(val);
    } else if (key == "OnlyShowIn") {
      only_show_in = std::move(val);
    } else if (key == "NotShowIn") {
      not_show_in = std::move(val);
    } else if (key == "Actions") {
      actions_list = std::move(val);
    } else if (key == "NoDisplay") {
      no_display = (val.compare("true", Qt::CaseInsensitive) == 0);
    } else if (key == "Hidden") {
      hidden = (val.compare("true", Qt::CaseInsensitive) == 0);
    } else if (key == "Terminal") {
      terminal = (val.compare("true", Qt::CaseInsensitive) == 0);
    }
  }

  if (type != "Application" || no_display || hidden || name.isEmpty() ||
      exec_line.isEmpty()) {
    return std::nullopt;
  }

  QStringList desktops;
  for (const QString& part :
       current_desktop.toString().split(u':', Qt::SkipEmptyParts)) {
    desktops.append(part.trimmed().toLower());
  }
  if (!IsVisibleForDesktop(only_show_in, not_show_in, desktops)) {
    return std::nullopt;
  }

  if (!try_exec.isEmpty() && executable_exists &&
      !executable_exists(try_exec)) {
    return std::nullopt;
  }

  QStringList argv = ParseExecArgv(exec_line);
  if (argv.isEmpty()) {
    return std::nullopt;
  }

  if (terminal) {
    const char* term_candidates[] = {"x-terminal-emulator", "ptyxis",
                                     "gnome-terminal",      "kitty",
                                     "alacritty",           "xterm"};
    QString chosen_term = QStringLiteral("x-terminal-emulator");
    if (executable_exists) {
      for (const char* cand : term_candidates) {
        QString qcand = QString::fromLatin1(cand);
        if (executable_exists(qcand)) {
          chosen_term = qcand;
          break;
        }
      }
    }
    QStringList wrapped = {chosen_term};
    if (chosen_term == "gnome-terminal" || chosen_term == "ptyxis") {
      wrapped.append("--");
    } else {
      wrapped.append("-e");
    }
    wrapped.append(argv);
    argv = std::move(wrapped);
  }

  QString subtitle = !comment.isEmpty() ? comment : generic_name;
  if (subtitle.isEmpty()) {
    subtitle = QStringLiteral("Application");
  }

  QString combined_keywords = keywords;
  if (!generic_name.isEmpty()) {
    if (!combined_keywords.isEmpty()) combined_keywords.append(u' ');
    combined_keywords.append(generic_name);
  }
  if (!categories.isEmpty()) {
    if (!combined_keywords.isEmpty()) combined_keywords.append(u' ');
    combined_keywords.append(categories);
  }

  CatalogItem item;
  item.id = "app:" + desktop_id.toString();
  item.title = std::move(name);
  item.subtitle = std::move(subtitle);
  item.keywords = std::move(combined_keywords);
  item.target = file_path.toString();
  item.exec_argv = std::move(argv);
  item.working_dir = std::move(working_dir);
  item.icon_name = std::move(icon);
  item.copy_text = file_path.toString();
  item.kind = ItemKind::kApplication;
  item.supports_tab_chain = true;
  item.tab_placeholder = QStringLiteral("Action or arguments...");
  item.actions = {
      {"launch", "Launch Application", "Enter", false, {}},
  };

  QStringList ordered_action_ids;
  if (!actions_list.isEmpty()) {
    for (const QString& raw_id :
         actions_list.split(u';', Qt::SkipEmptyParts)) {
      const QString trimmed_id = raw_id.trimmed();
      if (!trimmed_id.isEmpty() && !ordered_action_ids.contains(trimmed_id)) {
        ordered_action_ids.append(trimmed_id);
      }
    }
  } else {
    for (const DesktopActionDraft& draft : action_drafts) {
      ordered_action_ids.append(draft.id);
    }
  }

  bool has_new_window = false;
  int extra_action_count = 0;
  constexpr int kMaxDesktopActions = 6;
  for (const QString& want_id : ordered_action_ids) {
    if (extra_action_count >= kMaxDesktopActions) break;
    const DesktopActionDraft* draft = nullptr;
    for (const DesktopActionDraft& candidate : action_drafts) {
      if (candidate.id == want_id) {
        draft = &candidate;
        break;
      }
    }
    if (!draft || draft->name.isEmpty() || draft->exec_line.isEmpty()) {
      continue;
    }
    if (!IsVisibleForDesktop(draft->only_show_in, draft->not_show_in,
                             desktops)) {
      continue;
    }
    QStringList act_argv = ParseExecArgv(draft->exec_line);
    if (act_argv.isEmpty()) {
      continue;
    }

    if (!has_new_window && IsNewWindowAction(draft->id, draft->name)) {
      if (act_argv == item.exec_argv) {
        const QString bin_name =
            QFileInfo(act_argv.first()).fileName().toLower();
        if ((bin_name.contains(QLatin1StringView("chrome")) ||
             bin_name.contains(QLatin1StringView("chromium")) ||
             bin_name.contains(QLatin1StringView("brave"))) &&
            !act_argv.contains(QStringLiteral("--new-window"))) {
          act_argv.append(QStringLiteral("--new-window"));
        }
      }
      item.actions.append(ItemAction{QStringLiteral("new_window"), draft->name,
                                     QStringLiteral("Ctrl+Enter"), false,
                                     std::move(act_argv)});
      has_new_window = true;
    } else {
      item.actions.append(ItemAction{"desktop_action:" + draft->id, draft->name,
                                     QString(), false, std::move(act_argv)});
    }
    ++extra_action_count;
  }

  item.actions.append({"reveal_desktop", "Reveal .desktop File",
                       has_new_window ? QString()
                                      : QStringLiteral("Ctrl+Enter"),
                       false, {}});
  item.actions.append({"copy_path", "Copy .desktop Path", "Ctrl+C", false, {}});
  return item;
}

std::optional<CatalogItem> ParseDesktopEntryFile(
    const QString& file_path, QStringView desktop_id,
    QStringView current_desktop,
    const std::function<bool(QStringView)>& executable_exists) {
  constexpr qint64 kMaxDesktopEntryBytes = 256 * 1024;
  QByteArray raw;
#ifdef Q_OS_WIN
  const QFileInfo info(file_path);
  if (!info.isFile() || info.size() > kMaxDesktopEntryBytes) {
    return std::nullopt;
  }
  QFile file(file_path);
  if (!file.open(QIODevice::ReadOnly)) {
    return std::nullopt;
  }
  raw = file.read(kMaxDesktopEntryBytes + 1);
  if (raw.size() > kMaxDesktopEntryBytes) {
    return std::nullopt;
  }
#else
  const QByteArray encoded = QFile::encodeName(file_path);
  const int fd = ::open(encoded.constData(), O_RDONLY | O_NONBLOCK);
  if (fd < 0) {
    return std::nullopt;
  }
  struct stat st {};
  if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
      st.st_size > kMaxDesktopEntryBytes) {
    ::close(fd);
    return std::nullopt;
  }
  char buf[8192];
  while (raw.size() <= kMaxDesktopEntryBytes) {
    const ssize_t n = ::read(fd, buf, sizeof(buf));
    if (n > 0) {
      raw.append(buf, static_cast<qsizetype>(n));
    } else if (n == 0) {
      break;
    } else if (errno == EINTR) {
      continue;
    } else {
      ::close(fd);
      return std::nullopt;
    }
  }
  ::close(fd);
  if (raw.size() > kMaxDesktopEntryBytes) {
    return std::nullopt;
  }
#endif
  raw.replace("\r\n", "\n");
  QString content = QString::fromUtf8(raw);
  return ParseDesktopEntryContent(content, file_path, desktop_id,
                                  current_desktop, executable_exists);
}

}  // namespace launchy
