#include "ui/preview_pane.h"

#ifndef Q_OS_WIN
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#endif

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QImageReader>
#include <QMetaObject>
#include <QMimeDatabase>
#include <QPainter>
#include <QThreadPool>
#include <QVBoxLayout>
#include <algorithm>
#include <array>

#include "ui/icon_cache.h"

namespace launchy {
namespace {

QString FormatBytes(qint64 bytes) {
  if (bytes < 1024) return QString("%1 B").arg(bytes);
  if (bytes < 1024 * 1024) {
    return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
  }
  if (bytes < 1024LL * 1024 * 1024) {
    return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
  }
  return QString("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

bool IsImageSuffix(const QString& ext) {
  static constexpr std::array<QLatin1StringView, 7> kImageExts = {
      QLatin1StringView("png"),  QLatin1StringView("jpg"),
      QLatin1StringView("jpeg"), QLatin1StringView("webp"),
      QLatin1StringView("gif"),  QLatin1StringView("bmp"),
      QLatin1StringView("ico"),
  };
  return std::find(kImageExts.begin(), kImageExts.end(), ext) !=
         kImageExts.end();
}

bool IsTextSnippetSuffix(const QString& ext) {
  static constexpr std::array<QLatin1StringView, 26> kTextExts = {
      QLatin1StringView("txt"),      QLatin1StringView("md"),
      QLatin1StringView("markdown"), QLatin1StringView("json"),
      QLatin1StringView("cc"),       QLatin1StringView("cpp"),
      QLatin1StringView("c"),        QLatin1StringView("h"),
      QLatin1StringView("hpp"),      QLatin1StringView("py"),
      QLatin1StringView("rs"),       QLatin1StringView("toml"),
      QLatin1StringView("yml"),      QLatin1StringView("yaml"),
      QLatin1StringView("sh"),       QLatin1StringView("bash"),
      QLatin1StringView("zsh"),      QLatin1StringView("cmake"),
      QLatin1StringView("xml"),      QLatin1StringView("ini"),
      QLatin1StringView("conf"),     QLatin1StringView("log"),
      QLatin1StringView("css"),      QLatin1StringView("html"),
      QLatin1StringView("js"),       QLatin1StringView("ts"),
  };
  return std::find(kTextExts.begin(), kTextExts.end(), ext) != kTextExts.end();
}

QString Rgba(const QColor& c) {
  return QString("rgba(%1, %2, %3, %4)")
      .arg(c.red())
      .arg(c.green())
      .arg(c.blue())
      .arg(c.alpha());
}

bool IsSafeRegularFile(const QString& path) {
#ifdef Q_OS_WIN
  (void)path;
  return true;
#else
  struct stat st {};
  const QByteArray encoded = QFile::encodeName(path);
  return ::lstat(encoded.constData(), &st) == 0 && S_ISREG(st.st_mode);
#endif
}

bool ReadSafeTextSnippet(const QString& path, qint64 max_file_size,
                         qsizetype max_read_bytes, QByteArray* out) {
#ifdef Q_OS_WIN
  (void)max_file_size;
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
    return false;
  }
  *out = f.read(max_read_bytes);
  return true;
#else
  const QByteArray encoded = QFile::encodeName(path);
  const int fd = ::open(encoded.constData(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW);
  if (fd < 0) {
    return false;
  }
  struct stat st {};
  if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) ||
      st.st_size > max_file_size) {
    ::close(fd);
    return false;
  }
  QByteArray buf(max_read_bytes, '\0');
  qsizetype total = 0;
  while (total < max_read_bytes) {
    const ssize_t n = ::read(fd, buf.data() + total,
                             static_cast<size_t>(max_read_bytes - total));
    if (n > 0) {
      total += static_cast<qsizetype>(n);
    } else if (n == 0) {
      break;
    } else if (errno == EINTR) {
      continue;
    } else {
      break;
    }
  }
  ::close(fd);
  buf.resize(total);
  buf.replace("\r\n", "\n");
  *out = std::move(buf);
  return true;
#endif
}

struct FilePreviewData {
  bool valid_meta = false;
  bool is_dir = false;
  qint64 size = 0;
  QString modified;
  QImage image;
  QString snippet;
};

FilePreviewData ReadFilePreviewSync(const QString& target,
                                    bool hint_is_dir) {
  FilePreviewData out;
  QFileInfo info(target);
  out.is_dir = info.exists() ? info.isDir() : hint_is_dir;
  out.valid_meta = info.exists();
  if (out.valid_meta) {
    if (!out.is_dir) {
      out.size = info.size();
    }
    out.modified = info.lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
  }

  const QString ext = info.suffix().toLower();
  if (!info.isSymLink() && info.isFile() && IsSafeRegularFile(target)) {
    if (info.size() <= 10LL * 1024 * 1024 && IsImageSuffix(ext)) {
      QImageReader reader(target);
      reader.setAutoTransform(true);
      const QSize orig = reader.size();
      if (orig.isValid() && orig.width() > 0 && orig.height() > 0 &&
          orig.width() <= 4096 && orig.height() <= 4096) {
        QSize scaled = orig;
        scaled.scale(240, 130, Qt::KeepAspectRatio);
        reader.setScaledSize(scaled);
        QImage img = reader.read();
        if (!img.isNull()) {
          out.image = std::move(img);
        }
      }
    } else if (IsTextSnippetSuffix(ext) && info.size() <= 512 * 1024) {
      QByteArray raw;
      if (ReadSafeTextSnippet(target, 512 * 1024, 2048, &raw) &&
          !raw.contains('\0')) {
        const QString snippet = QString::fromUtf8(raw).trimmed();
        if (!snippet.isEmpty()) {
          QStringList lines = snippet.split('\n');
          if (lines.size() > 8) {
            lines = lines.mid(0, 8);
            lines.append(QStringLiteral("…"));
          }
          out.snippet = lines.join('\n');
        }
      }
    }
  }
  return out;
}

}  // namespace

PreviewPane::PreviewPane(IconCache* icon_cache, QWidget* parent)
    : QWidget(parent), icon_cache_(icon_cache), palette_(MakeDarkPalette()) {
  debounce_timer_.setSingleShot(true);
  debounce_timer_.setInterval(80);
  connect(&debounce_timer_, &QTimer::timeout, this,
          &PreviewPane::StartAsyncFilePreview);
  setFixedWidth(280);

  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(16, 14, 16, 14);
  layout->setSpacing(10);

  hero_visual_ = new QLabel(this);
  hero_visual_->setAlignment(Qt::AlignCenter);
  hero_visual_->setMinimumHeight(76);
  layout->addWidget(hero_visual_, 0, Qt::AlignHCenter);

  text_snippet_ = new QLabel(this);
  text_snippet_->setTextFormat(Qt::PlainText);
  text_snippet_->setWordWrap(true);
  text_snippet_->setAlignment(Qt::AlignLeft | Qt::AlignTop);
  text_snippet_->setMaximumHeight(130);
  QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
  mono.setPixelSize(11);
  text_snippet_->setFont(mono);
  text_snippet_->hide();
  layout->addWidget(text_snippet_);

  title_label_ = new QLabel(this);
  title_label_->setTextFormat(Qt::PlainText);
  title_label_->setWordWrap(true);
  title_label_->setAlignment(Qt::AlignCenter);
  layout->addWidget(title_label_);

  subtitle_label_ = new QLabel(this);
  subtitle_label_->setTextFormat(Qt::PlainText);
  subtitle_label_->setWordWrap(true);
  subtitle_label_->setAlignment(Qt::AlignCenter);
  layout->addWidget(subtitle_label_);

  warning_label_ = new QLabel(this);
  warning_label_->setWordWrap(true);
  warning_label_->setAlignment(Qt::AlignCenter);
  warning_label_->hide();
  layout->addWidget(warning_label_);

  layout->addStretch(1);

  meta_label_ = new QLabel(this);
  meta_label_->setWordWrap(true);
  meta_label_->setTextFormat(Qt::RichText);
  meta_label_->setAlignment(Qt::AlignLeft | Qt::AlignBottom);
  layout->addWidget(meta_label_);

  SetPalette(palette_);
}

PreviewPane::~PreviewPane() {
  alive_->store(false);
  debounce_timer_.stop();
}

void PreviewPane::RefreshIcon() {
  if (!current_result_.has_value() || showing_rich_preview_) {
    return;
  }
  const CatalogItem& item = current_result_->item;
  const int icon_size =
      (item.kind == ItemKind::kInstantAnswer || item.kind == ItemKind::kEmoji)
          ? 64
          : 56;
  hero_visual_->setPixmap(
      icon_cache_->GetPixmap(item.icon_name, item.title, icon_size));
}

void PreviewPane::UpdateFileMetaLabel(const QString& type_comment,
                                      const QString& size_str,
                                      const QString& modified_str,
                                      const QString& path) {
  QStringList meta_lines;
  auto add_meta = [&](const QString& key, const QString& val) {
    if (val.isEmpty()) return;
    meta_lines << QString("<b>%1:</b> %2")
                      .arg(key.toHtmlEscaped(), val.toHtmlEscaped());
  };
  add_meta(QStringLiteral("Type"), type_comment);
  add_meta(QStringLiteral("Size"), size_str);
  add_meta(QStringLiteral("Modified"), modified_str);
  add_meta(QStringLiteral("Path"), path);
  meta_label_->setText(meta_lines.join(QStringLiteral("<br>")));
}

void PreviewPane::StartAsyncFilePreview() {
  if (pending_target_.isEmpty()) return;
  const uint64_t gen = preview_gen_;
  const QString target = pending_target_;
  const bool is_dir = pending_is_dir_;
  const QString type_comment = pending_type_;
  std::shared_ptr<std::atomic<bool>> alive = alive_;

  QThreadPool::globalInstance()->start(
      [this, alive, gen, target, is_dir, type_comment]() {
        if (!alive->load()) return;
        FilePreviewData data = ReadFilePreviewSync(target, is_dir);
        QMetaObject::invokeMethod(
            this,
            [this, alive, gen, target, type_comment,
             data = std::move(data)]() mutable {
              if (!alive->load() || gen != preview_gen_) return;
              if (!data.image.isNull()) {
                hero_visual_->setPixmap(QPixmap::fromImage(data.image));
                hero_visual_->show();
                text_snippet_->hide();
                showing_rich_preview_ = true;
              } else if (!data.snippet.isEmpty()) {
                text_snippet_->setText(data.snippet);
                text_snippet_->show();
                hero_visual_->hide();
                showing_rich_preview_ = true;
              }
              if (data.valid_meta) {
                UpdateFileMetaLabel(
                    type_comment,
                    !data.is_dir ? FormatBytes(data.size) : QString(),
                    data.modified, target);
              }
            },
            Qt::QueuedConnection);
      });
}

void PreviewPane::SetPalette(const ThemePalette& palette) {
  palette_ = palette;
  title_label_->setStyleSheet(
      QString("color: %1; font-size: 15px; font-weight: 700; background: "
              "transparent;")
          .arg(Rgba(palette_.text_primary)));
  subtitle_label_->setStyleSheet(
      QString("color: %1; font-size: 12px; background: transparent;")
          .arg(Rgba(palette_.text_secondary)));
  text_snippet_->setStyleSheet(
      QString("color: %1; background: %2; border: 1px solid %3; "
              "border-radius: 8px; padding: 8px;")
          .arg(Rgba(palette_.text_primary), Rgba(palette_.hover_bg),
               Rgba(palette_.divider)));
  warning_label_->setStyleSheet(
      QString("color: %1; font-size: 11px; font-weight: 600; "
              "background: rgba(239, 68, 68, 30); border: 1px solid %1; "
              "border-radius: 7px; padding: 6px 8px;")
          .arg(Rgba(palette_.destructive_text)));
  meta_label_->setStyleSheet(
      QString("color: %1; font-size: 11px; background: transparent;")
          .arg(Rgba(palette_.text_secondary)));
  update();
}

void PreviewPane::paintEvent(QPaintEvent* /*ev*/) {
  QPainter p(this);
  p.setPen(QPen(palette_.divider, 1.0));
  p.drawLine(0, 8, 0, height() - 8);
}

void PreviewPane::SetResult(const SearchResult* result) {
  ++preview_gen_;
  debounce_timer_.stop();
  showing_rich_preview_ = false;
  pending_target_.clear();
  text_snippet_->hide();
  hero_visual_->show();
  warning_label_->hide();

  if (!result) {
    current_result_.reset();
    hero_visual_->clear();
    title_label_->clear();
    subtitle_label_->clear();
    meta_label_->clear();
    return;
  }

  current_result_ = *result;
  const CatalogItem& item = result->item;
  title_label_->setText(item.title);
  subtitle_label_->setText(item.subtitle);

  if (item.requires_confirmation) {
    warning_label_->setText("Requires confirmation (press Enter twice)");
    warning_label_->show();
  }

  QStringList meta_lines;
  auto add_meta = [&](const QString& key, const QString& val) {
    if (val.isEmpty()) return;
    meta_lines << QString("<b>%1:</b> %2")
                      .arg(key.toHtmlEscaped(), val.toHtmlEscaped());
  };

  if (item.kind == ItemKind::kInstantAnswer) {
    hero_visual_->setPixmap(
        icon_cache_->GetPixmap(item.icon_name, item.title, 64));
    title_label_->setStyleSheet(
        QString("color: %1; font-size: 24px; font-weight: 800; background: "
                "transparent;")
            .arg(Rgba(palette_.text_primary)));
    add_meta("Action", "Press Enter to copy to clipboard");
    meta_label_->setText(meta_lines.join("<br>"));
    return;
  }

  // Restore regular title style when leaving Instant Answer.
  title_label_->setStyleSheet(
      QString("color: %1; font-size: 15px; font-weight: 700; background: "
              "transparent;")
          .arg(Rgba(palette_.text_primary)));

  if (item.kind == ItemKind::kFile || item.kind == ItemKind::kDirectory) {
    const bool is_dir = (item.kind == ItemKind::kDirectory);
    hero_visual_->setPixmap(
        icon_cache_->GetPixmap(item.icon_name, item.title, 56));

    static const QMimeDatabase db;
    const QString type_comment =
        is_dir ? QStringLiteral("Folder")
               : db.mimeTypeForFile(item.target, QMimeDatabase::MatchExtension)
                     .comment();
    UpdateFileMetaLabel(type_comment, QString(), QString(), item.target);

    pending_target_ = item.target;
    pending_is_dir_ = is_dir;
    pending_type_ = type_comment;
    debounce_timer_.start();
    return;
  } else if (item.kind == ItemKind::kApplication) {
    hero_visual_->setPixmap(
        icon_cache_->GetPixmap(item.icon_name, item.title, 56));
    add_meta("Command", item.exec_argv.join(' '));
    add_meta("Desktop File", item.target);
  } else if (item.kind == ItemKind::kRunner) {
    hero_visual_->setPixmap(
        icon_cache_->GetPixmap(item.icon_name, item.title, 56));
    add_meta("Keyword", item.keywords);
    add_meta("Program", item.target);
    add_meta("Command", item.exec_argv.join(' '));
  } else if (item.kind == ItemKind::kBookmark || item.kind == ItemKind::kUrl ||
             item.kind == ItemKind::kWebSearch ||
             item.kind == ItemKind::kQuicklink) {
    hero_visual_->setPixmap(
        icon_cache_->GetPixmap(item.icon_name, item.title, 56));
    add_meta("URL", item.target);
  } else if (item.kind == ItemKind::kClipboard) {
    QString snippet = item.copy_text;
    if (snippet.size() > 1500) {
      snippet = snippet.left(1500) + QStringLiteral("…");
    }
    QStringList lines = snippet.split(u'\n');
    if (lines.size() > 12) {
      lines = lines.mid(0, 12);
      lines.append(QStringLiteral("…"));
    }
    if (!snippet.isEmpty()) {
      text_snippet_->setText(lines.join(u'\n'));
      text_snippet_->show();
      hero_visual_->hide();
    } else {
      hero_visual_->setPixmap(
          icon_cache_->GetPixmap(item.icon_name, item.title, 56));
    }
    add_meta("Length", QString("%1 chars · %2 lines")
                           .arg(item.copy_text.size())
                           .arg(item.copy_text.count(u'\n') + 1));
    add_meta("Action", "Enter to copy · Shift+Del to remove");
  } else if (item.kind == ItemKind::kEmoji) {
    hero_visual_->setPixmap(
        icon_cache_->GetPixmap(item.icon_name, item.title, 64));
    add_meta("Keywords", item.keywords);
    add_meta("Action", "Press Enter to copy to clipboard");
  } else {
    hero_visual_->setPixmap(
        icon_cache_->GetPixmap(item.icon_name, item.title, 56));
    add_meta("Kind", result->section);
  }

  meta_label_->setText(meta_lines.join("<br>"));
}

}  // namespace launchy
