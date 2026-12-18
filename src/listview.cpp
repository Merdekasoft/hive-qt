#include "listview.h"
#include "directorymodel.h"
#include "overlayscroll.h"
#include "fileoperations.h"
#include "dragdrop.h"
#include "renamedelegate.h"
#include "folderdropanimator.h"

#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QHeaderView>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QUrl>
#include <QDebug>

ListView::ListView(QWidget *parent)
    : QTableView(parent)
{
    setShowGrid(false);
    setAlternatingRowColors(true);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setItemDelegate(new RenameDelegate(this));
    setIconSize(QSize(18, 18));
    setWordWrap(false);
    setFrameShape(QFrame::NoFrame);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setSortingEnabled(true);
    setContextMenuPolicy(Qt::CustomContextMenu);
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

    verticalHeader()->setVisible(false);
    verticalHeader()->setDefaultSectionSize(24);
    horizontalHeader()->setHighlightSections(false);
    horizontalHeader()->setStretchLastSection(false);
    horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    connect(this, &QTableView::doubleClicked, this, &ListView::activateIndex);
    connect(horizontalHeader(), &QHeaderView::sortIndicatorChanged, this,
            &ListView::sortChanged);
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

void ListView::setDirectoryModel(DirectoryModel *model)
{
    setModel(model);

    horizontalHeader()->setSectionResizeMode(DirectoryModel::NameColumn, QHeaderView::Stretch);
    horizontalHeader()->setSectionResizeMode(DirectoryModel::SizeColumn, QHeaderView::ResizeToContents);
    horizontalHeader()->setSectionResizeMode(DirectoryModel::ModifiedColumn, QHeaderView::ResizeToContents);
    horizontalHeader()->setSectionResizeMode(DirectoryModel::KindColumn, QHeaderView::ResizeToContents);

    setSortingEnabled(false);
    horizontalHeader()->setSortIndicator(DirectoryModel::NameColumn, Qt::AscendingOrder);
    setSortingEnabled(true);
}

void ListView::releaseDropHighlight()
{
    if (m_dropAnimator)
        m_dropAnimator->releaseDrop();
}

void ListView::activateIndex(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const QUrl url = index.data(DirectoryModel::UrlRole).toUrl();
    if (index.data(DirectoryModel::IsDirRole).toBool())
        emit navigationRequested(url);
    else
        emit activationRequested(url);
}

void ListView::keyPressEvent(QKeyEvent *event)
{
    if (state() == QAbstractItemView::EditingState) {
        QTableView::keyPressEvent(event);
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        activateIndex(currentIndex());
        return;
    }
    QTableView::keyPressEvent(event);
}


void ListView::startDrag(Qt::DropActions supportedActions)
{
    const QModelIndexList indexes = selectionModel() ? selectionModel()->selectedRows() : QModelIndexList();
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
    const QPixmap pix = DragDrop::dragPixmap(indexes, 96);
    if (!pix.isNull()) {
        drag->setPixmap(pix);
        drag->setHotSpot(QPoint(pix.width() / (2 * qMax(1, int(pix.devicePixelRatio()))),
                                pix.height() / (2 * qMax(1, int(pix.devicePixelRatio())))));
    } else {
        DragDrop::setDragCursorNoBadge(drag);
    }
    drag->exec(supportedActions, action);
}

void ListView::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData() && event->mimeData()->hasUrls()) { event->acceptProposedAction(); return; }
    QTableView::dragEnterEvent(event);
}

void ListView::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData() && event->mimeData()->hasUrls()) { event->acceptProposedAction(); return; }
    QTableView::dragMoveEvent(event);
}

bool ListView::applyDrop(QDropEvent *event)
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

void ListView::dropEvent(QDropEvent *event)
{
    if (!applyDrop(event)) QTableView::dropEvent(event);
}

void ListView::paintEvent(QPaintEvent *event)
{
    QTableView::paintEvent(event);
    if (!m_dropAnimator)
        return;
    QPainter painter(viewport());
    m_dropAnimator->paint(&painter);
}

