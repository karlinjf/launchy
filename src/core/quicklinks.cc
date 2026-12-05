#include "core/quicklinks.h"

#include <QByteArray>
#include <QUrl>
#include <algorithm>

namespace launchy {
namespace {

bool IsValidDomainLabelChar(QChar ch) {
  return ch.isLetterOrNumber() || ch == u'-';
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
  if (trimmed.isEmpty()) {
    return false;
  }
  const QUrl parsed(trimmed);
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
  if (s.isEmpty() || s.contains(u' ')) {
    return std::nullopt;
  }
  QString lower = s.toLower();
  if (lower.startsWith("https://") || lower.startsWith("http://")) {
    return s;
  }
  if (lower.startsWith("www.") && s.size() > 4) {
    return "https://" + s;
  }

  qsizetype slash = s.indexOf(u'/');
  QStringView host = (slash < 0) ? QStringView(s) : QStringView(s).left(slash);
  qsizetype dot = host.lastIndexOf(u'.');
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
  for (QChar c : host) {
    if (c != u'.' && !IsValidDomainLabelChar(c)) {
      return std::nullopt;
    }
  }
  return "https://" + s;
}

}  // namespace launchy
