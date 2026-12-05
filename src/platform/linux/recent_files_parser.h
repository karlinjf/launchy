#ifndef LAUNCHY_PLATFORM_LINUX_RECENT_FILES_PARSER_H_
#define LAUNCHY_PLATFORM_LINUX_RECENT_FILES_PARSER_H_

#include <QList>
#include <QString>
#include <QStringView>
#include <functional>

#include "core/catalog_item.h"

namespace launchy {

QList<CatalogItem> ParseRecentlyUsedXbel(
    QStringView xml_content,
    const std::function<bool(const QString&)>& exists_fn, int max_items = 80);

QList<CatalogItem> ParseRecentlyUsedXbelFile(const QString& file_path,
                                             int max_items = 80);

}  // namespace launchy

#endif  // LAUNCHY_PLATFORM_LINUX_RECENT_FILES_PARSER_H_
