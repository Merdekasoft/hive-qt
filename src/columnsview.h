#pragma once

#include <QList>
#include <QUrl>
#include <QWidget>
#include "directorymodel.h"

namespace DragDrop { struct DropInfo; }

class QListView;
class QSplitter;

class ColumnsView : public QWidget
{
    Q_OBJECT

public:
    explicit ColumnsView(QWidget *parent = nullptr);

    void setDirectory(const QUrl &url);
    void refresh();
    void setShowHidden(bool show);
    void setFilterText(const QString &text);
    void setSort(int column, Qt::SortOrder order);
    QList<QUrl> selectedUrls() const;
    bool selectUrl(const QUrl &url);
    bool editUrl(const QUrl &url);
    QUrl currentDirectory() const;
    void switchActivePane();
    void copyToOtherPane();
    void moveToOtherPane();
    void makeDirectory();
    void deleteSelected();
    void viewSelected();
    void editSelected();

signals:
    void renameRequested(const QUrl &url, const QString &name);
    void navigationRequested(const QUrl &url);
    void activationRequested(const QUrl &url);
    void directoryChanged(const QUrl &url);
    void directoryNavigated(const QUrl &url);
    void contextMenuRequested(const QUrl &url, const QPoint &globalPos);
    void backgroundContextMenuRequested(const QPoint &globalPos);
    void fileOperationDone();
    void filesDropped(const DragDrop::DropInfo &info);

private:
    struct Pane {
        QWidget *container = nullptr;
        QListView *view = nullptr;
        DirectoryModel *model = nullptr;
        QUrl dir;
    };

    Pane createPane();
    void activatePane(Pane *pane);
    Pane *paneForView(QListView *view);
    Pane *otherPane(Pane *pane);
    void onActivated(Pane *pane, const QModelIndex &index);

    QSplitter *m_split = nullptr;
    Pane m_left;
    Pane m_right;
    Pane *m_active = nullptr;
    bool m_showHidden = false;
    QString m_filter;
    int m_sortColumn = DirectoryModel::NameColumn;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
};
