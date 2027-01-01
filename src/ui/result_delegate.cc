#include "ui/result_delegate.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <QTextLayout>

#include "core/catalog_item.h"
#include "ui/icon_cache.h"
#include "ui/result_model.h"

namespace launchy {
namespace {

void DrawHighlightedTitle(QPainter* painter, const QRect& rect,
                          const QString& text, const QList<int>& positions,
                          const QFont& base_font, const QColor& base_color,
                          const QColor& accent_color) {
  QFontMetrics fm(base_font);
  const QString display_text =
      fm.elidedText(text, Qt::ElideRight, rect.width());
  const int max_hl =
      (display_text == text)
          ? static_cast<int>(display_text.size())
          : std::max(0, static_cast<int>(display_text.size()) - 1);

  QSet<int> match_set;
  for (int p : positions) {
    if (p >= 0 && p < max_hl) {
      match_set.insert(p);
    }
  }

  QFont bold_font = base_font;
  bold_font.setBold(true);

  QTextLayout layout(display_text, base_font);
  QList<QTextLayout::FormatRange> formats;
  for (int i = 0; i < max_hl; ++i) {
    if (match_set.contains(i)) {
      QTextLayout::FormatRange range;
      range.start = i;
      range.length = 1;
      range.format.setFont(bold_font);
      range.format.setForeground(accent_color);
      formats.append(range);
    }
  }
  layout.setFormats(formats);

  layout.beginLayout();
  QTextLine line = layout.createLine();
  if (line.isValid()) {
    line.setLineWidth(rect.width());
  }
  layout.endLayout();

  const int y_offset = rect.top() + (rect.height() - fm.height()) / 2;

  painter->save();
  painter->setPen(base_color);
  painter->setClipRect(rect);
  layout.draw(painter, QPointF(rect.left(), y_offset));
  painter->restore();
}

}  // namespace

ResultDelegate::ResultDelegate(IconCache* icon_cache, QObject* parent)
    : QStyledItemDelegate(parent),
      icon_cache_(icon_cache),
      palette_(MakeDarkPalette()) {}

QSize ResultDelegate::sizeHint(const QStyleOptionViewItem& option,
                               const QModelIndex& index) const {
  const int width = option.rect.width() > 0 ? option.rect.width() : 640;
  auto row_kind = static_cast<ResultModel::RowKind>(
      index.data(ResultModel::kRowKindRole).toInt());
  if (row_kind == ResultModel::RowKind::kSectionHeader) {
    return QSize(width, 24);
  }
  if (row_kind == ResultModel::RowKind::kAction) {
    return QSize(width, 42);
  }
  auto item_kind =
      static_cast<ItemKind>(index.data(ResultModel::kItemKindRole).toInt());
  if (item_kind == ItemKind::kInstantAnswer) {
    return QSize(width, 60);
  }
  return QSize(width, show_paths_ ? 50 : 40);
}

void ResultDelegate::paint(QPainter* painter,
                           const QStyleOptionViewItem& option,
                           const QModelIndex& index) const {
  painter->save();
  painter->setRenderHint(QPainter::Antialiasing);

  auto row_kind = static_cast<ResultModel::RowKind>(
      index.data(ResultModel::kRowKindRole).toInt());
  const bool selected = (option.state & QStyle::State_Selected) != 0;
  const bool hovered = (option.state & QStyle::State_MouseOver) != 0;

  const QColor& text_primary = palette_.text_primary;
  const QColor& text_muted = palette_.text_secondary;
  const QColor& accent_color = palette_.text_accent;
  const QColor& sel_bg = palette_.selection_bg;
  const QColor& sel_border = palette_.selection_border;
  const QColor& hover_bg = palette_.hover_bg;
  const QColor& badge_bg = palette_.row_badge_bg;

  if (row_kind == ResultModel::RowKind::kSectionHeader) {
    QString header = index.data(ResultModel::kSectionTitleRole).toString();
    QFont f = painter->font();
    f.setPixelSize(11);
    f.setBold(true);
    painter->setFont(f);
    painter->setPen(text_muted);
    QRect r = option.rect.adjusted(14, 4, -14, 0);
    painter->drawText(r, Qt::AlignVCenter | Qt::AlignLeft, header.toUpper());
    painter->restore();
    return;
  }

  const bool is_answer =
      (row_kind == ResultModel::RowKind::kResult &&
       static_cast<ItemKind>(index.data(ResultModel::kItemKindRole).toInt()) ==
           ItemKind::kInstantAnswer);

  QRect card_rect = option.rect.adjusted(6, 2, -6, -2);
  if (selected || hovered || is_answer) {
    QPainterPath path;
    path.addRoundedRect(QRectF(card_rect), 9.0, 9.0);
    if (selected) {
      painter->fillPath(path, sel_bg);
      painter->setPen(QPen(sel_border, 1.0));
      painter->drawPath(path);
    } else if (is_answer) {
      painter->fillPath(path, palette_.answer_card_bg);
      painter->setPen(QPen(palette_.answer_card_border, 1.0));
      painter->drawPath(path);
    } else {
      painter->fillPath(path, hover_bg);
    }
  }

  if (row_kind == ResultModel::RowKind::kAction) {
    const QString label = index.data(ResultModel::kTitleRole).toString();
    const QString hint = index.data(ResultModel::kShortcutHintRole).toString();
    const bool destructive =
        index.data(ResultModel::kIsDestructiveRole).toBool();

    QFont f = painter->font();
    f.setPixelSize(14);
    f.setWeight(QFont::Medium);
    painter->setFont(f);
    painter->setPen(destructive ? palette_.destructive_text : text_primary);
    painter->drawText(card_rect.adjusted(14, 0, -90, 0),
                      Qt::AlignVCenter | Qt::AlignLeft, label);

    if (!hint.isEmpty()) {
      QFont hf = painter->font();
      hf.setPixelSize(11);
      painter->setFont(hf);
      painter->setPen(text_muted);
      painter->drawText(card_rect.adjusted(0, 0, -14, 0),
                        Qt::AlignVCenter | Qt::AlignRight, hint);
    }
    painter->restore();
    return;
  }

  // Standard result or Instant Answer row.
  const QString title = index.data(ResultModel::kTitleRole).toString();
  const QString raw_subtitle =
      index.data(ResultModel::kSubtitleRole).toString();
  const QString subtitle =
      (show_paths_ || is_answer) ? raw_subtitle : QString();
  const QString icon_name = index.data(ResultModel::kIconNameRole).toString();
  const QString badge = index.data(ResultModel::kBadgeTextRole).toString();
  const QList<int> match_positions =
      index.data(ResultModel::kMatchPositionsRole).value<QList<int>>();

  const int icon_size = is_answer ? 36 : (show_paths_ ? 32 : 26);
  const QRect icon_rect(card_rect.left() + 10,
                        card_rect.top() + (card_rect.height() - icon_size) / 2,
                        icon_size, icon_size);
  if (icon_cache_) {
    QPixmap pm = icon_cache_->GetPixmap(icon_name, title, icon_size);
    painter->drawPixmap(icon_rect, pm);
  }

  int badge_w = 0;
  if (!badge.isEmpty()) {
    QFont bf = painter->font();
    bf.setPixelSize(11);
    QFontMetrics bfm(bf);
    badge_w = bfm.horizontalAdvance(badge) + 18;
    const QRect badge_rect(card_rect.right() - badge_w - 10,
                           card_rect.top() + (card_rect.height() - 22) / 2,
                           badge_w, 22);
    QPainterPath bp;
    bp.addRoundedRect(QRectF(badge_rect), 6.0, 6.0);
    painter->fillPath(bp, badge_bg);
    painter->setFont(bf);
    painter->setPen(text_muted);
    painter->drawText(badge_rect, Qt::AlignCenter, badge);
  }

  const int text_left = icon_rect.right() + 12;
  const int text_right = card_rect.right() - (badge_w > 0 ? badge_w + 18 : 12);
  const int text_width = std::max(40, text_right - text_left);

  QFont title_font = painter->font();
  title_font.setPixelSize(is_answer ? 20 : 15);
  title_font.setWeight(is_answer ? QFont::Bold : QFont::DemiBold);

  QFont sub_font = painter->font();
  sub_font.setPixelSize(12);

  if (subtitle.isEmpty()) {
    QRect tr(text_left, card_rect.top(), text_width, card_rect.height());
    DrawHighlightedTitle(painter, tr, title, match_positions, title_font,
                         text_primary, accent_color);
  } else {
    const int title_h = is_answer ? 28 : 22;
    const int sub_h = 16;
    const int total_h = title_h + sub_h;
    const int top_y = card_rect.top() + (card_rect.height() - total_h) / 2;

    QRect tr(text_left, top_y, text_width, title_h);
    DrawHighlightedTitle(painter, tr, title, match_positions, title_font,
                         text_primary, accent_color);

    QRect sr(text_left, top_y + title_h, text_width, sub_h);
    painter->setFont(sub_font);
    painter->setPen(text_muted);
    QFontMetrics sfm(sub_font);
    QString elided_sub = sfm.elidedText(subtitle, Qt::ElideMiddle, text_width);
    painter->drawText(sr, Qt::AlignVCenter | Qt::AlignLeft, elided_sub);
  }

  painter->restore();
}

}  // namespace launchy
