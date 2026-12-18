#pragma once

#include <QModelIndex>
#include <QPixmap>
#include <QUrl>
#include <QWidget>

namespace DragDrop { struct DropInfo; }

class QLabel;
class DropListView;
class DirectoryModel;

class GalleryView : public QWidget
{
    Q_OBJECT

public:
    explicit GalleryView(QWidget *parent = nullptr);

    void setDirectoryModel(DirectoryModel *model);
    void clearPreview();
    void refreshPreview();

signals:
    void navigationRequested(const QUrl &url);
    void activationRequested(const QUrl &url);
    void contextMenuRequested(const QUrl &url, const QPoint &globalPos);
    void backgroundContextMenuRequested(const QPoint &globalPos);
    void filesDropped(const DragDrop::DropInfo &info);

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void updatePreview(const QModelIndex &index);
    void applyScaledPreview();
    void activateIndex(const QModelIndex &index);

    QLabel *m_preview = nullptr;
    QLabel *m_caption = nullptr;
    DropListView *m_strip = nullptr;
    DirectoryModel *m_model = nullptr;
    QPixmap m_source;
    QUrl m_currentUrl;
    QString m_currentName;
};
