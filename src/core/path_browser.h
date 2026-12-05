#ifndef LAUNCHY_CORE_PATH_BROWSER_H_
#define LAUNCHY_CORE_PATH_BROWSER_H_

#include <QList>
#include <QStringView>

#include "core/catalog_item.h"

namespace launchy {

bool IsPathQuery(QStringView query);

QList<SearchResult> BrowsePathQuery(QStringView query, int max_results = 30);

}  // namespace launchy

#endif  // LAUNCHY_CORE_PATH_BROWSER_H_
