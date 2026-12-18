#pragma once

#include <QDrag>
#include <QFocusEvent>
#include <QListView>
#include <QList>
#include <QMimeData>
#include <QPainter>
#include <QUrl>
#include <functional>

#include "directorymodel.h"
#include "dragdrop.h"
#include "fileoperations.h"
#include "folderdropanimator.h"

// A QListView that produces text/uri-list drags and forwards drops to its owner.
class DropListView : public QListView
{
public:
    explicit DropListView(QWidget *parent = nullptr) : QListView(parent)
    {
        viewport()->setAcceptDrops(true);
        auto *filter = new DragDrop::DropTargetFilter(this);
        filter->destination = [this](const QPoint &pos) -> QUrl {
            const QModelIndex idx = indexAt(pos);
            if (idx.isValid() && idx.data(DirectoryModel::IsDirRole).toBool())
                return idx.data(DirectoryModel::UrlRole).toUrl();
            return dirModel ? dirModel->directory() : QUrl();
        };
        filter->dropped = [this](const DragDrop::DropInfo &info) {
            if (onDrop) onDrop(info);
        };
        installEventFilter(filter);
        viewport()->installEventFilter(filter);
        animator = new FolderDropAnimator(this);
    }

    std::function<void()> onFocus;
    std::function<void(const DragDrop::DropInfo &)> onDrop;
    FolderDropAnimator *animator = nullptr;

    bool applyDrop(QDropEvent *event)
    {
        const QMimeData *mime = event->mimeData();
        if (!mime || !mime->hasUrls())
            return false;
        const QModelIndex idx = indexAt(event->position().toPoint());
        QUrl dest;
        if (idx.isValid() && idx.data(DirectoryModel::IsDirRole).toBool())
            dest = idx.data(DirectoryModel::UrlRole).toUrl();
        else if (dirModel)
            dest = dirModel->directory();
        if (!dest.isValid() || (!dest.isLocalFile() && !Fs::isTrashUrl(dest)))
            return false;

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
        if (onDrop)
            onDrop(info);
        return true;
    }

    // Tutup animasi folder terbuka setelah menu drop selesai.
    void releaseDropHighlight()
    {
        if (animator)
            animator->releaseDrop();
    }

    DirectoryModel *dirModel = nullptr;

protected:
    void focusInEvent(QFocusEvent *event) override
    {
        QListView::focusInEvent(event);
        if (onFocus)
            onFocus();
    }

    void startDrag(Qt::DropActions supportedActions) override
    {
        QList<QUrl> urls;
        const auto indexes = selectedIndexes();
        for (const QModelIndex &idx : indexes) {
            if (idx.column() != 0)
                continue;
            const QUrl url = idx.data(DirectoryModel::UrlRole).toUrl();
            if (url.isValid() && !urls.contains(url))
                urls.append(url);
        }
        if (urls.isEmpty())
            return;
        const Qt::DropAction action = (QGuiApplication::keyboardModifiers() & Qt::ShiftModifier)
            ? Qt::MoveAction : Qt::CopyAction;
        auto *drag = new DragDrop::SafeDrag(this);
        drag->setMimeData(DragDrop::createMime(urls, action));
        const QPixmap pix = DragDrop::dragPixmap(indexes, iconSize().width() > 0 ? iconSize().width() : 96);
        if (!pix.isNull()) {
            drag->setPixmap(pix);
            drag->setHotSpot(QPoint(pix.width() / (2 * qMax(1, int(pix.devicePixelRatio()))),
                                    pix.height() / (2 * qMax(1, int(pix.devicePixelRatio())))));
        } else {
            DragDrop::setDragCursorNoBadge(drag);
        }
        drag->exec(supportedActions, action);
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->mimeData() && event->mimeData()->hasUrls()) {
            event->acceptProposedAction();
            return;
        }
        QListView::dragEnterEvent(event);
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        if (event->mimeData() && event->mimeData()->hasUrls()) {
            event->acceptProposedAction();
            return;
        }
        QListView::dragMoveEvent(event);
    }

    void dropEvent(QDropEvent *event) override
    {
        if (!applyDrop(event))
            QListView::dropEvent(event);
    }

    void paintEvent(QPaintEvent *event) override
    {
        QListView::paintEvent(event);
        if (!animator)
            return;
        QPainter painter(viewport());
        animator->paint(&painter);
    }
};
