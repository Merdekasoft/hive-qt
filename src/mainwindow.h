#pragma once

#include <QHash>
#include <QList>
#include <QPointer>
#include <QWidget>
#include "fileoperations.h"
#include "remote.h"
#include <QUrl>

class QAction;
class QMenu;
class QShowEvent;
class ConnectToServerDialog;
class QMimeData;
class QShortcut;
class QStackedWidget;
class BreadcrumbBar;
class ColumnsView;
class DirectoryModel;
class GalleryView;
class IconView;
class ListView;
class Sidebar;
class Toolbar;
class QWidget;

namespace DragDrop { struct DropInfo; }

class MainWindow : public QWidget
{
    Q_OBJECT

public:
    explicit MainWindow(const QUrl &startUrl, QWidget *parent = nullptr);
    ~MainWindow() override;

    // Tampilkan, naikkan, dan fokuskan jendela yang sudah ada. Dipakai oleh
    // instance kedua lewat single-instance IPC.
    void present(const QUrl &url = QUrl());
    // Akar menu (bukan QMenuBar) yang diekspor lewat com.canonical.dbusmenu.
    QMenu *menuRoot() const { return m_menuRoot; }

protected:
    void changeEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void showAppImageInstaller(const QUrl &appImageUrl);
    void showEntryContextMenu(const QUrl &url, const QPoint &globalPos);
    // Menu khusus entri di tampilan Applications (pin ke task manager, uninstall).
    void showApplicationContextMenu(const QUrl &url, const QPoint &globalPos);
    void uninstallApplication(const QUrl &url, const QString &package, bool userEntry);
    void uninstallAppImageFromFolder(const QUrl &url);
    void showBackgroundContextMenu(const QPoint &globalPos);

    void renameSelected();
    void startInlineRename(const QList<QUrl> &urls);
    void performRename(const QUrl &url, const QString &name);
    void deleteSelected();
    void deletePermanentlySelected();
    void deleteUrls(const QList<QUrl> &urls, bool permanent);
    bool confirmPermanentDelete(const QList<QUrl> &urls);
    void restoreContextActions();

    enum ViewMode {
        IconMode = 0,
        ListMode,
        ColumnsMode,
        GalleryMode
    };

    void buildUi();
    void buildShortcuts();
    void buildMenuBar();
    void navigateTo(const QUrl &url, bool addHistory = true);
    // Path diketik di location bar (mendukung ~, path relatif, dan file://).
    void openLocation(const QString &text);
    // Sorot satu entri setelah folder induknya selesai dibuka.
    void revealUrl(const QUrl &url);
    bool isLocationEditing() const;
    void goBack();
    void goForward();
    void goUp();
    void refresh();
    void confirmEmptyTrash();
    void openEntry(const QUrl &url);
    void setViewMode(int mode);
    void toggleSearch();
    void closeSearch();
    void toggleHidden();
    void toggleMaximized();
    void selectAll();
    void focusAddressOrSearch();
    void setLocationEditMode(bool editing);
    void copySelection();
    void cutSelection();
    void pasteClipboard();
    void copyUrls(const QList<QUrl> &urls);
    void cutUrls(const QList<QUrl> &urls);
    void pasteInto(const QUrl &destDir);
    void runFileOperation(const QList<QUrl> &urls, const QUrl &destDir,
                          Qt::DropAction action, const QMimeData *clipboardToClear = nullptr,
                          Fs::ExistingPolicy existing = Fs::ExistingPolicy::UniqueName);
    void handleFilesDropped(const DragDrop::DropInfo &info);
    // Tutup animasi folder terbuka di semua view setelah drop/menu selesai.
    void releaseDropHighlights();
    // Menu "Copy/Move/Link Here" untuk drop tanpa modifier (dipanggil setelah sesi drag selesai).
    void showDropActionMenu(const DragDrop::DropInfo &info);
    QList<QUrl> selectedUrls() const;
    void updateChrome();
    void updateMaximizedChrome();
    void onSearchTextChanged(const QString &text);
    void onSortRequested(int column, Qt::SortOrder order);

    // Dialog "Connect to Server" (prefill opsional + galat inline).
    void showConnectToServerDialog(const Remote::Target &prefill = Remote::Target(),
                                   const QString &error = QString());
    // Id / titik mount remote dari lokasi saat ini (kosong bila bukan remote).
    QString currentMountId() const;
    QString currentMountPoint() const;
    // Tangani putusnya sebuah mount: rapikan riwayat, pulang bila sedang di dalam.
    void handleRemoteGone(const QString &id, const QString &error, bool unexpected);
    void pruneHistoryUnder(const QString &mountPoint);

    QWidget *m_frame = nullptr;
    QWidget *m_contentPanel = nullptr;
    QMenu *m_menuRoot = nullptr;
    bool m_globalMenuRequested = false;
    bool m_composited = true;
    Toolbar *m_toolbar = nullptr;
    Sidebar *m_sidebar = nullptr;
    BreadcrumbBar *m_breadcrumb = nullptr;
    QStackedWidget *m_stack = nullptr;

    DirectoryModel *m_model = nullptr;
    IconView *m_iconView = nullptr;
    ListView *m_listView = nullptr;
    ColumnsView *m_columnsView = nullptr;
    GalleryView *m_galleryView = nullptr;

    QUrl m_current;
    QList<QUrl> m_backStack;
    QList<QUrl> m_forwardStack;
    ViewMode m_mode = IconMode;
    bool m_showHidden = false;
    QList<QUrl> m_clipboardUrls;
    bool m_clipboardCut = false;
    QList<QUrl> m_contextTargets;
    QAction *m_renameAction = nullptr;
    QAction *m_deleteAction = nullptr;
    QAction *m_deletePermanentlyAction = nullptr;
    QAction *m_viewModeActions[4] = {};
    QAction *m_showHiddenAction = nullptr;
    QList<QShortcut *> m_windowShortcuts;
    QList<QAction *> m_shortcutActions;

    // Navigasi remote yang menunggu mount siap.
    QUrl m_pendingRemoteUrl;
    bool m_pendingRemoteAddHistory = false;
    // id -> titik mount; dipakai untuk merapikan riwayat saat putus.
    QHash<QString, QString> m_mountPoints;
    QPointer<ConnectToServerDialog> m_connectDialog;
};
