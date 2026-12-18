#pragma once

#include <QAbstractTableModel>
#include <QDateTime>
#include <QHash>
#include <QIcon>
#include <QList>
#include <QSet>
#include <QUrl>
#include <QVector>
#include <QFileSystemWatcher>

class QNetworkAccessManager;
class QTimer;

struct FileEntry
{
    QString name;
    QUrl url;
    QString suffix;
    QString kind;
    qint64 size = 0;
    QDateTime modified;
    bool isDir = false;
    bool isHidden = false;
};

class DirectoryModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column {
        NameColumn = 0,
        SizeColumn,
        ModifiedColumn,
        KindColumn,
        ColumnCount
    };

    enum Role {
        UrlRole = Qt::UserRole + 1,
        IsDirRole,
        SizeRole,
        ModifiedRole,
        KindRole,
        NameRole,
        IsHiddenRole,
        ThumbnailRole,
        IsVideoRole,
        IsAudioRole,
        HasCoverArtRole,
        // Fase spinner ikon item (0..359 derajat), -1 bila tidak ada proses.
        BusyPhaseRole
    };

    explicit DirectoryModel(QObject *parent = nullptr);

    void setDirectory(const QUrl &url);
    QUrl directory() const { return m_dir; }
    void refresh();

    void setShowHidden(bool show);
    bool showHidden() const { return m_showHidden; }

    void setFilterText(const QString &text);
    QString filterText() const { return m_filter; }

    void sortBy(int column, Qt::SortOrder order);
    int sortColumn() const { return m_sortColumn; }
    Qt::SortOrder sortOrder() const { return m_sortOrder; }

    // Tandai item sedang diproses (mis. uninstall): ikonnya menampilkan spinner.
    void setItemBusy(const QUrl &url, bool busy);

    bool isDirectory(const QUrl &url) const;
    QModelIndex indexForUrl(const QUrl &url) const;
    const FileEntry *entryAt(int row) const;
    int entryCount() const { return m_entries.size(); }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;
    void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override;
    Qt::DropActions supportedDragActions() const override;

protected:
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    bool setData(const QModelIndex &index, const QVariant &value, int role = Qt::EditRole) override;

signals:
    void countChanged(int count);
    void renameRequested(const QUrl &url, const QString &name);
    // Galat memuat folder remote; hanya dikirim saat muat ulang navigasi.
    void loadError(const QString &message);

private:
    void reload();
    void reloadRemote();
    void reloadRecent();
    bool isRemoteDirectory() const;
    bool isRemoteFileUrl(const QUrl &url) const;
    QIcon decorationForEntry(const FileEntry &entry) const;
    void scheduleRemoteIcon(const FileEntry &entry, const QString &path) const;
    void applyView();
    void scheduleOnlineCovers();
    void writeNoneMarker(const QString &thumbPath);
    void emitCoverChanged(const QString &path);

    QUrl m_dir;
    QFileSystemWatcher m_watcher;
    QTimer *m_pollTimer = nullptr; // FUSE tanpa inotify: muat ulang berkala
    QTimer *m_busyTimer = nullptr; // animasi spinner item yang sedang diproses
    QSet<QString> m_busyUrls;
    int m_busyPhase = 0;
    QVector<FileEntry> m_all;
    QVector<FileEntry> m_entries;
    QString m_filter;
    bool m_showHidden = false;
    bool m_reportLoadError = false;
    int m_loadGeneration = 0;
    int m_sortColumn = NameColumn;
    Qt::SortOrder m_sortOrder = Qt::AscendingOrder;
    QNetworkAccessManager* m_net = nullptr;
    QSet<QString> m_requested;  // path yang sedang/di sudah diminta online
    // Ikon/cover remote dihasilkan asinkron; kunci berupa path lokal mount.
    mutable QHash<QString, QIcon> m_remoteIcons;
    mutable QSet<QString> m_remoteCovers;
    mutable QSet<QString> m_iconPending;
};
