#ifndef LAUNCHY_CORE_QUICKLINKS_H_
#define LAUNCHY_CORE_QUICKLINKS_H_

#include <QList>
#include <QString>
#include <QStringView>
#include <optional>

namespace launchy {

struct Quicklink {
  QString id;
  QString name;
  QString keyword;
  QString url_template;
  QString icon_name;
};

QList<Quicklink> DefaultQuicklinks();
QString UrlEncode(QStringView text);
QString SanitizeQuicklinkUrlTemplate(QStringView raw);
QString BuildQuicklinkUrl(const Quicklink& link, QStringView query);
std::optional<QString> NormalizeDirectUrl(QStringView input);
bool IsAllowedWebUrl(QStringView url);

}  // namespace launchy

#endif  // LAUNCHY_CORE_QUICKLINKS_H_
