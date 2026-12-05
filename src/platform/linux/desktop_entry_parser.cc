#include "platform/linux/desktop_entry_parser.h"

#include <QFile>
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

  for (qsizetype i = 0; i < exec_line.size(); ++i) {
    QChar ch = exec_line[i];
    if (in_double_quotes) {
      if (ch == u'\\' && i + 1 < exec_line.size()) {
        current.append(exec_line[++i]);
      } else if (ch == u'"') {
        in_double_quotes = false;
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
    } else if (ch == u'\\' && i + 1 < exec_line.size()) {
      QChar next = exec_line[++i];
      if (next == u's') {
        current.append(u' ');
      } else if (next == u'n') {
        current.append(u'\n');
      } else if (next == u't') {
        current.append(u'\t');
      } else if (next == u'r') {
        current.append(u'\r');
      } else {
        current.append(next);
      }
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
    if (tok.size() == 2 && tok[0] == u'%' && is_field_code(tok[1])) {
      continue;
    }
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
          ++i;
          continue;
        }
      }
      cleaned.append(tok[i]);
    }
    if (!cleaned.isEmpty()) {
      argv.append(std::move(cleaned));
    }
  }
  return argv;
}

}  // namespace

std::optional<CatalogItem> ParseDesktopEntryContent(
    QStringView content, QStringView file_path, QStringView desktop_id,
    QStringView current_desktop,
    const std::function<bool(QStringView)>& executable_exists) {
  bool in_desktop_entry = false;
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
  bool no_display = false;
  bool hidden = false;
  bool terminal = false;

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
      if (line == "[Desktop Entry]") {
        in_desktop_entry = true;
        continue;
      }
      if (in_desktop_entry) {
        break;
      }
      continue;
    }
    if (!in_desktop_entry) {
      continue;
    }

    qsizetype eq = line.indexOf(u'=');
    if (eq < 0) {
      continue;
    }
    QString key = line.left(eq).trimmed();
    QString val = line.mid(eq + 1).trimmed();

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
  if (!only_show_in.isEmpty() && !desktops.isEmpty()) {
    if (!ContainsDesktop(only_show_in.split(u';', Qt::SkipEmptyParts),
                         desktops)) {
      return std::nullopt;
    }
  }
  if (!not_show_in.isEmpty() && !desktops.isEmpty()) {
    if (ContainsDesktop(not_show_in.split(u';', Qt::SkipEmptyParts),
                        desktops)) {
      return std::nullopt;
    }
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
  item.tab_placeholder = "Arguments for " + item.title + "...";
  item.actions = {
      {"launch", "Launch Application", "Enter", false},
      {"reveal_desktop", "Reveal .desktop File", "Ctrl+Enter", false},
      {"copy_path", "Copy .desktop Path", "Ctrl+C", false},
  };
  return item;
}

std::optional<CatalogItem> ParseDesktopEntryFile(
    const QString& file_path, QStringView desktop_id,
    QStringView current_desktop,
    const std::function<bool(QStringView)>& executable_exists) {
  QFile file(file_path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    return std::nullopt;
  }
  QString content = QString::fromUtf8(file.readAll());
  return ParseDesktopEntryContent(content, file_path, desktop_id,
                                  current_desktop, executable_exists);
}

}  // namespace launchy
