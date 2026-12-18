#include "folderdropanimator.h"
#include "directorymodel.h"
#include "fileoperations.h"

#include <QAbstractItemView>
#include <QAbstractAnimation>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QIcon>
#include <QLinearGradient>
#include <QListView>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QSvgRenderer>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QTableView>
#include <QVariantAnimation>

FolderDropAnimator::FolderDropAnimator(QAbstractItemView *view)
    : QObject(view)
    , m_view(view)
    , m_animation(new QVariantAnimation(this))
{
    m_animation->setStartValue(0.0);
    m_animation->setEndValue(0.0);
    connect(m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_progress = value.toReal();
        updateRepaint();
    });
    connect(m_animation, &QVariantAnimation::finished, this, [this]() {
        if (m_progress <= 0.001) {
            m_progress = 0.0;
            m_target = 0.0;
            m_index = QPersistentModelIndex();
            updateRepaint();
        }
    });

    if (m_view) {
        m_view->installEventFilter(this);
        m_view->viewport()->installEventFilter(this);
    }
}

FolderDropAnimator::~FolderDropAnimator() = default;

void FolderDropAnimator::releaseDrop()
{
    m_heldAfterDrop = false;
    animateTo(0.0);
}

QPoint FolderDropAnimator::viewportPosition(QObject *watched, const QPoint &pos) const
{
    if (!m_view)
        return pos;
    if (watched == m_view && watched != m_view->viewport())
        return m_view->viewport()->mapFrom(m_view, pos);
    return pos;
}

bool FolderDropAnimator::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_view)
        return QObject::eventFilter(watched, event);

    switch (event->type()) {
    case QEvent::DragEnter:
    case QEvent::DragMove: {
        auto *dragEvent = static_cast<QDragMoveEvent *>(event);
        if (event->type() == QEvent::DragEnter)
            m_heldAfterDrop = false;
        if (!dragEvent->mimeData() || !dragEvent->mimeData()->hasUrls()) {
            animateTo(0.0);
            break;
        }
        updateHover(viewportPosition(watched, dragEvent->position().toPoint()),
                    dragEvent->mimeData());
        break;
    }
    case QEvent::DragLeave:
        // Setelah Drop, sebagian platform tetap mengirim DragLeave. Jangan
        // tutup folder di sini kalau animasi sedang ditahan untuk menu drop.
        if (!m_heldAfterDrop)
            animateTo(0.0);
        break;
    case QEvent::Drop:
        // Biarkan folder tetap terbuka: menu drop akan tampil di atasnya dan
        // pemilik view memanggil releaseDrop() saat menu sudah selesai.
        if (m_index.isValid())
            m_heldAfterDrop = true;
        else
            animateTo(0.0);
        break;
    default:
        break;
    }

    return QObject::eventFilter(watched, event);
}

void FolderDropAnimator::updateHover(const QPoint &viewportPos, const QMimeData *mime)
{
    QModelIndex index = m_view->indexAt(viewportPos);
    bool isFolder = index.isValid() && index.data(DirectoryModel::IsDirRole).toBool();
    QUrl target;

    if (isFolder) {
        // Di ListView/QTableView, selalu pakai sel kolom pertama agar animasi
        // berada di kolom yang menampilkan ikon.
        if (qobject_cast<QTableView *>(m_view))
            index = index.sibling(index.row(), 0);

        // Jangan animasikan folder yang sedang di-drag ke dirinya sendiri.
        target = index.data(DirectoryModel::UrlRole).toUrl();
        for (const QUrl &url : mime->urls()) {
            if (url == target) {
                isFolder = false;
                break;
            }
        }
    }

    if (!isFolder) {
        animateTo(0.0);
        return;
    }

    if (m_index.isValid() && m_index == index) {
        if (m_target < 0.999)
            animateTo(1.0);
        else
            updateRepaint();  // posisi bisa bergeser saat auto-scroll
        return;
    }

    setEmbossResource(target);
    m_index = QPersistentModelIndex(index);
    m_progress = 0.0;
    m_target = 0.0;
    m_animation->stop();
    updateRepaint();
    animateTo(1.0);
}

void FolderDropAnimator::setEmbossResource(const QUrl &folderUrl)
{
    const QString resource = Fs::standardFolderIconResource(folderUrl);
    if (resource == m_embossResource)
        return;

    m_embossResource = resource;
    delete m_embossRenderer;
    m_embossRenderer = nullptr;

    if (resource.isEmpty())
        return;

    auto *renderer = new QSvgRenderer(resource, this);
    if (renderer->isValid())
        m_embossRenderer = renderer;
    else
        renderer->deleteLater();
}

void FolderDropAnimator::animateTo(qreal target)
{
    const qreal bounded = qBound(0.0, target, 1.0);

    // DragMove datang sangat sering; jangan me-restart animasi yang sedang
    // menuju target yang sama.
    if (m_animation->state() == QAbstractAnimation::Running
        && qAbs(m_target - bounded) < 0.001) {
        return;
    }

    if (bounded <= 0.001 && m_progress <= 0.001) {
        m_target = 0.0;
        if (m_index.isValid()) {
            m_index = QPersistentModelIndex();
            updateRepaint();
        }
        return;
    }

    m_target = bounded;
    m_animation->stop();
    m_animation->setEasingCurve(QEasingCurve::OutCubic);
    // Membuka sedikit lebih lambat supaya perubahan flap terlihat jelas.
    m_animation->setDuration(bounded > m_progress ? 210 : 150);
    m_animation->setStartValue(m_progress);
    m_animation->setEndValue(bounded);
    m_animation->start();
}

void FolderDropAnimator::updateRepaint()
{
    if (!m_view)
        return;

    QRect current;
    if (m_index.isValid())
        current = m_view->visualRect(m_index);

    const QRect dirty = m_lastRect.united(current);
    m_lastRect = current;
    if (!dirty.isEmpty())
        m_view->viewport()->update(dirty.adjusted(-8, -8, 8, 8));
}

QRect FolderDropAnimator::decorationRect(const QModelIndex &index) const
{
    if (!m_view || !index.isValid())
        return QRect();

    const QRect itemRect = m_view->visualRect(index);
    if (itemRect.isEmpty())
        return QRect();

    QStyleOptionViewItem option;
    option.initFrom(m_view);
    option.rect = itemRect;
    option.widget = m_view;
    option.decorationSize = m_view->iconSize();
    option.features = QStyleOptionViewItem::HasDecoration;
    option.icon = index.data(Qt::DecorationRole).value<QIcon>();

    if (auto *list = qobject_cast<QListView *>(m_view)) {
        const bool iconMode = list->viewMode() == QListView::IconMode;
        option.decorationPosition = iconMode ? QStyleOptionViewItem::Top
                                             : QStyleOptionViewItem::Left;
        // Samakan dengan delegate IconView/Gallery (ikon di tengah kolom).
        // Tanpa ini ikon animasi bergeser beberapa piksel ke kiri.
        if (iconMode)
            option.decorationAlignment = Qt::AlignHCenter | Qt::AlignTop;
    } else {
        option.decorationPosition = QStyleOptionViewItem::Left;
    }

    QRect rect = m_view->style()->subElementRect(QStyle::SE_ItemViewItemDecoration,
                                                 &option, m_view);
    if (rect.isEmpty()) {
        const QSize iconSize = m_view->iconSize();
        rect = QRect(itemRect.left() + (itemRect.width() - iconSize.width()) / 2,
                     itemRect.top() + 4, iconSize.width(), iconSize.height());
    }
    return rect;
}

void FolderDropAnimator::paint(QPainter *painter)
{
    if (!painter || !m_view || !m_index.isValid() || m_progress <= 0.001)
        return;

    const QRect rect = decorationRect(m_index);
    if (rect.isEmpty())
        return;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    FolderArtwork::paint(painter, rect, m_progress, m_embossRenderer);
    painter->restore();
}

void FolderArtwork::paint(QPainter *painter, const QRectF &rect, qreal progress,
                          QSvgRenderer *emboss)
{
    if (rect.width() <= 1.0 || rect.height() <= 1.0)
        return;

    const qreal zoom = 1.0 + 0.06 * progress;
    const qreal side = qMin(rect.width(), rect.height()) * zoom;
    const QPointF origin(rect.center().x() - side / 2.0,
                         rect.center().y() - side / 2.0);

    painter->save();
    // Petakan koordinat SVG 256x256 (termasuk transform grup aslinya) ke rect ikon.
    painter->translate(origin);
    painter->scale(side / 256.0, side / 256.0);
    painter->translate(-23.04, -23.04);
    painter->scale(1.18, 1.18);
    painter->setPen(Qt::NoPen);

    QPainterPath back;
    back.moveTo(28, 77.5);
    back.cubicTo(28, 65.6, 37.6, 56, 49.5, 56);
    back.lineTo(94, 56);
    back.lineTo(111, 73);
    back.lineTo(206.5, 73);
    back.cubicTo(218.4, 73, 228, 82.6, 228, 94.5);
    back.lineTo(228, 199.5);
    back.cubicTo(228, 211.9, 217.9, 222, 205.5, 222);
    back.lineTo(50.5, 222);
    back.cubicTo(38.1, 222, 28, 211.9, 28, 199.5);
    back.lineTo(28, 77.5);
    back.closeSubpath();

    // Bayangan lembut di bawah folder.
    painter->save();
    painter->translate(2.0, 4.0);
    painter->setBrush(QColor(182, 108, 18, 44));
    painter->drawPath(back);
    painter->restore();

    QLinearGradient backGradient(QPointF(48, 48), QPointF(207, 205));
    backGradient.setColorAt(0.0, QColor(QStringLiteral("#FFD76A")));
    backGradient.setColorAt(1.0, QColor(QStringLiteral("#F5A623")));
    painter->fillPath(back, backGradient);

    // Kertas di dalam folder, terlihat saat flap depan turun.
    QPainterPath paper;
    paper.addRoundedRect(QRectF(35, 96, 186, 70), 15, 15);
    QLinearGradient paperGradient(QPointF(128, 90), QPointF(128, 160));
    paperGradient.setColorAt(0.0, QColor(QStringLiteral("#FFFDF6")));
    paperGradient.setColorAt(1.0, QColor(QStringLiteral("#F4EBD7")));
    painter->fillPath(paper, paperGradient);

    // Flap depan: tepi atas bergerak turun dari kondisi tertutup (90) ke
    // kondisi terbuka (115), persis seperti folder-open.svg.
    const qreal top = 90.0 + 25.0 * progress;
    QPainterPath front;
    front.addRoundedRect(QRectF(28, top, 200, 222.0 - top), 22, 22);
    QLinearGradient frontGradient(QPointF(64, 104 + 24 * progress),
                                  QPointF(183, 218 + 12 * progress));
    frontGradient.setColorAt(0.0, QColor(QStringLiteral("#FFE58A")));
    frontGradient.setColorAt(1.0, QColor(QStringLiteral("#FFB52E")));
    painter->fillPath(front, frontGradient);

    // Kilau tipis di tepi atas flap.
    QPainterPath highlight;
    highlight.moveTo(39, top + 13.5);
    highlight.cubicTo(42.3, top + 8.3, 48.1, top + 5.0, 54.5, top + 5.0);
    highlight.lineTo(201.5, top + 5.0);
    painter->setPen(QPen(QColor(255, 241, 184, 184), 3.0,
                         Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(highlight);

    painter->restore();

    // Simbol folder standar (Documents, Pictures, Music, dst.) diambil dari
    // SVG sisi panel yang sama, lalu digambar di atas flap agar tetap identik.
    if (emboss && emboss->isValid()) {
        painter->save();
        painter->translate(origin);
        painter->scale(side / 256.0, side / 256.0);
        // Simbol ikut turun sedikit mengikuti flap depan.
        painter->translate(0.0, 14.75 * progress);

        for (const char *rawId : {"emboss-light", "emboss-dark"}) {
            const QString id = QString::fromLatin1(rawId);
            const QRectF bounds = emboss->boundsOnElement(id);
            if (!bounds.isEmpty())
                emboss->render(painter, id, bounds);
        }
        painter->restore();
    }
}
