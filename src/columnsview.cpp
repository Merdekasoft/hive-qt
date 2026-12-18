#include "columnsview.h"
#include "fileoperations.h"
#include "droplistview.h"
#include "overlayscroll.h"
#include "renamedelegate.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QHBoxLayout>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QListView>
#include <QMenu>
#include <QMimeData>
#include <QSplitter>
#include <QVBoxLayout>

ColumnsView::ColumnsView(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_split = new QSplitter(Qt::Horizontal, this);
    m_split->setChildrenCollapsible(false);
    m_split->setHandleWidth(1);
    layout->addWidget(m_split);

    m_left = createPane();
    m_right = createPane();
    m_split->addWidget(m_left.container);
    m_split->addWidget(m_right.container);
    m_split->setStretchFactor(0, 1);
    m_split->setStretchFactor(1, 1);
    m_split->setSizes({1, 1});
    m_active = &m_left;
}

ColumnsView::Pane ColumnsView::createPane()
{
    Pane pane;
    pane.container = new QWidget(m_split);
    pane.container->setObjectName(QStringLiteral("columnPane"));
    auto *l = new QVBoxLayout(pane.container);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);

    auto *view = new DropListView(pane.container);
    pane.view = view;
    pane.view->setFrameShape(QFrame::NoFrame);
    pane.view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    pane.view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    pane.view->setItemDelegate(new RenameDelegate(view));
    pane.view->setIconSize(QSize(20, 20));
    pane.view->setSpacing(2);
    pane.view->setUniformItemSizes(true);
    pane.view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    pane.view->setTextElideMode(Qt::ElideMiddle);

    pane.model = new DirectoryModel(pane.container);
    connect(pane.model, &DirectoryModel::renameRequested, this, &ColumnsView::renameRequested);
    pane.model->setShowHidden(m_showHidden);
    pane.model->setFilterText(m_filter);
    pane.model->sortBy(m_sortColumn, m_sortOrder);
    pane.view->setModel(pane.model);
    view->dirModel = pane.model;
    pane.view->setDragEnabled(true);
    pane.view->setAcceptDrops(true);
    pane.view->setDropIndicatorShown(true);
    pane.view->setDragDropMode(QAbstractItemView::DragDrop);
    pane.view->setDefaultDropAction(Qt::CopyAction);
    OverlayScroll::install(pane.view);
    l->addWidget(pane.view);

    view->onFocus = [this, v = pane.view]() {
        if (Pane *p = paneForView(v)) activatePane(p);
    };
    view->onDrop = [this](const DragDrop::DropInfo &info) {
        emit filesDropped(info);
    };

    pane.view->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(pane.view, &QWidget::customContextMenuRequested, this, [this, v = pane.view](const QPoint &pos) {
        if (Pane *p = paneForView(v)) activatePane(p);
        const QModelIndex idx = v->indexAt(pos);
        if (idx.isValid()) {
            Q_EMIT contextMenuRequested(idx.data(DirectoryModel::UrlRole).toUrl(), v->viewport()->mapToGlobal(pos));
        } else {
            Q_EMIT backgroundContextMenuRequested(v->viewport()->mapToGlobal(pos));
        }
    });
    connect(pane.view, &QListView::doubleClicked, this, [this, v = pane.view](const QModelIndex &idx) {
        if (Pane *p = paneForView(v)) onActivated(p, idx);
    });
    connect(pane.view, &QListView::activated, this, [this, v = pane.view](const QModelIndex &idx) {
        if (Pane *p = paneForView(v)) onActivated(p, idx);
    });

    return pane;
}

void ColumnsView::setDirectory(const QUrl &url)
{
    const QUrl target = Fs::normalize(url);
    if (!m_active) m_active = &m_left;
    m_active->dir = target;
    m_active->model->setDirectory(target);

    // Initialize the other pane to Home on first use.
    Pane *other = (m_active == &m_left) ? &m_right : &m_left;
    if (other && other->dir.isEmpty()) {
        const QUrl home = QUrl::fromLocalFile(QDir::homePath());
        other->dir = home;
        other->model->setDirectory(home);
    }

    // Keep panes equal width.
    const int half = width() > 0 ? width() / 2 : 1;
    m_split->setSizes({half, half});
}

void ColumnsView::refresh()
{
    m_left.model->refresh();
    m_right.model->refresh();
}

void ColumnsView::setShowHidden(bool show)
{
    m_showHidden = show;
    m_left.model->setShowHidden(show);
    m_right.model->setShowHidden(show);
}

void ColumnsView::setFilterText(const QString &text)
{
    m_filter = text;
    m_left.model->setFilterText(text);
    m_right.model->setFilterText(text);
}

void ColumnsView::setSort(int column, Qt::SortOrder order)
{
    m_sortColumn = column;
    m_sortOrder = order;
    m_left.model->sortBy(column, order);
    m_right.model->sortBy(column, order);
}

void ColumnsView::activatePane(Pane *pane)
{
    m_active = pane;
    if (pane && pane->dir.isValid())
        emit directoryChanged(pane->dir);
}

ColumnsView::Pane *ColumnsView::paneForView(QListView *view)
{
    if (m_left.view == view) return &m_left;
    if (m_right.view == view) return &m_right;
    return nullptr;
}

ColumnsView::Pane *ColumnsView::otherPane(Pane *pane)
{
    if (pane == &m_left) return &m_right;
    if (pane == &m_right) return &m_left;
    return nullptr;
}

void ColumnsView::switchActivePane()
{
    Pane *other = otherPane(m_active ? m_active : &m_left);
    if (other && other->view) {
        other->view->setFocus();
        activatePane(other);
    }
}

void ColumnsView::copyToOtherPane()
{
    Pane *src = m_active ? m_active : &m_left;
    Pane *dst = otherPane(src);
    if (!src || !dst || !dst->dir.isValid()) return;
    const QList<QUrl> urls = selectedUrls();
    if (urls.isEmpty()) return;
    QString err;
    if (Fs::copyUrlsToDir(urls, dst->dir, Qt::CopyAction, &err)) {
        dst->model->refresh();
        emit fileOperationDone();
    }
}

void ColumnsView::moveToOtherPane()
{
    Pane *src = m_active ? m_active : &m_left;
    Pane *dst = otherPane(src);
    if (!src || !dst || !dst->dir.isValid()) return;
    const QList<QUrl> urls = selectedUrls();
    if (urls.isEmpty()) return;
    QString err;
    if (Fs::copyUrlsToDir(urls, dst->dir, Qt::MoveAction, &err)) {
        src->model->refresh();
        dst->model->refresh();
        emit fileOperationDone();
    }
}

void ColumnsView::makeDirectory()
{
    Pane *p = m_active ? m_active : &m_left;
    if (!p || !p->dir.isLocalFile()) return;
    QDir dir(p->dir.toLocalFile());
    QString name = QStringLiteral("New Folder");
    if (dir.exists(name)) {
        for (int i = 1; i < 10000; ++i) {
            const QString cand = QStringLiteral("New Folder (%1)").arg(i);
            if (!dir.exists(cand)) { name = cand; break; }
        }
    }
    if (dir.mkdir(name)) {
        p->model->refresh();
        emit fileOperationDone();
    }
}

void ColumnsView::deleteSelected()
{
    Pane *p = m_active ? m_active : &m_left;
    if (!p) return;
    const QList<QUrl> urls = selectedUrls();
    QString err;
    Fs::deletePermanently(urls, &err);
    if (!err.isEmpty())
        qWarning("Hive: %s", qPrintable(err));
    p->model->refresh();
    emit fileOperationDone();
}

void ColumnsView::viewSelected() { /* placeholder - F3 */ }
void ColumnsView::editSelected() { /* placeholder - F4 */ }

bool ColumnsView::selectUrl(const QUrl &url)
{
    Pane *p = m_active ? m_active : &m_left;
    if (!p || !p->view || !p->model)
        return false;
    const QModelIndex index = p->model->indexForUrl(url);
    if (!index.isValid())
        return false;
    p->view->setCurrentIndex(index);
    if (p->view->selectionModel()) {
        p->view->selectionModel()->select(index, QItemSelectionModel::ClearAndSelect
                                                    | QItemSelectionModel::Rows);
    }
    p->view->scrollTo(index, QAbstractItemView::PositionAtCenter);
    p->view->setFocus();
    return true;
}

bool ColumnsView::editUrl(const QUrl &url)
{
    Pane *p = m_active ? m_active : &m_left;
    if (!p || !p->view || !p->model)
        return false;
    const QModelIndex index = p->model->indexForUrl(url);
    if (!index.isValid())
        return false;
    p->view->setFocus();
    p->view->setCurrentIndex(index);
    p->view->scrollTo(index);
    p->view->edit(index);
    return true;
}

QList<QUrl> ColumnsView::selectedUrls() const
{
    QList<QUrl> urls;
    Pane *p = m_active ? m_active : const_cast<Pane*>(&m_left);
    if (!p || !p->view || !p->view->selectionModel()) return urls;
    const QModelIndexList indexes = p->view->selectionModel()->selectedIndexes();
    for (const QModelIndex &idx : indexes) {
        if (idx.column() != 0) continue;
        const QUrl u = idx.data(DirectoryModel::UrlRole).toUrl();
        if (u.isValid() && !urls.contains(u)) urls.append(u);
    }
    return urls;
}

QUrl ColumnsView::currentDirectory() const
{
    if (m_active && m_active->dir.isValid()) return m_active->dir;
    if (m_left.dir.isValid()) return m_left.dir;
    return QUrl();
}

void ColumnsView::onActivated(Pane *pane, const QModelIndex &index)
{
    if (!pane || !index.isValid()) return;
    activatePane(pane);
    const QUrl url = index.data(DirectoryModel::UrlRole).toUrl();
    if (index.data(DirectoryModel::IsDirRole).toBool()) {
        // Independent panes: navigate within the same pane, but report for history.
        emit directoryNavigated(url);
        pane->dir = url;
        pane->model->setDirectory(url);
        emit directoryChanged(url);
    } else {
        emit activationRequested(url);
    }
}
