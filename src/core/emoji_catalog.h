#ifndef LAUNCHY_CORE_EMOJI_CATALOG_H_
#define LAUNCHY_CORE_EMOJI_CATALOG_H_

#include <QList>
#include <QString>
#include <QStringView>

#include "core/catalog_item.h"

namespace launchy {

bool IsEmojiQuery(QStringView query, QString* filter_out = nullptr);
QList<SearchResult> SearchEmojiCatalog(QStringView query, int max_results = 12);

}  // namespace launchy

#endif  // LAUNCHY_CORE_EMOJI_CATALOG_H_
