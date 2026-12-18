#pragma once

#include <QListView>
#include <QUrl>

namespace DragDrop { struct DropInfo; }

class DirectoryModel;
class FolderDropAnimator;
class QDropEvent;

class IconView : public QListView
{
    Q_OBJECT

public:
    explicit IconView(QWidget *parent = nullptr);

    void setDirectoryModel(DirectoryModel *model);
    bool applyDrop(QDropEvent *event);
    // Tutup animasi folder terbuka setelah menu drop selesai.
    void releaseDropHighlight();

signals:
    void navigationRequested(const QUrl &url);
    void activationRequested(const QUrl &url);
    void contextMenuRequested(const QUrl &url, const QPoint &globalPos);
    void backgroundContextMenuRequested(const QPoint &globalPos);
    void filesDropped(const DragDrop::DropInfo &info);

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void startDrag(Qt::DropActions supportedActions) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void activateIndex(const QModelIndex &index);
    int cellHeightForFont() const;

    FolderDropAnimator *m_dropAnimator = nullptr;
};
