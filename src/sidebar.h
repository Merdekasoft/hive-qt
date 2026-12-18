#pragma once

#include <QIcon>
#include <QList>
#include <QStandardPaths>
#include <QStyle>
#include <QUrl>
#include <QWidget>
#include <QEvent>

namespace DragDrop { struct DropInfo; }

class QVBoxLayout;
class QPushButton;
class QProgressBar;
class QLabel;
class CircularProgress;

class Sidebar : public QWidget
{
    Q_OBJECT

public:
    explicit Sidebar(QWidget *parent = nullptr);

    void setCurrentUrl(const QUrl &url);

    // Ikon Trash mengikuti isi: kosong vs penuh (sidebar).
    void refreshTrashIcon();

    // Tampilkan/sembunyikan baris pintasan standar (Desktop, Music, Pictures,
    // Public, Templates, Videos) di panel. Diatur lewat klik kanan pada
    // foldernya di area isi (MainWindow), tersimpan di QSettings.
    void setStandardRowVisible(const QUrl &url, bool visible);
    bool isStandardRowVisible(const QUrl &url) const;

signals:
    void locationRequested(const QUrl &url);
    void filesDropped(const DragDrop::DropInfo &info);
    // Buka dialog "Connect to Server".
    void connectToServerRequested();
    // Putuskan sambungan (atau batalkan percobaan) untuk server tersimpan.
    void disconnectServerRequested(const QString &id);
    // Hapus server tersimpan dari Locations.
    void forgetServerRequested(const QString &id);

private:
    struct Row {
        QPushButton *button = nullptr;
        QUrl url;
    };
    // Baris server tersimpan / sedang tersambung di bawah "Locations".
    struct ServerRow {
        QString id;
        QPushButton *button = nullptr;
        QUrl url;
    };
    void addHeader(const QString &text);
    struct StandardRowDef {
        QStandardPaths::StandardLocation location;
        QString label;
        QString iconName;
        QString fallbackIcon;
        QStyle::StandardPixmap standard;
        bool alwaysVisible = false;
        // true = kelompok Locations (setelah header Locations),
        // false = kelompok Favorites (sebelum header Locations).
        bool inLocations = false;
    };
    static QList<StandardRowDef> standardRows();
    void rebuildStandardRows();
    void addStandardRow(const StandardRowDef &def);
    // Sisipkan baris Locations tepat setelah header Locations; bila header
    // belum ada (rebuild awal), baris ditunda sampai header dibuat dan
    // disisipkan oleh konstruktor lewat insertHomeRowIfPending().
    void insertStandardRowAfterLocations(QWidget *widget);
    void insertHomeRowIfPending();
    // Menu klik kanan pada baris standar di panel: Hide in Side Panel
    // (menyembunyikan baris itu; dikembalikan lewat klik kanan foldernya
    // di area isi, MainWindow).
    void showStandardRowMenu(const QUrl &url, const QPoint &globalPos);
    void addRow(const QString &label, const QIcon &icon, const QUrl &url);
    void addTrashRow();
    QPushButton *createRowButton(const QString &label, const QIcon &icon);
    void insertBeforeStretch(QWidget *widget);
    void rebuildServerRows();
    void showServerMenu(const QString &id, const QPoint &globalPos);
    static void setRowActive(QPushButton *button, bool active);
    bool eventFilter(QObject *watched, QEvent *event) override;

    struct StandardRowEntry {
        QPushButton *button = nullptr;
        QUrl url;
    };
    QList<StandardRowEntry> m_standardRows;
    QPushButton *m_homeRow = nullptr;
    QVBoxLayout *m_rowsLayout = nullptr;
    QWidget *m_locationsHeader = nullptr;
    QPushButton *m_trashRow = nullptr;
    QList<Row> m_rows;
    QList<ServerRow> m_serverRows;
    QWidget *m_stretch = nullptr;
    QWidget *m_locationsEnd = nullptr;

public:
    int beginCopyProgress(const QString &text, int max);
    void updateCopyProgress(int id, int value, int max, const QString &text = QString());
    void endCopyProgress(int id);

Q_SIGNALS:
    void copyCancelRequested(int id);

private:
    struct CopyTask {
        int id = 0;
        QWidget *row = nullptr;
        CircularProgress *circle = nullptr;
        QLabel *label = nullptr;
        QPushButton *cancel = nullptr;
    };
    QWidget *m_copySection = nullptr;
    QVBoxLayout *m_copyLayout = nullptr;
    QList<CopyTask> m_copyTasks;
    int m_nextCopyId = 1;
};
