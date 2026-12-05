#ifndef LAUNCHY_CORE_BOOKMARK_PARSER_H_
#define LAUNCHY_CORE_BOOKMARK_PARSER_H_

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringView>

#include "core/catalog_item.h"

namespace launchy {

QList<CatalogItem> ParseChromiumBookmarksJson(const QByteArray& json_data,
                                              QStringView profile_name);

QList<CatalogItem> ParseChromiumBookmarksFile(const QString& file_path,
                                              QStringView profile_name);

}  // namespace launchy

#endif  // LAUNCHY_CORE_BOOKMARK_PARSER_H_
