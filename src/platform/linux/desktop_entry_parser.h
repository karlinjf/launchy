#ifndef LAUNCHY_PLATFORM_LINUX_DESKTOP_ENTRY_PARSER_H_
#define LAUNCHY_PLATFORM_LINUX_DESKTOP_ENTRY_PARSER_H_

#include <QString>
#include <QStringView>
#include <functional>
#include <optional>

#include "core/catalog_item.h"

namespace launchy {

// Parses a Freedesktop .desktop file string into a CatalogItem.
// |desktop_id| should be the relative desktop ID (e.g., "firefox.desktop").
std::optional<CatalogItem> ParseDesktopEntryContent(
    QStringView content, QStringView file_path, QStringView desktop_id,
    QStringView current_desktop,
    const std::function<bool(QStringView)>& executable_exists);

// Reads and parses a .desktop file from disk.
std::optional<CatalogItem> ParseDesktopEntryFile(
    const QString& file_path, QStringView desktop_id,
    QStringView current_desktop,
    const std::function<bool(QStringView)>& executable_exists);

}  // namespace launchy

#endif  // LAUNCHY_PLATFORM_LINUX_DESKTOP_ENTRY_PARSER_H_
