#include "trafficlights.h"

#include <QAbstractButton>
#include <QHBoxLayout>
#include <QIcon>
#include <QPainter>
#include <QPaintEvent>
#include <QPixmap>

namespace {

enum class Glyph { Minimize, Maximize, Restore, Close };

// Ikon tombol jendela diambil dari tema ikon (Breeze), sama seperti bMusic.
QIcon themeTitleButton(Glyph glyph)
{
    switch (glyph) {
    case Glyph::Minimize:
        return QIcon::fromTheme(QStringLiteral("window-minimize"));
    case Glyph::Maximize:
        return QIcon::fromTheme(QStringLiteral("window-maximize"));
    case Glyph::Restore:
        return QIcon::fromTheme(QStringLiteral("window-restore"));
    case Glyph::Close:
        return QIcon::fromTheme(QStringLiteral("window-close"));
    }
    return {};
}

QPixmap tintedWhite(const QPixmap &src)
{
    QPixmap out = src;
    QPainter p(&out);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(out.rect(), Qt::white);
    return out;
}

// Cadangan bila tema tidak menyediakan ikon: bentuk yang sama dengan glyph bMusic.
void paintGlyph(QPainter &p, Glyph glyph, const QRectF &r, const QColor &c)
{
    p.save();
    p.translate(r.topLeft());
    const qreal s = r.width() / 24.0;
    p.scale(s, s);
    switch (glyph) {
    case Glyph::Minimize:
        p.setPen(QPen(c, 2.0, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawLine(QPointF(5.0, 12.0), QPointF(19.0, 12.0));
        break;
    case Glyph::Maximize:
        p.setPen(QPen(c, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(5.5, 5.5, 13.0, 13.0));
        break;
    case Glyph::Restore:
        p.setPen(QPen(c, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(4.5, 7.5, 12.0, 12.0));
        p.drawRect(QRectF(7.5, 4.5, 12.0, 12.0));
        break;
    case Glyph::Close:
        p.setPen(QPen(c, 2.0, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawLine(QPointF(6.0, 6.0), QPointF(18.0, 18.0));
        p.drawLine(QPointF(18.0, 6.0), QPointF(6.0, 18.0));
        break;
    }
    p.restore();
}

class WindowButton : public QAbstractButton {
public:
    explicit WindowButton(Glyph glyph, QWidget *parent = nullptr)
        : QAbstractButton(parent), m_glyph(glyph)
    {
        setFixedSize(22, 22);
        setFocusPolicy(Qt::NoFocus);
    }

    void setGlyph(Glyph glyph)
    {
        if (m_glyph == glyph)
            return;
        m_glyph = glyph;
        update();
    }

protected:
    void enterEvent(QEnterEvent *e) override
    {
        m_hover = true;
        update();
        QAbstractButton::enterEvent(e);
    }

    void leaveEvent(QEvent *e) override
    {
        m_hover = false;
        update();
        QAbstractButton::leaveEvent(e);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const bool closing = m_glyph == Glyph::Close;
        const bool hot = m_hover || isDown();

        QColor bg, border;
        if (closing) {
            if (isDown()) { bg = QColor(0xc0, 0x39, 0x2b); border = QColor(0xa9, 0x32, 0x26); }
            else if (m_hover) { bg = QColor(0xda, 0x44, 0x53); border = QColor(0xc0, 0x39, 0x2b); }
            else { bg = QColor(0xf7, 0xf8, 0xfa); border = QColor(0xc6, 0xcc, 0xd4); }
        } else {
            if (isDown()) { bg = QColor(0xdc, 0xe2, 0xe9); border = QColor(0x9a, 0xa4, 0xb2); }
            else if (m_hover) { bg = QColor(0xe8, 0xec, 0xf1); border = QColor(0xae, 0xb7, 0xc2); }
            else { bg = QColor(0xf7, 0xf8, 0xfa); border = QColor(0xc6, 0xcc, 0xd4); }
        }
        p.setPen(QPen(border, 1.0));
        p.setBrush(bg);
        p.drawEllipse(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5));

        const bool whiteIcon = closing && hot;
        const QColor iconColor = whiteIcon ? QColor(Qt::white)
                                           : (m_hover ? QColor(0x1e, 0x24, 0x2b)
                                                      : QColor(0x3b, 0x40, 0x48));
        const QIcon themed = themeTitleButton(m_glyph);
        const qreal dpr = p.device()->devicePixelRatioF();
        QPixmap icon = themed.pixmap(QSize(10, 10), dpr, QIcon::Normal, QIcon::Off);
        if (!icon.isNull()) {
            if (whiteIcon) {
                icon = tintedWhite(icon);
            } else {
                QPixmap tinted = icon;
                {
                    QPainter tp(&tinted);
                    tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
                    tp.fillRect(tinted.rect(), iconColor);
                }
                icon = tinted;
            }
            QRectF target(QPointF(0, 0), QSizeF(icon.width(), icon.height()) / dpr);
            target.moveCenter(QRectF(rect()).center());
            p.drawPixmap(target.topLeft(), icon);
        } else {
            paintGlyph(p, m_glyph,
                       QRectF((width() - 10) / 2.0, (height() - 10) / 2.0, 10, 10), iconColor);
        }
    }

private:
    Glyph m_glyph;
    bool m_hover = false;
};

}  // namespace

TrafficLights::TrafficLights(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    auto *minimizeButton = new WindowButton(Glyph::Minimize, this);
    minimizeButton->setToolTip(tr("Minimize"));
    minimizeButton->setAccessibleName(tr("Minimize"));
    m_zoomButton = new WindowButton(Glyph::Maximize, this);
    m_zoomButton->setObjectName(QStringLiteral("zoomButton"));
    m_zoomButton->setToolTip(tr("Maximize"));
    m_zoomButton->setAccessibleName(tr("Maximize"));
    auto *closeButton = new WindowButton(Glyph::Close, this);
    closeButton->setToolTip(tr("Close"));
    closeButton->setAccessibleName(tr("Close"));

    layout->addWidget(minimizeButton);
    layout->addWidget(m_zoomButton);
    layout->addWidget(closeButton);

    connect(minimizeButton, &QAbstractButton::clicked, this, &TrafficLights::minimizeClicked);
    connect(m_zoomButton, &QAbstractButton::clicked, this, &TrafficLights::zoomClicked);
    connect(closeButton, &QAbstractButton::clicked, this, &TrafficLights::closeClicked);
}

void TrafficLights::setMaximized(bool maximized)
{
    if (m_maximized == maximized)
        return;
    m_maximized = maximized;
    if (!m_zoomButton)
        return;

    auto *btn = dynamic_cast<WindowButton *>(m_zoomButton);
    if (btn)
        btn->setGlyph(maximized ? Glyph::Restore : Glyph::Maximize);

    const QString label = maximized ? tr("Restore") : tr("Maximize");
    m_zoomButton->setToolTip(label);
    m_zoomButton->setAccessibleName(label);
}
