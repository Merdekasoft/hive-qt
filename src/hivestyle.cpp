#include "hivestyle.h"

#include <QApplication>
#include <QFontMetrics>
#include <QIcon>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QStyleFactory>
#include <QStyleOptionMenuItem>

namespace {

// ---- Ukuran (px logis) -----------------------------------------------------
constexpr int kItemHeight      = 28;  // tinggi baris item
constexpr int kSeparatorHeight = 9;   // tinggi baris separator
constexpr int kPanelWidth      = 1;   // tebal border menu
constexpr int kMenuMargin      = 4;   // jarak panel -> item (kiri/kanan/atas/bawah)
constexpr int kItemPadLeft     = 10;
constexpr int kItemPadRight    = 12;
constexpr int kIconSize        = 16;
constexpr int kIconTextGap     = 10;
constexpr int kShortcutGap     = 24;  // jarak teks -> shortcut
constexpr int kArrowWidth      = 16;  // area panah submenu
constexpr int kMinItemWidth    = 170;

// ---- Warna (selalu dari QPalette, aman untuk tema terang & gelap) ----------
QColor withAlpha(QColor color, int alpha)
{
    color.setAlpha(alpha);
    return color;
}

QColor panelColor(const QPalette &palette)
{
    return palette.color(QPalette::Active, QPalette::Base);
}

QColor borderColor(const QPalette &palette)
{
    // Text dengan alpha 64: cukup tegas di terang maupun gelap tanpa menjadi
    // garis hitam/putih yang menonjol di atas bayangan KWin. Warna hasil
    // komposit dengan Base dibuat opaque supaya garis border tidak tembus
    // pandang dan tidak memunculkan halo tipis di tepi luar menu.
    const QColor panel = panelColor(palette);
    QColor border = palette.color(QPalette::Active, QPalette::Text);
    const int alpha = 64;
    const int inverse = 255 - alpha;
    border = QColor((border.red() * alpha + panel.red() * inverse + 127) / 255,
                    (border.green() * alpha + panel.green() * inverse + 127) / 255,
                    (border.blue() * alpha + panel.blue() * inverse + 127) / 255,
                    255);
    return border;
}

QColor hoverColor(const QPalette &palette)
{
    return withAlpha(palette.color(QPalette::Active, QPalette::Highlight), 46);
}

QColor separatorColor(const QPalette &palette)
{
    return withAlpha(palette.color(QPalette::Active, QPalette::Text), 28);
}

QFont menuItemFont(const QStyleOptionMenuItem *item)
{
    QFont font = item->font;
    if (item->menuItemType == QStyleOptionMenuItem::DefaultItem)
        font.setBold(true);
    return font;
}

QString stripMnemonic(const QString &text)
{
    QString out;
    out.reserve(text.size());
    for (int i = 0; i < text.size(); ++i) {
        if (text.at(i) == QLatin1Char('&')) {
            if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('&')) {
                out += QLatin1Char('&');
                ++i;
            }
            continue;
        }
        out += text.at(i);
    }
    return out;
}

void drawCheckMark(QPainter *painter, const QRectF &box, bool radio, const QColor &color)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    if (radio) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(color);
        painter->drawEllipse(box.center(), 3.0, 3.0);
    } else {
        QPen pen(color, 1.8);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);

        const QPointF c = box.center();
        QPainterPath tick;
        tick.moveTo(c.x() - 4.2, c.y() + 0.2);
        tick.lineTo(c.x() - 1.2, c.y() + 3.2);
        tick.lineTo(c.x() + 4.2, c.y() - 3.2);
        painter->drawPath(tick);
    }

    painter->restore();
}

void drawCheckBadge(QPainter *painter, const QRectF &iconRect, bool radio,
                    const QColor &accent, const QColor &onAccent, const QColor &panel)
{
    const qreal d = 11.0;
    const QRectF badge(iconRect.right() - d + 3.0, iconRect.bottom() - d + 3.0, d, d);

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    // Ring tipis berwarna panel memisahkan badge dari ikon yang ramai.
    painter->setPen(QPen(panel, 1.5));
    painter->setBrush(accent);
    painter->drawEllipse(badge);

    if (radio) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(onAccent);
        painter->drawEllipse(badge.center(), 2.0, 2.0);
    } else {
        const QPointF c = badge.center();
        QPen pen(onAccent, 1.5);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        QPainterPath tick;
        tick.moveTo(c.x() - 2.8, c.y() + 0.1);
        tick.lineTo(c.x() - 0.7, c.y() + 2.2);
        tick.lineTo(c.x() + 3.0, c.y() - 2.2);
        painter->drawPath(tick);
    }

    painter->restore();
}

} // namespace

// =============================================================================

HiveStyle::HiveStyle(const QString &baseStyleName)
    : QProxyStyle(baseStyleName.isEmpty() ? nullptr : QStyleFactory::create(baseStyleName))
{
}

HiveStyle::HiveStyle(QStyle *baseStyle)
    : QProxyStyle(baseStyle)
{
}

void HiveStyle::install()
{
    if (qApp && qApp->property("_hiveStyleInstalled").toBool())
        return;

    const QString current = QApplication::style() ? QApplication::style()->name() : QString();

    // Pastikan selalu ada base style konkret. Kalau nama style saat ini tidak
    // dikenal QStyleFactory, pakai style pertama yang tersedia agar menu tetap
    // memakai jalur gambar HiveStyle.
    QStyle *base = current.isEmpty() ? nullptr : QStyleFactory::create(current);
    if (!base) {
        const QStringList keys = QStyleFactory::keys();
        for (const QString &key : keys) {
            base = QStyleFactory::create(key);
            if (base)
                break;
        }
    }

    QApplication::setStyle(base ? new HiveStyle(base) : new HiveStyle());
    if (qApp)
        qApp->setProperty("_hiveStyleInstalled", true);
}

void HiveStyle::polish(QWidget *widget)
{
    QProxyStyle::polish(widget);

    if (qobject_cast<QMenu *>(widget)) {
        // Tanpa alpha channel, sudut membulat digambar di atas latar persegi.
        widget->setAttribute(Qt::WA_TranslucentBackground, true);
        widget->setAttribute(Qt::WA_NoSystemBackground, true);
        widget->setAutoFillBackground(false);
    }
}

void HiveStyle::unpolish(QWidget *widget)
{
    if (qobject_cast<QMenu *>(widget)) {
        widget->setAttribute(Qt::WA_TranslucentBackground, false);
        widget->setAttribute(Qt::WA_NoSystemBackground, false);
    }
    QProxyStyle::unpolish(widget);
}

// -----------------------------------------------------------------------------

int HiveStyle::pixelMetric(PixelMetric metric, const QStyleOption *option,
                           const QWidget *widget) const
{
    switch (metric) {
    case PM_MenuPanelWidth:
        return kPanelWidth;
    case PM_MenuHMargin:
    case PM_MenuVMargin:
        return kMenuMargin;
    case PM_SmallIconSize:
        return qobject_cast<const QMenu *>(widget)
                   ? kIconSize
                   : QProxyStyle::pixelMetric(metric, option, widget);
    default:
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
}

int HiveStyle::styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget,
                         QStyleHintReturn *returnData) const
{
    switch (hint) {
    case SH_Menu_Mask:
        return 0;  // jangan pakai mask kasar; tepi membulat digambar anti-alias
    case SH_Menu_MouseTracking:
        return 1;
    case SH_Menu_SubMenuPopupDelay:
        return 150;
    default:
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }
}

QSize HiveStyle::sizeFromContents(ContentsType type, const QStyleOption *option,
                                  const QSize &contentsSize, const QWidget *widget) const
{
    if (type != CT_MenuItem)
        return QProxyStyle::sizeFromContents(type, option, contentsSize, widget);

    const auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(option);
    if (!item)
        return QProxyStyle::sizeFromContents(type, option, contentsSize, widget);

    if (item->menuItemType == QStyleOptionMenuItem::Separator)
        return QSize(contentsSize.width(), kSeparatorHeight);

    const QFontMetrics fm(menuItemFont(item));
    const QString label = stripMnemonic(item->text.section(QLatin1Char('\t'), 0, 0));
    const QString shortcut = item->text.section(QLatin1Char('\t'), 1);

    int width = kItemPadLeft + kIconSize + kIconTextGap
              + fm.horizontalAdvance(label) + kItemPadRight;
    if (!shortcut.isEmpty())
        width += kShortcutGap + fm.horizontalAdvance(shortcut);
    if (item->menuItemType == QStyleOptionMenuItem::SubMenu)
        width += kArrowWidth;

    return QSize(qMax(width, kMinItemWidth), kItemHeight);
}

// -----------------------------------------------------------------------------

void HiveStyle::drawPrimitive(PrimitiveElement element, const QStyleOption *option,
                              QPainter *painter, const QWidget *widget) const
{
    switch (element) {
    case PE_PanelMenu: {
        // Satu-satunya tempat panel + border menu digambar.
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        // Pastikan sudut di luar path benar-benar transparan, bukan sisa frame
        // bawaan style atau background widget.
        painter->setCompositionMode(QPainter::CompositionMode_Source);
        painter->fillRect(option->rect, Qt::transparent);
        painter->setCompositionMode(QPainter::CompositionMode_SourceOver);

        const qreal half = kPanelWidth / 2.0;
        const QRectF rect = QRectF(option->rect).adjusted(half, half, -half, -half);
        const qreal radius = qMax<qreal>(0.0, kMenuRadius - half);

        painter->setPen(QPen(borderColor(option->palette), kPanelWidth));
        painter->setBrush(panelColor(option->palette));
        painter->drawRoundedRect(rect, radius, radius);
        painter->restore();
        return;
    }
    case PE_FrameMenu:
        // Sengaja kosong. Border sudah digambar di PE_PanelMenu; frame kedua
        // inilah yang membuat sudut terlihat ganda.
        return;
    default:
        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }
}

void HiveStyle::drawControl(ControlElement element, const QStyleOption *option,
                            QPainter *painter, const QWidget *widget) const
{
    if (element == CE_MenuEmptyArea)
        return;  // area kosong tidak boleh menimpa sudut membulat

    if (element != CE_MenuItem) {
        QProxyStyle::drawControl(element, option, painter, widget);
        return;
    }

    const auto *item = qstyleoption_cast<const QStyleOptionMenuItem *>(option);
    if (!item)
        return;

    const QRect rect = item->rect;
    const QPalette &palette = item->palette;
    const bool rtl = item->direction == Qt::RightToLeft;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    // ---- Separator ----------------------------------------------------------
    if (item->menuItemType == QStyleOptionMenuItem::Separator) {
        const int y = rect.center().y();
        painter->setPen(QPen(separatorColor(palette), 1));
        painter->drawLine(rect.left() + 6, y, rect.right() - 6, y);
        painter->restore();
        return;
    }

    if (item->menuItemType == QStyleOptionMenuItem::EmptyArea) {
        painter->restore();
        return;
    }

    const bool enabled = item->state & State_Enabled;
    const bool selected = (item->state & State_Selected) && enabled;
    const QColor textColor =
        palette.color(enabled ? QPalette::Active : QPalette::Disabled, QPalette::Text);

    // ---- Latar hover --------------------------------------------------------
    if (selected) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(hoverColor(palette));
        painter->drawRoundedRect(QRectF(rect), kItemRadius, kItemRadius);
    }

    // ---- Kolom ikon / centang ----------------------------------------------
    const QRect iconRect = visualRect(
        item->direction, rect,
        QRect(rect.left() + kItemPadLeft,
              rect.center().y() - kIconSize / 2 + 1,
              kIconSize, kIconSize));

    const bool checkable = item->checkType != QStyleOptionMenuItem::NotCheckable;
    const bool checked = checkable && item->checked;
    const bool radio = item->checkType == QStyleOptionMenuItem::Exclusive;
    const QColor accent = palette.color(QPalette::Active, QPalette::Highlight);
    const QColor onAccent = palette.color(QPalette::Active, QPalette::HighlightedText);
    const QColor checkColor = selected ? textColor : accent;

    if (!item->icon.isNull()) {
        const QIcon::Mode mode = !enabled ? QIcon::Disabled
                                          : (selected ? QIcon::Active : QIcon::Normal);
        const qreal dpr = widget ? widget->devicePixelRatioF() : 1.0;
        const QPixmap pixmap = item->icon.pixmap(QSize(kIconSize, kIconSize), dpr, mode,
                                                 checked ? QIcon::On : QIcon::Off);
        painter->drawPixmap(iconRect, pixmap);

        if (checked) {
            drawCheckBadge(painter, QRectF(iconRect), radio, accent, onAccent,
                           panelColor(palette));
        }
    } else if (checked) {
        drawCheckMark(painter, QRectF(iconRect), radio, checkColor);
    }

    // ---- Teks & shortcut ----------------------------------------------------
    const QFont font = menuItemFont(item);
    const QFontMetrics fm(font);

    const int textLeft = rect.left() + kItemPadLeft + kIconSize + kIconTextGap;
    int textRight = rect.right() - kItemPadRight;
    const bool hasArrow = item->menuItemType == QStyleOptionMenuItem::SubMenu;
    if (hasArrow)
        textRight -= kArrowWidth;

    const QString label = item->text.section(QLatin1Char('\t'), 0, 0);
    const QString shortcut = item->text.section(QLatin1Char('\t'), 1);

    painter->setFont(font);

    if (!shortcut.isEmpty()) {
        const int shortcutWidth = fm.horizontalAdvance(shortcut);
        const QRect shortcutRect = visualRect(
            item->direction, rect,
            QRect(textRight - shortcutWidth, rect.top(), shortcutWidth, rect.height()));

        painter->setPen(withAlpha(textColor, enabled ? 150 : 180));
        painter->drawText(shortcutRect,
                          (rtl ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter
                              | Qt::TextSingleLine | Qt::TextDontClip,
                          shortcut);
        textRight -= shortcutWidth + kShortcutGap;
    }

    const QRect textRect = visualRect(
        item->direction, rect,
        QRect(textLeft, rect.top(), qMax(0, textRight - textLeft), rect.height()));

    int flags = Qt::AlignVCenter | Qt::TextSingleLine | Qt::TextDontClip;
    flags |= rtl ? Qt::AlignRight : Qt::AlignLeft;
    flags |= QProxyStyle::styleHint(SH_UnderlineShortcut, option, widget)
                 ? Qt::TextShowMnemonic
                 : Qt::TextHideMnemonic;

    QProxyStyle::drawItemText(
        painter, textRect, flags, palette, enabled,
        fm.elidedText(label, Qt::ElideRight, textRect.width(), Qt::TextShowMnemonic),
        QPalette::Text);

    // ---- Panah submenu (chevron) -------------------------------------------
    if (hasArrow) {
        const QRect arrowRect = visualRect(
            item->direction, rect,
            QRect(rect.right() - kItemPadRight - 8, rect.top(), 8, rect.height()));
        const QPointF center = QRectF(arrowRect).center();
        const qreal direction = rtl ? -1.0 : 1.0;

        QPen pen(withAlpha(textColor, enabled ? 170 : 255), 1.5);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);

        QPainterPath chevron;
        chevron.moveTo(center.x() - 2.0 * direction, center.y() - 4.0);
        chevron.lineTo(center.x() + 2.5 * direction, center.y());
        chevron.lineTo(center.x() - 2.0 * direction, center.y() + 4.0);
        painter->drawPath(chevron);
    }

    painter->restore();
}
