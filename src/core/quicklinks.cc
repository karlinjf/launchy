#include "core/quicklinks.h"

#include <QByteArray>
#include <QSet>
#include <QUrl>
#include <algorithm>

namespace launchy {
namespace {

bool IsValidDomainLabelChar(QChar ch) {
  return ch.isLetterOrNumber() || ch == u'-';
}

bool HasControlOrWhitespace(QStringView s) {
  for (QChar c : s) {
    const char16_t u = c.unicode();
    if (u < 0x20 || u == 0x7F || c.isSpace()) {
      return true;
    }
  }
  return false;
}

bool HasValidDomainLabels(QStringView host) {
  if (host.isEmpty()) {
    return false;
  }
  qsizetype start = 0;
  int label_count = 0;
  while (start <= host.size()) {
    const qsizetype dot = host.indexOf(u'.', start);
    const QStringView label =
        (dot < 0) ? host.mid(start) : host.mid(start, dot - start);
    if (label.isEmpty() || label.startsWith(u'-') || label.endsWith(u'-')) {
      return false;
    }
    for (QChar c : label) {
      if (!IsValidDomainLabelChar(c)) {
        return false;
      }
    }
    ++label_count;
    if (dot < 0) {
      break;
    }
    start = dot + 1;
  }
  return label_count >= 2;
}

bool IsCommonLocalFileExtension(QStringView tld) {
  static const QSet<QString> kLocalExtensions = {
      QStringLiteral("zip"),  QStringLiteral("mov"),  QStringLiteral("sh"),
      QStringLiteral("py"),   QStringLiteral("md"),   QStringLiteral("cc"),
      QStringLiteral("cpp"),  QStringLiteral("h"),    QStringLiteral("hpp"),
      QStringLiteral("rs"),   QStringLiteral("go"),   QStringLiteral("js"),
      QStringLiteral("ts"),   QStringLiteral("tsx"),  QStringLiteral("jsx"),
      QStringLiteral("css"),  QStringLiteral("scss"), QStringLiteral("html"),
      QStringLiteral("json"), QStringLiteral("yaml"), QStringLiteral("yml"),
      QStringLiteral("toml"), QStringLiteral("xml"),  QStringLiteral("csv"),
      QStringLiteral("txt"),  QStringLiteral("log"),  QStringLiteral("pdf"),
      QStringLiteral("doc"),  QStringLiteral("docx"), QStringLiteral("xls"),
      QStringLiteral("xlsx"), QStringLiteral("ppt"),  QStringLiteral("pptx"),
      QStringLiteral("exe"),  QStringLiteral("msi"),  QStringLiteral("deb"),
      QStringLiteral("rpm"),  QStringLiteral("dmg"),  QStringLiteral("pkg"),
      QStringLiteral("tar"),  QStringLiteral("gz"),   QStringLiteral("xz"),
      QStringLiteral("bz2"),  QStringLiteral("7z"),   QStringLiteral("png"),
      QStringLiteral("jpg"),  QStringLiteral("jpeg"), QStringLiteral("gif"),
      QStringLiteral("svg"),  QStringLiteral("webp"), QStringLiteral("mp3"),
      QStringLiteral("mp4"),  QStringLiteral("mkv"),  QStringLiteral("avi"),
      QStringLiteral("wav"),  QStringLiteral("flac"), QStringLiteral("ini"),
      QStringLiteral("conf"), QStringLiteral("cfg"),  QStringLiteral("so"),
      QStringLiteral("dll"),  QStringLiteral("a"),    QStringLiteral("o"),
  };
  return kLocalExtensions.contains(tld.toString().toLower());
}

}  // namespace

QList<Quicklink> DefaultQuicklinks() {
  return {
      {"quicklink:google", "Google Search", "g",
       "https://www.google.com/search?q={query}", "builtin:web"},
      {"quicklink:ai_mode", "Google AI Mode", "ai",
       "https://www.google.com/search?udm=50&q={query}", "builtin:web"},
      {"quicklink:chatgpt", "ChatGPT", "gpt", "https://chatgpt.com/?q={query}",
       "builtin:web"},
      {"quicklink:claude", "Claude", "claude",
       "https://claude.ai/new?q={query}", "builtin:web"},
      {"quicklink:perplexity", "Perplexity", "pplx",
       "https://www.perplexity.ai/search?q={query}", "builtin:web"},
      {"quicklink:maps", "Google Maps", "maps",
       "https://www.google.com/maps/search/{query}", "builtin:web"},
      {"quicklink:youtube", "YouTube", "yt",
       "https://www.youtube.com/results?search_query={query}", "builtin:web"},
      {"quicklink:wikipedia", "Wikipedia", "w",
       "https://en.wikipedia.org/w/index.php?search={query}", "builtin:web"},
      {"quicklink:reddit", "Reddit", "r",
       "https://www.reddit.com/search/?q={query}", "builtin:web"},
      {"quicklink:translate", "Google Translate", "tr",
       "https://translate.google.com/?sl=auto&tl=en&text={query}",
       "builtin:web"},
      {"quicklink:ddg", "DuckDuckGo", "ddg",
       "https://duckduckgo.com/?q={query}", "builtin:web"},
  };
}

QString UrlEncode(QStringView text) {
  QByteArray encoded = QUrl::toPercentEncoding(text.toString());
  encoded.replace("%20", "+");
  return QString::fromUtf8(encoded);
}

QString SanitizeQuicklinkUrlTemplate(QStringView raw) {
  QString out = raw.trimmed().toString();
  out.replace(u'"', QStringLiteral("%22"));
  return out;
}

QString BuildQuicklinkUrl(const Quicklink& link, QStringView query) {
  const QString placeholder = QStringLiteral("{query}");
  if (!link.url_template.contains(placeholder)) {
    return link.url_template;
  }

  const QString trimmed = query.trimmed().toString();
  const QString query_encoded = UrlEncode(trimmed);
  const QString path_encoded =
      QString::fromUtf8(QUrl::toPercentEncoding(trimmed));

  QString url = link.url_template;
  qsizetype pos = 0;
  while ((pos = url.indexOf(placeholder, pos)) >= 0) {
    const qsizetype qmark = url.indexOf(u'?');
    const bool in_query = (qmark >= 0 && pos > qmark);
    const QString& rep = in_query ? query_encoded : path_encoded;
    url.replace(pos, placeholder.size(), rep);
    pos += rep.size();
  }
  return url;
}

bool IsAllowedWebUrl(QStringView url) {
  const QString trimmed = url.trimmed().toString();
  if (trimmed.isEmpty() || HasControlOrWhitespace(trimmed)) {
    return false;
  }

  const QString placeholder = QStringLiteral("{query}");
  const qsizetype q_pos = trimmed.indexOf(placeholder);
  if (q_pos >= 0) {
    const qsizetype scheme_sep = trimmed.indexOf(QLatin1StringView("://"));
    if (scheme_sep < 0 || q_pos < scheme_sep + 3) {
      return false;
    }
    qsizetype auth_end = trimmed.size();
    for (char16_t delim : {u'/', u'?', u'#'}) {
      const qsizetype p = trimmed.indexOf(QChar(delim), scheme_sep + 3);
      if (p >= 0 && p < auth_end) {
        auth_end = p;
      }
    }
    if (q_pos < auth_end) {
      return false;
    }
  }

  QString candidate = trimmed;
  candidate.replace(placeholder, QStringLiteral("launchy"));
  const QUrl parsed(candidate, QUrl::StrictMode);
  if (!parsed.isValid()) {
    return false;
  }
  const QString scheme = parsed.scheme().toLower();
  if (scheme != QLatin1StringView("http") &&
      scheme != QLatin1StringView("https")) {
    return false;
  }
  return !parsed.host().isEmpty();
}

std::optional<QString> NormalizeDirectUrl(QStringView input) {
  QString s = input.trimmed().toString();
  if (s.isEmpty() || HasControlOrWhitespace(s)) {
    return std::nullopt;
  }
  QString lower = s.toLower();
  if (lower.startsWith(QLatin1StringView("https://")) ||
      lower.startsWith(QLatin1StringView("http://"))) {
    return IsAllowedWebUrl(s) ? std::optional<QString>(s) : std::nullopt;
  }
  if (lower.startsWith(QLatin1StringView("www.")) && s.size() > 4) {
    qsizetype auth_end = s.size();
    for (char16_t delim : {u'/', u'?', u'#'}) {
      const qsizetype p = s.indexOf(QChar(delim));
      if (p >= 0 && p < auth_end) {
        auth_end = p;
      }
    }
    QStringView host = QStringView(s).left(auth_end);
    const qsizetype colon = host.lastIndexOf(u':');
    if (colon >= 0) {
      host = host.left(colon);
    }
    if (!HasValidDomainLabels(host)) {
      return std::nullopt;
    }
    const QString candidate = QStringLiteral("https://") + s;
    return IsAllowedWebUrl(candidate) ? std::optional<QString>(candidate)
                                      : std::nullopt;
  }

  const qsizetype slash = s.indexOf(u'/');
  const bool has_path = (slash >= 0);
  QStringView host = has_path ? QStringView(s).left(slash) : QStringView(s);
  if (!HasValidDomainLabels(host)) {
    return std::nullopt;
  }
  const qsizetype dot = host.lastIndexOf(u'.');
  if (dot <= 0 || dot + 2 >= host.size()) {
    return std::nullopt;
  }
  QStringView tld = host.mid(dot + 1);
  if (tld.size() < 2 || tld.size() > 12) {
    return std::nullopt;
  }
  if (!std::all_of(tld.begin(), tld.end(),
                   [](QChar c) { return c.isLetter(); })) {
    return std::nullopt;
  }
  if (!has_path && IsCommonLocalFileExtension(tld)) {
    return std::nullopt;
  }
  const QString candidate = QStringLiteral("https://") + s;
  return IsAllowedWebUrl(candidate) ? std::optional<QString>(candidate)
                                    : std::nullopt;
}

}  // namespace launchy
