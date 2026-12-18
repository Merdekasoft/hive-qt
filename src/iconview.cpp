#include "iconview.h"
#include "directorymodel.h"
#include "overlayscroll.h"
#include "fileoperations.h"
#include "dragdrop.h"
#include "icondelegate.h"
#include "folderdropanimator.h"

#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QResizeEvent>
#include <QStyledItemDelegate>
#include <QUrl>
#include <QDebug>
#include <QFontMetrics>

IconView::IconView(QWidget *parent)
    : QListView(parent)
{
    setViewMode(QListView::IconMode);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setFlow(QListView::LeftToRight);
    setWrapping(true);
    setWordWrap(false);
    setIconSize(QSize(64, 64));
    setGridSize(QSize(132, cellHeightForFont()));
    setSpacing(0);
    setTextElideMode(Qt::ElideRight);
    setUniformItemSizes(false);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFrameShape(QFrame::NoFrame);
    setContextMenuPolicy(Qt::CustomContextMenu);
    setItemDelegate(new ElidedIconDelegate(this));
    OverlayScroll::install(this);
    setDragEnabled(true);
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);
    auto *dropFilter = new DragDrop::DropTargetFilter(this);
    dropFilter->destination = [this](const QPoint &pos) -> QUrl {
        const QModelIndex idx = indexAt(pos);
        if (idx.isValid() && idx.data(DirectoryModel::IsDirRole).toBool())
            return idx.data(DirectoryModel::UrlRole).toUrl();
        auto *dm = qobject_cast<DirectoryModel *>(model());
        return dm ? dm->directory() : QUrl();
    };
    dropFilter->dropped = [this](const DragDrop::DropInfo &info) {
        emit filesDropped(info);
    };
    installEventFilter(dropFilter);
    viewport()->installEventFilter(dropFilter);
    m_dropAnimator = new FolderDropAnimator(this);
    setDropIndicatorShown(true);
    setDragDropMode(QAbstractItemView::DragDrop);
    setDefaultDropAction(Qt::CopyAction);

    connect(this, &QListView::doubleClicked, this, &IconView::activateIndex);
    connect(this, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const QModelIndex index = indexAt(pos);
        if (index.isValid()) {
            emit contextMenuRequested(index.data(DirectoryModel::UrlRole).toUrl(),
                                      viewport()->mapToGlobal(pos));
        } else {
            emit backgroundContextMenuRequested(viewport()->mapToGlobal(pos));
        }
    });
}

void IconView::setDirectoryModel(DirectoryModel *model)
{
    setModel(model);
}

void IconView::releaseDropHighlight()
{
    if (m_dropAnimator)
        m_dropAnimator->releaseDrop();
}

void IconView::activateIndex(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const QUrl url = index.data(DirectoryModel::UrlRole).toUrl();
    if (index.data(DirectoryModel::IsDirRole).toBool())
        emit navigationRequested(url);
    else
        emit activationRequested(url);
}

void IconView::keyPressEvent(QKeyEvent *event)
{
    if (state() == QAbstractItemView::EditingState) {
        QListView::keyPressEvent(event);
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        activateIndex(currentIndex());
        return;
    }
    QListView::keyPressEvent(event);
}

void IconView::resizeEvent(QResizeEvent *event)
{
    QListView::resizeEvent(event);

    // Tighter grid: more columns, less horizontal stretching.
    const int available = viewport()->width();
    // Kolom cukup lega untuk 2-3 baris label tanpa terasa sesak.
    const int cellWidth = qBound(124, available / 6, 156);
    const int height = cellHeightForFont();
    if (gridSize().width() != cellWidth || gridSize().height() != height)
        setGridSize(QSize(cellWidth, height));
}

// Tinggi sel: ikon 64 px + sampai 3 baris label + ruang napas atas/bawah.
// Dihitung dari metrik font supaya label 2-3 baris tidak pernah terpotong
// walaupun ukuran font sistem lebih besar.
int IconView::cellHeightForFont() const
{
    const QFontMetrics fm = fontMetrics();
    // 20 px = padding atas/bawah sel + jarak ikon ke label pertama.
    return qMax(120, iconSize().height() + 3 * fm.lineSpacing() + 20);
}


void IconView::startDrag(Qt::DropActions supportedActions)
{
    const QModelIndexList indexes = selectedIndexes();
    QList<QUrl> urls;
    for (const QModelIndex &idx : indexes) {
        if (idx.column() != 0) continue;
        const QUrl u = idx.data(DirectoryModel::UrlRole).toUrl();
        if (u.isValid() && !urls.contains(u)) urls.append(u);
    }
    if (urls.isEmpty()) return;
    const Qt::DropAction action = (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier)
        ? Qt::MoveAction : Qt::CopyAction;
    auto *drag = new DragDrop::SafeDrag(this);
    drag->setMimeData(DragDrop::createMime(urls, action));
    const QPixmap pix = DragDrop::dragPixmap(indexes, iconSize().width());
    if (!pix.isNull()) {
        drag->setPixmap(pix);
        drag->setHotSpot(QPoint(pix.width() / (2 * qMax(1, int(pix.devicePixelRatio()))),
                                pix.height() / (2 * qMax(1, int(pix.devicePixelRatio())))));
    } else {
        DragDrop::setDragCursorNoBadge(drag);
    }
    drag->exec(supportedActions, action);
}

void IconView::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData() && event->mimeData()->hasUrls()) { event->acceptProposedAction(); return; }
    QListView::dragEnterEvent(event);
}

void IconView::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData() && event->mimeData()->hasUrls()) { event->acceptProposedAction(); return; }
    QListView::dragMoveEvent(event);
}

bool IconView::applyDrop(QDropEvent *event)
{
    const QMimeData *mime = event->mimeData();
    if (!mime || !mime->hasUrls()) return false;
    const QModelIndex idx = indexAt(event->position().toPoint());
    QUrl dest;
    if (idx.isValid() && idx.data(DirectoryModel::IsDirRole).toBool())
        dest = idx.data(DirectoryModel::UrlRole).toUrl();
    else if (auto *dm = qobject_cast<DirectoryModel *>(model()))
        dest = dm->directory();
    if (!dest.isValid() || (!dest.isLocalFile() && !Fs::isTrashUrl(dest))) return false;
    DragDrop::DropInfo info;
    info.urls = mime->urls();
    info.dest = dest;
    info.action = DragDrop::actionFor(event);
    info.globalPos = viewport()->mapToGlobal(event->position().toPoint());
    info.source = this;
    info.showMenu = DragDrop::dropShowsActionMenu(event);
    if (info.showMenu)
        event->setDropAction(Qt::IgnoreAction);
    else
        event->setDropAction(info.action);
    event->accept();
    emit filesDropped(info);
    return true;
}

void IconView::dropEvent(QDropEvent *event)
{
    if (!applyDrop(event)) QListView::dropEvent(event);
}

void IconView::paintEvent(QPaintEvent *event)
{
    QListView::paintEvent(event);
    if (!m_dropAnimator)
        return;
    QPainter painter(viewport());
    m_dropAnimator->paint(&painter);
}

