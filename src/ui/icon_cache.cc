#include "ui/icon_cache.h"

#include <QColor>
#include <cstdint>
#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlguid.h>
#include <shobjidl.h>
// clang-format on
#include <QDir>
#include <QImage>
#include <QMetaObject>
#else
#include <sys/stat.h>
#endif
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QIcon>
#include <QMimeDatabase>
#include <QMimeType>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

namespace launchy {
namespace {

constexpr int kAsyncIconBaseSizePx = 64;

bool IsAsyncIconName(const QString& name) {
#ifdef Q_OS_WIN
  return name.startsWith(QLatin1StringView("uwp:")) ||
         name.startsWith(QLatin1StringView("mime:")) ||
         QDir::isAbsolutePath(name);
#else
  (void)name;
  return false;
#endif
}

QPixmap DrawBadge(int size, const QColor& bg, const QColor& fg,
                  const QString& label) {
  QPixmap pm(size, size);
  pm.fill(Qt::transparent);
  QPainter p(&pm);
  p.setRenderHint(QPainter::Antialiasing);

  QPainterPath path;
  path.addRoundedRect(QRectF(1.0, 1.0, size - 2.0, size - 2.0), size * 0.24,
                      size * 0.24);
  p.fillPath(path, bg);
  p.setPen(QPen(QColor(255, 255, 255, 45), 1.0));
  p.drawPath(path);

  p.setPen(fg);
  QFont f = p.font();
  f.setBold(true);
  f.setPixelSize(std::max(10, static_cast<int>(size * 0.42)));
  p.setFont(f);
  p.drawText(pm.rect(), Qt::AlignCenter, label);
  return pm;
}

QPixmap DrawFallbackBadge(const QString& fallback_title, int size_px) {
  QString initial = fallback_title.trimmed().left(1).toUpper();
  if (initial.isEmpty()) initial = QStringLiteral("L");
  return DrawBadge(size_px, QColor(75, 85, 99, 220), Qt::white, initial);
}

bool IsSafeAbsoluteIconFile(const QString& path, const QFileInfo& info) {
  if (!info.isAbsolute() || !info.isFile() || info.isSymLink() ||
      info.size() <= 0 || info.size() > (2LL * 1024 * 1024)) {
    return false;
  }
#ifndef Q_OS_WIN
  struct stat st {};
  const QByteArray encoded = QFile::encodeName(path);
  if (::lstat(encoded.constData(), &st) != 0 || !S_ISREG(st.st_mode)) {
    return false;
  }
#else
  (void)path;
#endif
  return true;
}

#ifdef Q_OS_WIN
QImage LoadIconFromLnkWithoutOverlay(const QString& lnk_path) {
  IShellLinkW* psl = nullptr;
  HRESULT hr = ::CoCreateInstance(CLSID_ShellLink, nullptr,
                                  CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&psl));
  if (FAILED(hr) || !psl) return {};

  QImage img;
  IPersistFile* ppf = nullptr;
  if (SUCCEEDED(psl->QueryInterface(IID_PPV_ARGS(&ppf))) && ppf) {
    const std::wstring wlnk = lnk_path.toStdWString();
    if (SUCCEEDED(ppf->Load(wlnk.c_str(), STGM_READ))) {
      wchar_t icon_loc[MAX_PATH] = {};
      int icon_idx = 0;
      if (SUCCEEDED(psl->GetIconLocation(icon_loc, MAX_PATH, &icon_idx)) &&
          icon_loc[0] != L'\0') {
        wchar_t expanded[MAX_PATH] = {};
        const DWORD n = ::ExpandEnvironmentStringsW(icon_loc, expanded, MAX_PATH);
        const wchar_t* src = (n > 0 && n < MAX_PATH) ? expanded : icon_loc;
        HICON hicon = nullptr;
        if (::ExtractIconExW(src, icon_idx, &hicon, nullptr, 1) > 0 && hicon) {
          img = QImage::fromHICON(hicon);
          ::DestroyIcon(hicon);
        }
      }
      if (img.isNull()) {
        wchar_t target_buf[MAX_PATH] = {};
        if (SUCCEEDED(psl->GetPath(target_buf, MAX_PATH, nullptr, 0)) &&
            target_buf[0] != L'\0') {
          SHFILEINFOW sfi{};
          if (::SHGetFileInfoW(target_buf, 0, &sfi, sizeof(sfi),
                               SHGFI_ICON | SHGFI_LARGEICON) &&
              sfi.hIcon) {
            img = QImage::fromHICON(sfi.hIcon);
            ::DestroyIcon(sfi.hIcon);
          }
        }
      }
    }
    ppf->Release();
  }
  psl->Release();
  return img;
}

QImage ImageFromShellHBitmap(HBITMAP hbm) {
  BITMAP bm{};
  if (::GetObjectW(hbm, sizeof(bm), &bm) == sizeof(bm) && bm.bmWidth > 0 &&
      bm.bmHeight > 0 && bm.bmBitsPixel == 32) {
    QImage argb(bm.bmWidth, bm.bmHeight, QImage::Format_ARGB32_Premultiplied);
    if (!argb.isNull()) {
      BITMAPINFOHEADER bi{};
      bi.biSize = sizeof(bi);
      bi.biWidth = bm.bmWidth;
      bi.biHeight = -bm.bmHeight;
      bi.biPlanes = 1;
      bi.biBitCount = 32;
      bi.biCompression = BI_RGB;

      HDC hdc = ::GetDC(nullptr);
      const int rows =
          hdc ? ::GetDIBits(hdc, hbm, 0, static_cast<UINT>(bm.bmHeight),
                            argb.bits(), reinterpret_cast<BITMAPINFO*>(&bi),
                            DIB_RGB_COLORS)
              : 0;
      if (hdc) {
        ::ReleaseDC(nullptr, hdc);
      }
      if (rows > 0) {
        const auto* px = reinterpret_cast<const uint32_t*>(argb.constBits());
        const size_t count = static_cast<size_t>(argb.width()) *
                             static_cast<size_t>(argb.height());
        for (size_t i = 0; i < count; ++i) {
          if ((px[i] >> 24) != 0) {
            return argb;
          }
        }
      }
    }
  }
  return QImage::fromHBITMAP(hbm);
}

QImage LoadShellItemImage(const QString& parsing_name, int size_px,
                          SIIGBF primary_flags, bool allow_resize_fallback) {
  if (parsing_name.isEmpty()) return {};
  IShellItemImageFactory* factory = nullptr;
  const std::wstring wname = parsing_name.toStdWString();
  HRESULT hr = ::SHCreateItemFromParsingName(wname.c_str(), nullptr,
                                            IID_PPV_ARGS(&factory));
  QImage result;
  if (SUCCEEDED(hr) && factory) {
    HBITMAP hbm = nullptr;
    const SIZE sz{size_px, size_px};
    hr = factory->GetImage(sz, primary_flags, &hbm);
    if ((FAILED(hr) || !hbm) && allow_resize_fallback) {
      hr = factory->GetImage(sz, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &hbm);
    }
    if (SUCCEEDED(hr) && hbm) {
      result = ImageFromShellHBitmap(hbm);
      ::DeleteObject(hbm);
    }
    factory->Release();
  }
  return result;
}

QImage LoadWindowsIconImage(const QString& name, int size_px) {
  const HRESULT hr_co = ::CoInitializeEx(
      nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  QImage img;

  if (name.startsWith(QLatin1StringView("uwp:"))) {
    img = LoadShellItemImage(QStringLiteral("shell:AppsFolder\\") + name.mid(4),
                             size_px, SIIGBF_RESIZETOFIT | SIIGBF_BIGGERSIZEOK,
                             true);
  } else if (name.startsWith(QLatin1StringView("mime:"))) {
    const QString path = name.mid(5);
    const QString native = QDir::toNativeSeparators(path);
    if (path.endsWith(QLatin1StringView(".lnk"), Qt::CaseInsensitive)) {
      img = LoadIconFromLnkWithoutOverlay(native);
    }
    if (img.isNull()) {
      SHFILEINFOW sfi{};
      const std::wstring wpath = native.toStdWString();
      if (::SHGetFileInfoW(wpath.c_str(), 0, &sfi, sizeof(sfi),
                           SHGFI_ICON | SHGFI_LARGEICON) &&
          sfi.hIcon) {
        img = QImage::fromHICON(sfi.hIcon);
        ::DestroyIcon(sfi.hIcon);
      }
    }
    if (img.isNull()) {
      img = LoadShellItemImage(native, size_px,
                               SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, false);
    }
  } else if (QDir::isAbsolutePath(name)) {
    const QFileInfo info(name);
    if (IsSafeAbsoluteIconFile(name, info)) {
      img = QImage(name);
    }
  }

  if (SUCCEEDED(hr_co)) {
    ::CoUninitialize();
  }

  if (!img.isNull() && (img.width() != size_px || img.height() != size_px)) {
    img = img.scaled(size_px, size_px, Qt::KeepAspectRatio,
                     Qt::SmoothTransformation);
  }
  return img;
}
#endif

}  // namespace

IconCache::IconCache(QObject* parent) : QObject(parent) {
  icon_pool_.setMaxThreadCount(2);
  emit_timer_.setSingleShot(true);
  emit_timer_.setInterval(16);
  connect(&emit_timer_, &QTimer::timeout, this, &IconCache::IconLoaded);
}

IconCache::~IconCache() {
  alive_->store(false);
  emit_timer_.stop();
  icon_pool_.clear();
}

QPixmap IconCache::GetPixmap(const QString& icon_name,
                             const QString& fallback_title, int size_px) {
  const QString key = icon_name + "|" +
                      (icon_name.isEmpty() ? fallback_title : QString()) + "@" +
                      QString::number(size_px);
  auto it = scaled_cache_.constFind(key);
  if (it != scaled_cache_.constEnd()) {
    return *it;
  }

  if (IsAsyncIconName(icon_name)) {
    auto bit = base_cache_.constFind(icon_name);
    if (bit != base_cache_.constEnd()) {
      QPixmap pm;
      if (!bit->isNull()) {
        pm = (bit->width() == size_px && bit->height() == size_px)
                 ? *bit
                 : bit->scaled(size_px, size_px, Qt::KeepAspectRatio,
                               Qt::SmoothTransformation);
      } else {
        pm = DrawFallbackBadge(fallback_title, size_px);
      }
      if (scaled_cache_.size() > 256) {
        scaled_cache_.clear();
      }
      scaled_cache_.insert(key, pm);
      return pm;
    }

    EnqueueAsyncLoad(icon_name);
    return DrawFallbackBadge(fallback_title, size_px);
  }

  if (scaled_cache_.size() > 256) {
    scaled_cache_.clear();
  }
  QPixmap pm = RenderIcon(icon_name, fallback_title, size_px);
  scaled_cache_.insert(key, pm);
  return pm;
}

void IconCache::EnqueueAsyncLoad(const QString& icon_name) {
#ifdef Q_OS_WIN
  if (in_flight_.contains(icon_name)) {
    return;
  }
  in_flight_.insert(icon_name);
  std::shared_ptr<std::atomic<bool>> alive = alive_;
  icon_pool_.start([this, alive, icon_name]() {
    if (!alive->load()) return;
    QImage img = LoadWindowsIconImage(icon_name, kAsyncIconBaseSizePx);
    QMetaObject::invokeMethod(
        this,
        [this, alive, icon_name, img]() {
          if (!alive->load()) return;
          in_flight_.remove(icon_name);
          if (base_cache_.size() > 256) {
            base_cache_.clear();
            scaled_cache_.clear();
          }
          base_cache_.insert(icon_name, img.isNull() ? QPixmap()
                                                     : QPixmap::fromImage(img));
          if (!emit_timer_.isActive()) {
            emit_timer_.start();
          }
        },
        Qt::QueuedConnection);
  });
#else
  (void)icon_name;
#endif
}

void IconCache::Clear() {
  base_cache_.clear();
  scaled_cache_.clear();
}

void IconCache::TrimForIdle() {
  scaled_cache_.clear();
  scaled_cache_.squeeze();
  if (base_cache_.size() > 128) {
    base_cache_.clear();
    base_cache_.squeeze();
  }
}

QPixmap IconCache::RenderIcon(const QString& name,
                              const QString& fallback_title,
                              int size_px) const {
  if (name.startsWith("color:")) {
    QColor c(name.mid(6));
    if (!c.isValid()) c = QColor(120, 120, 120);
    QPixmap pm(size_px, size_px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath path;
    path.addRoundedRect(QRectF(1.5, 1.5, size_px - 3.0, size_px - 3.0),
                        size_px * 0.25, size_px * 0.25);
    p.fillPath(path, c);
    p.setPen(QPen(QColor(255, 255, 255, 90), 1.2));
    p.drawPath(path);
    return pm;
  }

  if (name.startsWith("mime:")) {
    const QString path = name.mid(5);
    QFileInfo info(path);
#ifdef Q_OS_WIN
    if (info.isDir()) {
      return DrawBadge(size_px, QColor(59, 130, 246, 200), Qt::white, "DIR");
    }
    return DrawBadge(size_px, QColor(100, 116, 139, 210), Qt::white, "DOC");
#else
    if (info.isDir()) {
      QIcon folder_icon = QIcon::fromTheme("folder");
      if (!folder_icon.isNull()) {
        QPixmap pm = folder_icon.pixmap(size_px, size_px);
        if (!pm.isNull()) return pm;
      }
      return DrawBadge(size_px, QColor(59, 130, 246, 200), Qt::white, "DIR");
    }
    static const QMimeDatabase db;
    QMimeType mime = db.mimeTypeForFile(path, QMimeDatabase::MatchExtension);
    QIcon mime_icon = QIcon::fromTheme(mime.iconName());
    if (mime_icon.isNull()) {
      mime_icon = QIcon::fromTheme(mime.genericIconName());
    }
    if (mime_icon.isNull()) {
      mime_icon = QIcon::fromTheme("text-x-generic");
    }
    if (!mime_icon.isNull()) {
      QPixmap pm = mime_icon.pixmap(size_px, size_px);
      if (!pm.isNull()) return pm;
    }
    return DrawBadge(size_px, QColor(100, 116, 139, 210), Qt::white, "DOC");
#endif
  }

  if (name.startsWith("emoji:")) {
    const QString glyph = name.mid(6);
    QPixmap pm(size_px, size_px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QFont f = p.font();
    const bool is_kaomoji = glyph.size() > 3;
    f.setPixelSize(is_kaomoji ? std::max(9, static_cast<int>(size_px * 0.30))
                              : std::max(12, static_cast<int>(size_px * 0.72)));
    p.setFont(f);
    p.drawText(pm.rect(), Qt::AlignCenter, glyph);
    return pm;
  }

  if (name == "builtin:clock") {
    QPixmap pm(size_px, size_px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath outer;
    outer.addRoundedRect(QRectF(1.0, 1.0, size_px - 2.0, size_px - 2.0),
                         size_px * 0.24, size_px * 0.24);
    p.fillPath(outer, QColor(14, 165, 233, 220));
    p.setPen(QPen(QColor(255, 255, 255, 50), 1.0));
    p.drawPath(outer);
    const qreal m = size_px * 0.24;
    const QRectF face(m, m, size_px - 2.0 * m, size_px - 2.0 * m);
    p.setPen(QPen(Qt::white, std::max(1.4, size_px * 0.055)));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(face);
    const QPointF c = face.center();
    p.drawLine(c, QPointF(c.x(), face.top() + face.height() * 0.22));
    p.drawLine(c, QPointF(face.right() - face.width() * 0.22, c.y()));
    return pm;
  }

  if (name == "builtin:clipboard") {
#ifndef Q_OS_WIN
    QIcon clip = QIcon::fromTheme("edit-paste");
    if (!clip.isNull()) {
      QPixmap pm = clip.pixmap(size_px, size_px);
      if (!pm.isNull()) return pm;
    }
#endif
    return DrawBadge(size_px, QColor(99, 102, 241, 220), Qt::white, "CB");
  }

  if (name == "builtin:calc") {
    return DrawBadge(size_px, QColor(59, 130, 246, 220), Qt::white, "=");
  }
  if (name == "builtin:web" || name == "builtin:url") {
#ifndef Q_OS_WIN
    QIcon theme_web = QIcon::fromTheme("applications-internet");
    if (!theme_web.isNull()) {
      QPixmap pm = theme_web.pixmap(size_px, size_px);
      if (!pm.isNull()) return pm;
    }
#endif
    return DrawBadge(size_px, QColor(16, 185, 129, 210), Qt::white, "↗");
  }
  if (name == "builtin:bookmark") {
#ifndef Q_OS_WIN
    QIcon bm = QIcon::fromTheme("user-bookmarks");
    if (!bm.isNull()) {
      QPixmap pm = bm.pixmap(size_px, size_px);
      if (!pm.isNull()) return pm;
    }
#endif
    return DrawBadge(size_px, QColor(245, 158, 11, 220), Qt::white, "★");
  }
  if (name == "builtin:system") {
    return DrawBadge(size_px, QColor(239, 68, 68, 210), Qt::white, "⏻");
  }
  if (name == "builtin:settings") {
#ifndef Q_OS_WIN
    QIcon gear = QIcon::fromTheme("preferences-system");
    if (!gear.isNull()) {
      QPixmap pm = gear.pixmap(size_px, size_px);
      if (!pm.isNull()) return pm;
    }
#endif
    return DrawBadge(size_px, QColor(100, 116, 139, 220), Qt::white, "⚙");
  }
  if (name == "builtin:cmd") {
    return DrawBadge(size_px, QColor(139, 92, 246, 210), Qt::white, ">_");
  }
  if (name == "builtin:theme") {
    QPixmap pm(size_px, size_px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    QPainterPath outer;
    outer.addRoundedRect(QRectF(1.0, 1.0, size_px - 2.0, size_px - 2.0),
                         size_px * 0.24, size_px * 0.24);
    p.fillPath(outer, QColor(59, 130, 246, 215));
    p.setPen(QPen(QColor(255, 255, 255, 50), 1.0));
    p.drawPath(outer);

    const qreal margin = size_px * 0.24;
    const QRectF circle(margin, margin, size_px - 2.0 * margin,
                        size_px - 2.0 * margin);
    p.setPen(QPen(Qt::white, 1.4));
    p.setBrush(QColor(24, 28, 36));
    p.drawEllipse(circle);
    p.setBrush(Qt::white);
    p.drawPie(circle, 90 * 16, 180 * 16);
    return pm;
  }

  if (!name.isEmpty()) {
    QFileInfo info(name);
    if (IsSafeAbsoluteIconFile(name, info)) {
      QIcon icon(name);
      QPixmap pm = icon.pixmap(size_px, size_px);
      if (!pm.isNull()) {
        return pm;
      }
    }
#ifndef Q_OS_WIN
    QIcon themed = QIcon::fromTheme(name);
    if (!themed.isNull()) {
      QPixmap pm = themed.pixmap(size_px, size_px);
      if (!pm.isNull()) {
        return pm;
      }
    }
#endif
  }

  return DrawFallbackBadge(fallback_title, size_px);
}

}  // namespace launchy
