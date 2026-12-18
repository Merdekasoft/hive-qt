#include "mainwindow.h"

#include "appimageinstaller.h"
#include "breadcrumbbar.h"
#include "columnsview.h"
#include "connecttoserverdialog.h"
#include "directorymodel.h"
#include "fileoperations.h"
#include "globalmenubar.h"
#include "hivemessagebox.h"
#include "dragdrop.h"
#include "droplistview.h"
#include "galleryview.h"
#include "iconview.h"
#include "listview.h"
#include "propertiesdialog.h"
#include "remote.h"
#include "remotemounts.h"
#include "sidebar.h"
#include "theme.h"
#include "toolbar.h"

#include <algorithm>

#include <QAction>
#include <QApplication>
#include <QAbstractItemView>
#include <QClipboard>
#include <QDir>
#include <QDesktopServices>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QProcess>
#include <QSet>
#include <QStringList>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QIcon>
#include <QItemSelectionModel>
#include <QMenu>
#include <QCursor>

static void stylePopupMenu(QMenu *menu)
{
    polishPopupMenu(menu);
}
#include <QActionGroup>
#include <QMimeData>
#include <QtConcurrent/QtConcurrentRun>
#include <QFutureWatcher>
#include <QPair>
#include <QLineEdit>
#include <QDebug>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QScreen>
#include <QShortcut>
#include <QStackedWidget>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>
#include <functional>

namespace {

// Ikon tema (Breeze) dengan fallback aman bila tema tak tersedia.
QIcon breeze(const QString &name)
{
    return QIcon::fromTheme(name);
}

QStringList collidingNames(const QList<QUrl> &urls, const QString &destDir)
{
    QStringList names;
    QSet<QString> seen;
    for (const QUrl &url : urls) {
        const QString local = url.isLocalFile() ? url.toLocalFile() : (Fs::isTrashUrl(url) ? Fs::trashedLocalPath(url) : QString());
        if (local.isEmpty())
            continue;
        const QFileInfo info(local);
        if (!info.exists())
            continue;
        const QString target = QDir(destDir).filePath(info.fileName());
        if (QDir::cleanPath(info.absoluteFilePath()) == QDir::cleanPath(target))
            continue;
        if (QFileInfo::exists(target) && !seen.contains(info.fileName())) {
            seen.insert(info.fileName());
            names.append(info.fileName());
        }
    }
    return names;
}

QList<QUrl> urlsWithoutNames(const QList<QUrl> &urls, const QStringList &names)
{
    if (names.isEmpty())
        return urls;
    QList<QUrl> kept;
    for (const QUrl &url : urls) {
        const QString local = url.isLocalFile() ? url.toLocalFile() : (Fs::isTrashUrl(url) ? Fs::trashedLocalPath(url) : QString());
        if (local.isEmpty() || !names.contains(QFileInfo(local).fileName()))
            kept.append(url);
    }
    return kept;
}

struct OperationPlan
{
    bool proceed = false;
    QList<QUrl> urls;
    Fs::ExistingPolicy policy = Fs::ExistingPolicy::UniqueName;
};

OperationPlan planFileOperation(QWidget *parent, const QList<QUrl> &urls, const QUrl &destDir)
{
    OperationPlan plan;
    plan.urls = urls;
    const QStringList collisions = collidingNames(urls, destDir.toLocalFile());
    if (collisions.isEmpty()) {
        plan.proceed = true;
        return plan;
    }

    // Shared by Ctrl+V, the context-menu Paste action and drag/drop: every
    // operation that could overwrite an existing item asks first.
    const auto choice = HiveMessageBox::confirmReplace(parent, collisions, destDir.toLocalFile());
    switch (choice) {
    case HiveMessageBox::ReplaceChoice::Replace:
        plan.proceed = true;
        plan.policy = Fs::ExistingPolicy::Replace;
        break;
    case HiveMessageBox::ReplaceChoice::Skip:
        plan.urls = urlsWithoutNames(urls, collisions);
        plan.proceed = !plan.urls.isEmpty();
        break;
    case HiveMessageBox::ReplaceChoice::Cancel:
        break;
    }
    return plan;
}

// "sftp://user@host[:port][/share]" untuk akar sebuah koneksi remote.
QString remoteRootLabel(const QUrl &root)
{
    QString label = root.scheme() + QStringLiteral("://");
    if (!root.userName().isEmpty())
        label += root.userName() + QLatin1Char('@');
    label += root.host();
    const int port = root.port(-1);
    if (port > 0)
        label += QLatin1Char(':') + QString::number(port);
    const QString path = root.path();
    if (!path.isEmpty() && path != QLatin1String("/"))
        label += path;
    return label;
}

// Judul folder; path di dalam mount remote diterjemahkan ke nama remote-nya
// (mis. "www", atau "sftp://server" tepat di akar mount).
QString displayTitle(const QUrl &url)
{
    if (url.isLocalFile()) {
        auto *mounts = RemoteMounts::instance();
        const QString local = url.toLocalFile();
        if (mounts->isRemoteLocalPath(local)) {
            const QUrl remote = mounts->remoteUrlForLocalPath(local);
            if (!remote.isEmpty()) {
                const QString last = remote.fileName();
                return last.isEmpty() ? remoteRootLabel(Remote::rootUrlFor(remote)) : last;
            }
        }
    }
    return Fs::folderTitle(url);
}

bool hasUrlScheme(const QString &text)
{
    const int colon = text.indexOf(QLatin1Char(':'));
    if (colon <= 0 || !text.at(0).isLetter())
        return false;
    for (int i = 1; i < colon; ++i) {
        const QChar c = text.at(i);
        if (!c.isLetterOrNumber() && c != QLatin1Char('+')
            && c != QLatin1Char('-') && c != QLatin1Char('.')) {
            return false;
        }
    }
    return true;
}

QString expandHome(const QString &path)
{
    if (path == QLatin1String("~"))
        return QDir::homePath();
    if (path.startsWith(QLatin1String("~/")))
        return QDir::homePath() + path.mid(1);
    return path;
}

} // namespace

MainWindow::MainWindow(const QUrl &startUrl, QWidget *parent)
    : QWidget(parent)
{
    buildUi();
    buildShortcuts();
    buildMenuBar();

    navigateTo(startUrl, false);
}

MainWindow::~MainWindow()
{
    // Saat jendela ditutup sementara location bar masih aktif, focusOut dari
    // QLineEdit dapat memancarkan editModeChanged ketika QShortcut/QAction
    // anak sudah dihancurkan. Putuskan sinyal UI itu lebih dulu.
    if (m_breadcrumb)
        disconnect(m_breadcrumb, nullptr, this, nullptr);
}

void MainWindow::present(const QUrl &url)
{
    if (isMinimized())
        showNormal();
    else
        show();
    raise();
    activateWindow();
    if (QWindow *handle = windowHandle())
        handle->requestActivate();
    if (url.isValid() && !url.isEmpty())
        navigateTo(url);
}

void MainWindow::buildUi()
{
    setObjectName(QStringLiteral("hiveWindow"));
    setWindowTitle(tr("Hive"));
    m_composited = ThemeManager::compositingAvailable();
    setProperty("hiveCompositing", m_composited);
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint);
    // Di X11 tanpa compositor, jendela ARGB transparan bisa menampilkan sudut
    // hitam atau isi jendela lain. Pakai latar opaque + sudut siku.
    setAttribute(Qt::WA_TranslucentBackground, m_composited);
    setMinimumSize(700, 450);
    resize(1144, 726);

    m_frame = new QWidget(this);
    m_frame->setObjectName(QStringLiteral("windowFrame"));
    m_frame->setAttribute(Qt::WA_StyledBackground, true);

    auto *frameLayout = new QHBoxLayout(m_frame);
    frameLayout->setContentsMargins(1, 1, 1, 1);
    frameLayout->setSpacing(0);

    m_sidebar = new Sidebar(m_frame);
    frameLayout->addWidget(m_sidebar);

    auto *mainColumn = m_contentPanel = new QWidget(m_frame);
    mainColumn->setObjectName(QStringLiteral("contentPanel"));
    auto *mainLayout = new QVBoxLayout(mainColumn);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    m_toolbar = new Toolbar(mainColumn);
    mainLayout->addWidget(m_toolbar);

    m_stack = new QStackedWidget(mainColumn);
    m_stack->setObjectName(QStringLiteral("viewStack"));

    m_model = new DirectoryModel(this);

    m_iconView = new IconView(m_stack);
    m_listView = new ListView(m_stack);
    m_columnsView = new ColumnsView(m_stack);
    m_galleryView = new GalleryView(m_stack);

    m_iconView->setDirectoryModel(m_model);
    m_listView->setDirectoryModel(m_model);
    m_galleryView->setDirectoryModel(m_model);

    m_stack->addWidget(m_iconView);
    m_stack->addWidget(m_listView);
    m_stack->addWidget(m_columnsView);
    m_stack->addWidget(m_galleryView);
    mainLayout->addWidget(m_stack, 1);

    m_breadcrumb = new BreadcrumbBar(mainColumn);
    mainLayout->addWidget(m_breadcrumb);

    frameLayout->addWidget(mainColumn, 1);

    auto *rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);
    rootLayout->addWidget(m_frame);

    // Properti X11 (_NET_WM_WINDOW_TYPE, _NET_WM_DESKTOP_FILE) harus sudah ada
    // sebelum jendela di-map agar WM/panel membacanya dengan benar.
    HiveGlobalMenu::prepareWindow(this);

    connect(m_toolbar, &Toolbar::backRequested, this, &MainWindow::goBack);
    connect(m_toolbar, &Toolbar::forwardRequested, this, &MainWindow::goForward);
    connect(m_toolbar, &Toolbar::viewModeChanged, this, &MainWindow::setViewMode);
    connect(m_toolbar, &Toolbar::searchTextChanged, this, &MainWindow::onSearchTextChanged);
    connect(m_toolbar, &Toolbar::searchToggleRequested, this, &MainWindow::toggleSearch);
    connect(m_toolbar, &Toolbar::searchClosed, this, &MainWindow::closeSearch);
    connect(m_toolbar, &Toolbar::sortRequested, this, &MainWindow::onSortRequested);
    connect(m_toolbar, &Toolbar::emptyTrashRequested, this, &MainWindow::confirmEmptyTrash);
    connect(m_toolbar, &Toolbar::titleBarDoubleClicked, this, &MainWindow::toggleMaximized);

    connect(m_sidebar, &Sidebar::locationRequested, this, [this](const QUrl &url) {
        navigateTo(url);
    });
    connect(m_sidebar, &Sidebar::filesDropped, this, &MainWindow::handleFilesDropped);
    connect(m_sidebar, &Sidebar::connectToServerRequested, this,
            [this]() { showConnectToServerDialog(); });
    connect(m_sidebar, &Sidebar::disconnectServerRequested, this,
            [this](const QString &id) { RemoteMounts::instance()->unmount(id); });
    connect(m_sidebar, &Sidebar::forgetServerRequested, this,
            [this](const QString &id) { RemoteMounts::instance()->removeBookmark(id); });
    connect(m_breadcrumb, &BreadcrumbBar::pathRequested, this, [this](const QUrl &url) {
        navigateTo(url);
    });
    connect(m_breadcrumb, &BreadcrumbBar::locationRequested, this, &MainWindow::openLocation);
    connect(m_breadcrumb, &BreadcrumbBar::filesDropped, this, &MainWindow::handleFilesDropped);
    connect(m_breadcrumb, &BreadcrumbBar::editModeChanged, this, &MainWindow::setLocationEditMode);
    connect(m_breadcrumb, &BreadcrumbBar::disconnectRequested, this, [this]() {
        const QString id = currentMountId();
        if (!id.isEmpty())
            RemoteMounts::instance()->unmount(id);
    });
    connect(m_model, &DirectoryModel::countChanged, this, [this](int count) {
        m_breadcrumb->setItemCount(count);
    });
    connect(m_model, &DirectoryModel::loadError, this, [this](const QString &error) {
        HiveMessageBox::warning(this, tr("Remote Folder"), error);
    });
    connect(m_model, &DirectoryModel::renameRequested, this, &MainWindow::performRename);
    connect(m_columnsView, &ColumnsView::renameRequested, this, &MainWindow::performRename);

    // Hasil penyambungan remote: navigasi tertunda, galat dibuka di dialog.
    auto *mounts = RemoteMounts::instance();
    connect(mounts, &RemoteMounts::mountReady, this,
            [this](const QString &id, const QString &mountPoint) {
                m_mountPoints.insert(id, mountPoint);
                if (m_pendingRemoteUrl.isEmpty()
                    || Remote::idForRoot(Remote::rootUrlFor(m_pendingRemoteUrl)) != id)
                    return;
                const QUrl pending = m_pendingRemoteUrl;
                const bool addHistory = m_pendingRemoteAddHistory;
                m_pendingRemoteUrl = QUrl();
                navigateTo(pending, addHistory);
            });
    connect(mounts, &RemoteMounts::mountFailed, this,
            [this](const QString &id, const QString &error) {
                if (m_pendingRemoteUrl.isEmpty()
                    || Remote::idForRoot(Remote::rootUrlFor(m_pendingRemoteUrl)) != id)
                    return;
                const Remote::Target target = Remote::targetFromUrl(m_pendingRemoteUrl);
                m_pendingRemoteUrl = QUrl();
                updateChrome();
                showConnectToServerDialog(target, error);
            });
    connect(mounts, &RemoteMounts::mountLost, this,
            [this](const QString &id, const QString &error) {
                handleRemoteGone(id, error, true);
            });
    connect(mounts, &RemoteMounts::unmounted, this, [this](const QString &id) {
        handleRemoteGone(id, QString(), false);
    });

    connect(m_iconView, &IconView::navigationRequested, this, [this](const QUrl &url) {
        navigateTo(url);
    });
    connect(m_iconView, &IconView::activationRequested, this, &MainWindow::openEntry);
    connect(m_iconView, &IconView::contextMenuRequested, this, &MainWindow::showEntryContextMenu);
    connect(m_iconView, &IconView::backgroundContextMenuRequested, this, &MainWindow::showBackgroundContextMenu);
    connect(m_iconView, &IconView::filesDropped, this, &MainWindow::handleFilesDropped);
    connect(m_listView, &ListView::navigationRequested, this, [this](const QUrl &url) {
        navigateTo(url);
    });
    connect(m_listView, &ListView::activationRequested, this, &MainWindow::openEntry);
    connect(m_listView, &ListView::sortChanged, this, &MainWindow::onSortRequested);
    connect(m_listView, &ListView::contextMenuRequested, this, &MainWindow::showEntryContextMenu);
    connect(m_listView, &ListView::backgroundContextMenuRequested, this, &MainWindow::showBackgroundContextMenu);
    connect(m_listView, &ListView::filesDropped, this, &MainWindow::handleFilesDropped);
    connect(m_columnsView, &ColumnsView::navigationRequested, this, [this](const QUrl &url) {
        navigateTo(url);
    });
    connect(m_columnsView, &ColumnsView::activationRequested, this, &MainWindow::openEntry);
    connect(m_columnsView, &ColumnsView::directoryChanged, this, [this](const QUrl &url) {
        if (m_mode != ColumnsMode) return;
        m_current = Fs::normalize(url);
        m_toolbar->setTitle(displayTitle(m_current));
        m_breadcrumb->setUrl(m_current);
        m_toolbar->setTrashMode(Fs::isTrashUrl(m_current) || Fs::isInTrash(m_current));
        m_sidebar->setCurrentUrl(m_current);
    });
    connect(m_columnsView, &ColumnsView::directoryNavigated, this, [this](const QUrl &url) {
        if (m_mode != ColumnsMode) return;
        const QUrl target = Fs::normalize(url);
        if (!m_current.isEmpty() && target != m_current) {
            m_backStack.append(m_current);
            m_forwardStack.clear();
        }
        m_current = target;
        updateChrome();
    });
    connect(m_columnsView, &ColumnsView::contextMenuRequested, this, &MainWindow::showEntryContextMenu);
    connect(m_columnsView, &ColumnsView::backgroundContextMenuRequested, this, &MainWindow::showBackgroundContextMenu);
    connect(m_columnsView, &ColumnsView::filesDropped, this, &MainWindow::handleFilesDropped);
    connect(m_galleryView, &GalleryView::navigationRequested, this, [this](const QUrl &url) {
        navigateTo(url);
    });
    connect(m_galleryView, &GalleryView::activationRequested, this, &MainWindow::openEntry);
    connect(m_galleryView, &GalleryView::contextMenuRequested, this, &MainWindow::showEntryContextMenu);
    connect(m_galleryView, &GalleryView::backgroundContextMenuRequested, this, &MainWindow::showBackgroundContextMenu);
    connect(m_galleryView, &GalleryView::filesDropped, this, &MainWindow::handleFilesDropped);

    setViewMode(IconMode);
    m_toolbar->setSortState(m_model->sortColumn(), m_model->sortOrder());
    updateMaximizedChrome();
}

void MainWindow::buildShortcuts()
{
    const auto addShortcut = [this](const QKeySequence &sequence, const std::function<void()> &slot) {
        auto *shortcut = new QShortcut(sequence, this);
        shortcut->setContext(Qt::WindowShortcut);
        m_windowShortcuts.append(shortcut);
        connect(shortcut, &QShortcut::activated, this, [this, slot]() {
            // Saat location bar aktif, Backspace/Tab/Delete/Ctrl+C harus
            // sampai ke QLineEdit, bukan memicu aksi file manager.
            if (isLocationEditing())
                return;
            slot();
        });
    };

    // Windows Explorer-like shortcuts. Ctrl+L dimiliki QAction "Location..."
    // di menu Go agar shortcut yang tampil di menu benar-benar sama.
    addShortcut(QKeySequence(QStringLiteral("Alt+D")), [this]() { focusAddressOrSearch(); });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+E")), [this]() { toggleSearch(); });
    addShortcut(QKeySequence(Qt::Key_F3), [this]() { toggleSearch(); });
    addShortcut(QKeySequence(Qt::Key_Escape), [this]() { closeSearch(); });

    addShortcut(QKeySequence(Qt::Key_Backspace), [this]() { goUp(); });



    // File actions keep their shortcuts when no context menu is visible.
    m_renameAction = new QAction(QIcon::fromTheme(QStringLiteral("edit-rename")), tr("Rename"), this);
    m_renameAction->setShortcut(QKeySequence(Qt::Key_F2));
    m_renameAction->setShortcutContext(Qt::WindowShortcut);
    addAction(m_renameAction);
    m_shortcutActions.append(m_renameAction);
    connect(m_renameAction, &QAction::triggered, this, [this]() {
        if (!isLocationEditing())
            renameSelected();
    });

    m_deleteAction = new QAction(QIcon::fromTheme(QStringLiteral("edit-delete")), tr("Delete"), this);
    m_deleteAction->setShortcut(QKeySequence::Delete);
    m_deleteAction->setShortcutContext(Qt::WindowShortcut);
    addAction(m_deleteAction);
    m_shortcutActions.append(m_deleteAction);
    connect(m_deleteAction, &QAction::triggered, this, [this]() {
        if (!isLocationEditing())
            deleteSelected();
    });

    m_deletePermanentlyAction = new QAction(QIcon::fromTheme(QStringLiteral("edit-delete")), tr("Delete Permanently"), this);
    m_deletePermanentlyAction->setShortcut(QKeySequence(Qt::ShiftModifier | Qt::Key_Delete));
    m_deletePermanentlyAction->setShortcutContext(Qt::WindowShortcut);
    addAction(m_deletePermanentlyAction);
    m_shortcutActions.append(m_deletePermanentlyAction);
    connect(m_deletePermanentlyAction, &QAction::triggered, this, [this]() {
        if (!isLocationEditing())
            deletePermanentlySelected();
    });

    addShortcut(QKeySequence(Qt::Key_F11), [this]() { toggleMaximized(); });
    addShortcut(QKeySequence(QStringLiteral("Alt+Enter")), [this]() {
        const QString local = Fs::isTrashUrl(m_current) ? Fs::trashedLocalPath(m_current) : (m_current.isLocalFile() ? m_current.toLocalFile() : QString());
        if (!local.isEmpty())
            PropertiesDialog::showForPath(local, this);
        else
            PropertiesDialog::showFor(m_current, this);
    });

    // Midnight Commander-like shortcuts in Split/Columns mode
    addShortcut(QKeySequence(Qt::Key_Tab), [this]() { if (m_mode == ColumnsMode) m_columnsView->switchActivePane(); });
    addShortcut(QKeySequence(Qt::Key_F5), [this]() { if (m_mode == ColumnsMode) m_columnsView->copyToOtherPane(); else refresh(); });
    addShortcut(QKeySequence(Qt::Key_F6), [this]() { if (m_mode == ColumnsMode) m_columnsView->moveToOtherPane(); });
    addShortcut(QKeySequence(Qt::Key_F8), [this]() { if (m_mode == ColumnsMode) m_columnsView->deleteSelected(); });

    // Extra view mode shortcuts; Ctrl+1..4 live in the View menu.
    addShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+1")), [this]() { setViewMode(IconMode); });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+2")), [this]() { setViewMode(ListMode); });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+3")), [this]() { setViewMode(ColumnsMode); });
    addShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+6")), [this]() { setViewMode(GalleryMode); });
}

void MainWindow::buildMenuBar()
{
    // Sengaja tidak memakai QMenuBar/QMainWindow::menuBar(): di Linux dengan
    // style Breeze, pembuatan QMenuBar memicu registrasi native menu ke
    // com.canonical.AppMenu.Registrar secara sinkron. Jika registrar lambat
    // atau belum siap (mis. saat login), proses hang sebelum jendela tampil.
    // QMenu biasa + DBusMenuExporter memberi hasil yang sama tanpa blocking.
    m_menuRoot = new QMenu(this);
    m_menuRoot->setObjectName(QStringLiteral("hiveMenuBar"));
    m_menuRoot->hide();
    // Ekspor ditunda sampai jendela sudah tampil (lihat showEvent()).

    const auto addMenuAction = [this](QMenu *menu, const QString &text,
                                      const QKeySequence &shortcut,
                                      const std::function<void()> &slot) -> QAction * {
        QAction *action = menu->addAction(text);
        action->setShortcut(shortcut);
        action->setShortcutContext(Qt::WindowShortcut);
        connect(action, &QAction::triggered, this, [this, slot]() {
            // Aksi file manager tidak boleh mencuri shortcut saat mengetik path.
            if (isLocationEditing())
                return;
            slot();
        });
        addAction(action);
        m_shortcutActions.append(action);
        return action;
    };

    QMenu *fileMenu = m_menuRoot->addMenu(tr("File"));
    addMenuAction(fileMenu, tr("New Folder"), QKeySequence(Qt::Key_F7), [this]() {
        QString err, name;
        if (!Fs::createNewFolder(m_current, &err, &name)) {
            HiveMessageBox::warning(this, tr("New Folder"),
                                    err.isEmpty() ? tr("Could not create folder.") : err);
            return;
        }
        refresh();
        const QUrl newUrl = QUrl::fromLocalFile(QDir(m_current.toLocalFile()).absoluteFilePath(name));
        QTimer::singleShot(50, this, [this, newUrl]() { startInlineRename({newUrl}); });
    });
    addMenuAction(fileMenu, tr("Close Window"), QKeySequence(QStringLiteral("Ctrl+W")),
                  [this]() { close(); });
    addMenuAction(fileMenu, tr("Quit"), QKeySequence(QStringLiteral("Ctrl+Q")),
                  []() { QApplication::quit(); });

    QMenu *editMenu = m_menuRoot->addMenu(tr("Edit"));
    addMenuAction(editMenu, tr("Cut"), QKeySequence::Cut, [this]() { cutSelection(); });
    addMenuAction(editMenu, tr("Copy"), QKeySequence::Copy, [this]() { copySelection(); });
    addMenuAction(editMenu, tr("Paste"), QKeySequence::Paste, [this]() { pasteClipboard(); });
    editMenu->addSeparator();
    editMenu->addAction(m_renameAction);
    editMenu->addAction(m_deleteAction);
    // Delete Permanently hanya lewat shortcut Shift+Delete.
    editMenu->addSeparator();
    addMenuAction(editMenu, tr("Select All"), QKeySequence::SelectAll, [this]() { selectAll(); });

    QMenu *viewMenu = m_menuRoot->addMenu(tr("View"));
    auto *viewGroup = new QActionGroup(this);
    viewGroup->setExclusive(true);
    const QString viewTitles[] = {tr("Icon View"), tr("List View"), tr("Columns View"),
                                  tr("Gallery View")};
    for (int mode = IconMode; mode <= GalleryMode; ++mode) {
        QAction *action = addMenuAction(
            viewMenu, viewTitles[mode],
            QKeySequence(QStringLiteral("Ctrl+%1").arg(mode + 1)),
            [this, mode]() { setViewMode(mode); });
        action->setCheckable(true);
        action->setChecked(mode == m_mode);
        viewGroup->addAction(action);
        m_viewModeActions[mode] = action;
    }
    viewMenu->addSeparator();
    m_showHiddenAction = addMenuAction(viewMenu, tr("Show Hidden Files"),
                                       QKeySequence(QStringLiteral("Ctrl+H")),
                                       [this]() { toggleHidden(); });
    m_showHiddenAction->setCheckable(true);
    m_showHiddenAction->setChecked(m_showHidden);
    addMenuAction(viewMenu, tr("Search"), QKeySequence(QStringLiteral("Ctrl+F")),
                  [this]() { toggleSearch(); });
    addMenuAction(viewMenu, tr("Refresh"), QKeySequence(QStringLiteral("Ctrl+R")),
                  [this]() { refresh(); });

    QMenu *goMenu = m_menuRoot->addMenu(tr("Go"));
    // Location sengaja tidak lewat addMenuAction: Ctrl+L harus tetap aktif saat
    // editor path sudah terbuka agar bisa memilih ulang seluruh teks.
    auto *locationAction = goMenu->addAction(tr("Location..."));
    locationAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+L")));
    locationAction->setShortcutContext(Qt::WindowShortcut);
    connect(locationAction, &QAction::triggered, this, &MainWindow::focusAddressOrSearch);
    addAction(locationAction);
    goMenu->addSeparator();
    addMenuAction(goMenu, tr("Back"), QKeySequence(Qt::ALT | Qt::Key_Left),
                  [this]() { goBack(); });
    addMenuAction(goMenu, tr("Forward"), QKeySequence(Qt::ALT | Qt::Key_Right),
                  [this]() { goForward(); });
    addMenuAction(goMenu, tr("Up"), QKeySequence(Qt::ALT | Qt::Key_Up),
                  [this]() { goUp(); });
    goMenu->addSeparator();
    addMenuAction(goMenu, tr("Home"), QKeySequence(),
                  [this]() { navigateTo(QUrl::fromLocalFile(QDir::homePath())); });
    addMenuAction(goMenu, tr("Trash"), QKeySequence(),
                  [this]() { navigateTo(QUrl(QStringLiteral("trash:/"))); });
    goMenu->addSeparator();
    addMenuAction(goMenu, tr("Connect to Server…"), QKeySequence(QStringLiteral("Ctrl+K")),
                  [this]() { showConnectToServerDialog(); });

    QMenu *helpMenu = m_menuRoot->addMenu(tr("Help"));
    addMenuAction(helpMenu, tr("Keyboard Shortcuts"), QKeySequence(), [this]() {
        HiveMessageBox::information(
            this, tr("Keyboard Shortcuts"),
            tr("F2 Rename  |  Delete Trash  |  Shift+Delete Delete Permanently\n"
               "Ctrl+1..4 View modes  |  Ctrl+H Hidden files  |  Ctrl+F Search\n"
               "Ctrl+L Location  |  Alt+Left/Right History  |  Alt+Up Parent  |  F11 Fullscreen"));
    });
    addMenuAction(helpMenu, tr("About Hive"), QKeySequence(), [this]() {
        HiveMessageBox::information(this, tr("About Hive"),
                                    tr("Hive 0.1.0\nA modern file manager built with Qt 6."));
    });
}

void MainWindow::navigateTo(const QUrl &url, bool addHistory)
{
    QUrl target = Fs::normalize(url);
    if (target.isEmpty())
        return;

    if (Remote::isRemoteScheme(target.scheme())) {
        // URL remote hanya muncul di sidebar/dialog; di sini diterjemahkan ke
        // path mount lokal begitu tersambung.
        auto *mounts = RemoteMounts::instance();
        const QString id = Remote::idForRoot(Remote::rootUrlFor(target));
        if (mounts->isMounted(id)) {
            QUrl local = mounts->localUrlFor(target);
            if (local.isEmpty())
                local = QUrl::fromLocalFile(mounts->mountPointFor(id));
            target = local;
        } else {
            const bool startNow = !mounts->isMounting(id);
            m_pendingRemoteUrl = target;
            m_pendingRemoteAddHistory = addHistory;
            if (startNow) {
                const Remote::Target t = Remote::targetFromUrl(target);
                m_toolbar->setTitle(tr("Connecting to %1…").arg(t.displayName()));
                mounts->mount(t);
            }
            return;
        }
    } else if (!m_pendingRemoteUrl.isEmpty()) {
        // Pengguna sudah pindah tempat: batal navigasi remote yang tertunda.
        m_pendingRemoteUrl = QUrl();
    }

    if (addHistory && !m_current.isEmpty() && target != m_current) {
        m_backStack.append(m_current);
        m_forwardStack.clear();
    }

    m_current = target;
    m_model->setDirectory(target);
    m_columnsView->setDirectory(target);
    m_galleryView->clearPreview();
    updateChrome();
}

void MainWindow::openLocation(const QString &text)
{
    QString input = text.trimmed();
    if (input.isEmpty()) {
        if (m_breadcrumb)
            m_breadcrumb->showLocationError();
        return;
    }

    input = expandHome(input);

    QUrl target;
    if (hasUrlScheme(input)) {
        target = QUrl::fromUserInput(input);
    } else {
        QString path = QDir::fromNativeSeparators(input);
        if (QDir::isRelativePath(path)) {
            const QString base = m_current.isLocalFile() ? m_current.toLocalFile()
                                                         : QDir::homePath();
            path = QDir(base).filePath(path);
        }
        target = QUrl::fromLocalFile(QDir::cleanPath(path));
    }

    if (target.isLocalFile()) {
        const QFileInfo info(target.toLocalFile());
        if (!info.exists()) {
            if (m_breadcrumb)
                m_breadcrumb->showLocationError();
            return;
        }
        if (m_breadcrumb)
            m_breadcrumb->clearLocationError();
        if (info.isDir()) {
            navigateTo(QUrl::fromLocalFile(info.absoluteFilePath()));
            return;
        }
        const QUrl fileUrl = QUrl::fromLocalFile(info.absoluteFilePath());
        navigateTo(QUrl::fromLocalFile(info.absolutePath()));
        revealUrl(fileUrl);
        return;
    }

    // Skema internal Hive dan remote tetap lewat jalur navigasi yang sama
    // dengan breadcrumb. Skema lain (mis. http:) bukan lokasi file manager.
    const QUrl normalized = Fs::normalize(target);
    const QString scheme = normalized.scheme();
    const bool known = scheme == QLatin1String("trash")
                       || scheme == QLatin1String("recentlyused")
                       || scheme == QLatin1String("applications")
                       || Remote::isRemoteScheme(scheme);
    if (!normalized.isValid() || normalized.isEmpty() || !known) {
        if (m_breadcrumb)
            m_breadcrumb->showLocationError();
        return;
    }

    if (m_breadcrumb)
        m_breadcrumb->clearLocationError();
    navigateTo(normalized);
}

void MainWindow::revealUrl(const QUrl &url)
{
    if (m_mode == ColumnsMode) {
        m_columnsView->selectUrl(url);
        return;
    }

    QAbstractItemView *view = nullptr;
    if (m_mode == IconMode)
        view = m_iconView;
    else if (m_mode == ListMode)
        view = m_listView;
    else if (m_mode == GalleryMode)
        view = m_galleryView->findChild<QAbstractItemView *>();
    if (!view || !view->selectionModel())
        return;

    const QModelIndex index = m_model->indexForUrl(url);
    if (!index.isValid())
        return;

    view->setCurrentIndex(index);
    view->selectionModel()->select(index, QItemSelectionModel::ClearAndSelect
                                            | QItemSelectionModel::Rows);
    view->scrollTo(index, QAbstractItemView::PositionAtCenter);
    view->setFocus();
}

bool MainWindow::isLocationEditing() const
{
    return m_breadcrumb && m_breadcrumb->isEditing();
}

void MainWindow::goBack()
{
    if (m_backStack.isEmpty())
        return;
    const QUrl target = m_backStack.takeLast();
    m_forwardStack.append(m_current);
    navigateTo(target, false);
}

void MainWindow::goForward()
{
    if (m_forwardStack.isEmpty())
        return;
    const QUrl target = m_forwardStack.takeLast();
    m_backStack.append(m_current);
    navigateTo(target, false);
}

void MainWindow::goUp()
{
    // Jangan pernah keluar melewati akar mount remote (arahnya runtime dir);
    // kembali ke Home sebagai gantinya.
    const QString mountPoint = currentMountPoint();
    if (!mountPoint.isEmpty()) {
        const QString path = QDir::cleanPath(m_current.toLocalFile());
        if (path == mountPoint) {
            navigateTo(QUrl::fromLocalFile(QDir::homePath()));
            return;
        }
    }

    const QUrl parent = Fs::parentOf(m_current);
    if (!parent.isEmpty())
        navigateTo(parent);
}

void MainWindow::refresh()
{
    m_model->refresh();
    m_columnsView->refresh();
}

void MainWindow::confirmEmptyTrash()
{
    const auto answer = HiveMessageBox::question(
        this, tr("Empty Trash"),
        tr("Permanently delete all items in the Trash?"),
        HiveMessageBox::Yes | HiveMessageBox::No, HiveMessageBox::No);
    if (answer != HiveMessageBox::Yes)
        return;

    QString err;
    if (!Fs::emptyTrash(&err)) {
        HiveMessageBox::warning(this, tr("Empty Trash Failed"),
                             err.isEmpty() ? tr("Could not empty the Trash.") : err);
        return;
    }
    refresh();
    // Trash kini kosong: ikon panel kembali ke versi kosong.
    if (m_sidebar)
        m_sidebar->refreshTrashIcon();
}

void MainWindow::openEntry(const QUrl &url)
{
    if (m_model->isDirectory(url)) {
        navigateTo(url);
        return;
    }

    if (Fs::isAppImageFile(url)) {
        if (Fs::isInApplicationsFolder(url)) {
            QString err;
            if (!Fs::runAppImage(url.toLocalFile(), &err) && !err.isEmpty()) {
                // best-effort: no modal spam
            }
        } else {
            showAppImageInstaller(url);
        }
        return;
    }

    Fs::openFile(url);
}

void MainWindow::setViewMode(int mode)
{
    m_mode = static_cast<ViewMode>(qBound(0, mode, 3));
    for (int i = 0; i < 4; ++i) {
        if (m_viewModeActions[i])
            m_viewModeActions[i]->setChecked(i == m_mode);
    }
    m_stack->setCurrentIndex(m_mode);
    m_toolbar->setViewMode(m_mode);

    if (m_mode == GalleryMode) {
        m_galleryView->refreshPreview();
        m_galleryView->setFocus();
    } else if (m_mode == ColumnsMode)
        m_columnsView->setFocus();
    else if (m_mode == ListMode)
        m_listView->setFocus();
    else
        m_iconView->setFocus();
}

void MainWindow::toggleSearch()
{
    if (m_toolbar->isSearchVisible()) {
        closeSearch();
        return;
    }
    m_toolbar->setSearchVisible(true);
}

void MainWindow::closeSearch()
{
    if (!m_toolbar->isSearchVisible())
        return;
    m_toolbar->clearSearch();
    m_toolbar->setSearchVisible(false);
    onSearchTextChanged(QString());
    setViewMode(m_mode);
}

void MainWindow::toggleHidden()
{
    m_showHidden = !m_showHidden;
    if (m_showHiddenAction)
        m_showHiddenAction->setChecked(m_showHidden);
    m_model->setShowHidden(m_showHidden);
    m_columnsView->setShowHidden(m_showHidden);
}

void MainWindow::toggleMaximized()
{
    if (isMaximized())
        showNormal();
    else
        showMaximized();
}

void MainWindow::selectAll()
{
    QWidget *w = m_stack->currentWidget();
    if (auto *v = qobject_cast<QAbstractItemView *>(w)) {
        v->selectAll();
        return;
    }
    // columns view handles its own internal views; focus it so Ctrl+A in child can work
    if (m_mode == ColumnsMode)
        m_columnsView->setFocus();
}

void MainWindow::focusAddressOrSearch()
{
    if (m_breadcrumb)
        m_breadcrumb->beginEditing();
}

void MainWindow::setLocationEditMode(bool editing)
{
    const bool enabled = !editing;
    for (QShortcut *shortcut : m_windowShortcuts)
        shortcut->setEnabled(enabled);
    for (QAction *action : m_shortcutActions)
        action->setEnabled(enabled);
}

QList<QUrl> MainWindow::selectedUrls() const
{
    QList<QUrl> urls;
    if (m_mode == ColumnsMode)
        return m_columnsView->selectedUrls();
    QAbstractItemView *view = nullptr;
    if (m_mode == IconMode) view = m_iconView;
    else if (m_mode == ListMode) view = m_listView;
    else if (m_mode == GalleryMode) view = m_galleryView->findChild<QAbstractItemView *>();
    if (!view || !view->selectionModel()) return urls;
    const QModelIndexList indexes = view->selectionModel()->selectedIndexes();
    for (const QModelIndex &idx : indexes) {
        if (idx.column() != 0) continue;
        const QUrl u = idx.data(DirectoryModel::UrlRole).toUrl();
        if (u.isValid() && !urls.contains(u)) urls.append(u);
    }
    return urls;
}

void MainWindow::copyUrls(const QList<QUrl> &urls)
{
    if (urls.isEmpty()) return;
    const QList<QUrl> resolved = Fs::localUrlsFor(urls);
    m_clipboardUrls = resolved;
    m_clipboardCut = false;
    auto *mime = new QMimeData;
    mime->setUrls(resolved);
    {
        QByteArray g = "copy";
        for (const QUrl &u : resolved) g += "\n" + u.toEncoded();
        mime->setData(QStringLiteral("x-special/gnome-copied-files"), g);
    }
    mime->setData(QStringLiteral("application/x-kde-cutselection"), QByteArray("0"));
    QApplication::clipboard()->setMimeData(mime);
}

void MainWindow::cutUrls(const QList<QUrl> &urls)
{
    if (urls.isEmpty()) return;
    const QList<QUrl> resolved = Fs::localUrlsFor(urls);
    m_clipboardUrls = resolved;
    m_clipboardCut = true;
    auto *mime = new QMimeData;
    mime->setUrls(resolved);
    {
        QByteArray g = "cut";
        for (const QUrl &u : resolved) g += "\n" + u.toEncoded();
        mime->setData(QStringLiteral("x-special/gnome-copied-files"), g);
    }
    QByteArray ba("cut\n");
    for (const QUrl &u : resolved) ba += u.toEncoded() + '\n';
    mime->setData(QStringLiteral("application/x-kde-cutselection"), ba);
    QApplication::clipboard()->setMimeData(mime);
}

void MainWindow::copySelection()
{
    if (m_toolbar->isSearchVisible()) {
        if (auto *le = m_toolbar->findChild<QLineEdit *>()) {
            if (le->hasFocus()) { le->copy(); return; }
        }
    }
    copyUrls(selectedUrls());
}

void MainWindow::cutSelection()
{
    if (m_toolbar->isSearchVisible()) {
        if (auto *le = m_toolbar->findChild<QLineEdit *>()) {
            if (le->hasFocus()) { le->cut(); return; }
        }
    }
    cutUrls(selectedUrls());
}

void MainWindow::pasteInto(const QUrl &destDir)
{
    const QMimeData *mime = QApplication::clipboard()->mimeData();
    QList<QUrl> urls = m_clipboardUrls;
    bool cut = m_clipboardCut;
    if (mime && mime->hasUrls()) {
        urls = mime->urls();
        const QByteArray cutData = mime->data(QStringLiteral("application/x-kde-cutselection"));
        const QByteArray gnomeData = mime->data(QStringLiteral("x-special/gnome-copied-files"));
        if (!cutData.isEmpty())
            cut = cutData.startsWith("cut") || cutData.startsWith("1");
        else if (!gnomeData.isEmpty())
            cut = gnomeData.startsWith("cut");
        else
            cut = false;
    }
    if (urls.isEmpty()) return;
    if (Fs::isTrashDirectory(destDir) || Fs::isTrashUrl(destDir)) {
        QString err;
        if (Fs::moveToTrash(urls, &err)) {
            refresh();
            if (m_sidebar) m_sidebar->refreshTrashIcon();
            if (cut) {
                m_clipboardUrls.clear();
                m_clipboardCut = false;
                if (QApplication::clipboard()->mimeData() == mime)
                    QApplication::clipboard()->clear();
            }
        } else if (!err.isEmpty()) {
            HiveMessageBox::warning(this, tr("Move to Trash Failed"), err);
        }
        return;
    }
    if (!destDir.isLocalFile()) return;
    const OperationPlan plan = planFileOperation(this, urls, destDir);
    if (!plan.proceed) return;
    runFileOperation(plan.urls, destDir, cut ? Qt::MoveAction : Qt::CopyAction,
                     cut ? mime : nullptr, plan.policy);
}

void MainWindow::releaseDropHighlights()
{
    if (m_iconView)
        m_iconView->releaseDropHighlight();
    if (m_listView)
        m_listView->releaseDropHighlight();
    // ColumnsView memakai beberapa DropListView dan GalleryView memakai satu
    // strip; semuanya memakai FolderDropAnimator yang sama. DropListView tidak
    // punya Q_OBJECT, jadi cocokkan lewat dynamic_cast.
    const QList<QAbstractItemView *> itemViews = findChildren<QAbstractItemView *>();
    for (QAbstractItemView *view : itemViews) {
        if (auto *dropView = dynamic_cast<DropListView *>(view))
            dropView->releaseDropHighlight();
    }
}

void MainWindow::handleFilesDropped(const DragDrop::DropInfo &info)
{
    if (info.urls.isEmpty()) {
        releaseDropHighlights();
        return;
    }
    if (Fs::isTrashDirectory(info.dest) || Fs::isTrashUrl(info.dest)) {
        QString err;
        if (Fs::moveToTrash(info.urls, &err)) {
            refresh();
            if (m_sidebar) m_sidebar->refreshTrashIcon();
        } else if (!err.isEmpty()) {
            HiveMessageBox::warning(this, tr("Move to Trash Failed"), err);
        }
        releaseDropHighlights();
        return;
    }
    if (!info.dest.isLocalFile()) {
        releaseDropHighlights();
        return;
    }

    if (!info.showMenu) {
        const OperationPlan plan = planFileOperation(this, info.urls, info.dest);
        if (!plan.proceed) { refresh(); releaseDropHighlights(); return; }
        // A drag originating from this window never clears the clipboard.
        runFileOperation(plan.urls, info.dest, info.action, nullptr, plan.policy);
        releaseDropHighlights();
        return;
    }

    // Tanpa modifier: tampilkan menu seperti file manager pada umumnya.
    // Menu TIDAK boleh dibuka di dalam handler drop: selama sesi drag masih
    // aktif, QDrag memegang grab mouse sehingga popup tidak menerima event
    // hover dan tidak ada item yang tersorot. Tunda sampai drag selesai.
    QTimer::singleShot(0, this, [this, info] {
        showDropActionMenu(info);
    });
}

void MainWindow::showDropActionMenu(const DragDrop::DropInfo &info)
{
    if (info.urls.isEmpty()) {
        releaseDropHighlights();
        return;
    }
    if (Fs::isTrashDirectory(info.dest) || Fs::isTrashUrl(info.dest)) {
        QString err;
        if (Fs::moveToTrash(info.urls, &err)) {
            refresh();
            if (m_sidebar) m_sidebar->refreshTrashIcon();
        } else if (!err.isEmpty()) {
            HiveMessageBox::warning(this, tr("Move to Trash Failed"), err);
        }
        releaseDropHighlights();
        return;
    }
    if (!info.dest.isLocalFile()) {
        releaseDropHighlights();
        return;
    }

    // Parent view membuat popup berperilaku benar di Wayland dan multi-monitor.
    QWidget *menuParent = info.source ? info.source : this;
    auto *menu = new QMenu(menuParent);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setMouseTracking(true);
    stylePopupMenu(menu);
    // Folder tujuan tetap terbuka selama menu aksi tampil; tutup animasinya
    // begitu menu hilang (baik karena memilih aksi maupun Cancel/Escape).
    connect(menu, &QMenu::aboutToHide, this, &MainWindow::releaseDropHighlights);
    // Ikon tema Breeze + shortcut yang tampil di menu dan bisa langsung ditekan.
    auto addAction = [menu](const QString &icon, const QString &text,
                            const QKeySequence &shortcut) {
        QAction *act = menu->addAction(breeze(icon), text);
        act->setShortcut(shortcut);
        return act;
    };
    QAction *copyAct = addAction(QStringLiteral("edit-copy"), tr("Copy Here"),
                                 QKeySequence::Copy);
    // Drop ke folder asal: sumber dan tujuan sama persis, jadi move tidak akan
    // melakukan apa pun. Opsi itu tidak ditampilkan sama sekali.
    bool sameFolder = true;
    const QString destPath = QDir::cleanPath(info.dest.toLocalFile());
    for (const QUrl &u : info.urls) {
        if (!u.isLocalFile()
            || QDir::cleanPath(QFileInfo(u.toLocalFile()).absolutePath()) != destPath) {
            sameFolder = false;
            break;
        }
    }
    QAction *moveAct = sameFolder ? nullptr
                                  : addAction(QStringLiteral("edit-cut"), tr("Move Here"),
                                              QKeySequence::Cut);
    QAction *linkAct = addAction(QStringLiteral("edit-link"), tr("Link Here"),
                                 QKeySequence(QStringLiteral("Ctrl+Shift+L")));
    menu->addSeparator();
        QAction *cancelAct = addAction(QStringLiteral("dialog-cancel"), tr("Cancel"),
                                   QKeySequence(Qt::Key_Escape));
    // Lebarkan menu sedikit: label dan kolom shortcut jadi lebih berjarak.
    menu->setMinimumWidth(menu->sizeHint().width() + 22);

    // Default selaras dengan aksi yang diusulkan (mis. drag dari cut = move).
    QAction *def = (info.action == Qt::MoveAction && moveAct) ? moveAct
                 : (info.action == Qt::LinkAction) ? linkAct
                                                   : copyAct;
    menu->setDefaultAction(def);

    connect(menu, &QMenu::triggered, this,
            [this, urls = info.urls, destDir = info.dest,
             copyAct, moveAct, linkAct, cancelAct](QAction *chosen) {
        if (!chosen || chosen == cancelAct)
            return;
        Qt::DropAction chosenAction = Qt::CopyAction;
        if (chosen == moveAct) chosenAction = Qt::MoveAction;
        else if (chosen == linkAct) chosenAction = Qt::LinkAction;
        else if (chosen != copyAct) return;

        // Jalankan setelah popup benar-benar tertutup (grab-nya sudah lepas),
        // agar dialog konflik yang mungkin muncul tetap bisa dioperasikan.
        QTimer::singleShot(0, this, [this, urls, destDir, chosenAction] {
            const OperationPlan plan = planFileOperation(this, urls, destDir);
            if (!plan.proceed) { refresh(); return; }
            runFileOperation(plan.urls, destDir, chosenAction, nullptr, plan.policy);
        });
    });

    // Posisi global berasal dari QDropEvent di view (viewport()->mapToGlobal),
    // bukan QCursor::pos(). Geser seperlunya agar seluruh menu tetap di layar.
    QPoint menuPos = info.globalPos;
    const QSize menuSize = menu->sizeHint();
    QScreen *screen = QGuiApplication::screenAt(info.globalPos);
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (screen) {
        const QRect avail = screen->availableGeometry();
        if (menuPos.x() + menuSize.width() > avail.right() + 1)
            menuPos.setX(qMax(avail.left(), avail.right() + 1 - menuSize.width()));
        if (menuPos.x() < avail.left())
            menuPos.setX(avail.left());
        if (menuPos.y() + menuSize.height() > avail.bottom() + 1)
            menuPos.setY(qMax(avail.top(), avail.bottom() + 1 - menuSize.height()));
        if (menuPos.y() < avail.top())
            menuPos.setY(avail.top());
    }

    // popup() non-blocking: event loop pemilik drop tetap berjalan sehingga
    // grab mouse drag dilepas dan menu bisa menerima hover seperti biasa.
    menu->popup(menuPos);

    // Sorot langsung item di bawah kursor tanpa menunggu gerakan mouse.
    QTimer::singleShot(0, menu, [menu] {
        if (!menu->isVisible())
            return;
        const QPoint local = menu->mapFromGlobal(QCursor::pos());
        if (menu->rect().contains(local))
            menu->setActiveAction(menu->actionAt(local));
    });
}

void MainWindow::runFileOperation(const QList<QUrl> &urls, const QUrl &destDir,
                                  Qt::DropAction action, const QMimeData *clipboardToClear,
                                  Fs::ExistingPolicy existing)
{
    // URL trash dikonversi ke path lokal yang mendasarinya, sehingga copy/move
    // keluar dari Trash bekerja seperti file biasa.
    QList<QUrl> resolvedUrls;
    resolvedUrls.reserve(urls.size());
    for (const QUrl &u : urls) {
        if (Fs::isTrashUrl(u)) {
            const QString local = Fs::trashedLocalPath(u);
            if (!local.isEmpty())
                resolvedUrls.append(QUrl::fromLocalFile(local));
        } else {
            resolvedUrls.append(u);
        }
    }
    if (resolvedUrls.isEmpty())
        resolvedUrls = urls;

    const int total = resolvedUrls.size();
    const QUrl dest = destDir;
    const bool move = action == Qt::MoveAction;
    const bool link = action == Qt::LinkAction;
    const QString verb = move ? tr("Moving") : (link ? tr("Linking") : tr("Copying"));
    qint64 totalBytes = 0;
    if (!link) {
        for (const QUrl &u : resolvedUrls)
            if (u.isLocalFile()) totalBytes += Fs::totalSizeOfPath(u.toLocalFile());
    }
    const QString initialLabel = totalBytes > 0
        ? QStringLiteral("%1 0% (0 B / %2)").arg(verb, Fs::formatSize(totalBytes))
        : (move ? tr("Moving %n item(s)...", "", total)
                : (link ? tr("Linking %n item(s)...", "", total)
                        : tr("Copying %n item(s)...", "", total)));
    const int progressId = m_sidebar->beginCopyProgress(initialLabel, totalBytes > 0 ? 1000 : 0);
    Sidebar *sidebar = m_sidebar;

    auto *watcher = new QFutureWatcher<QPair<bool, QString>>(this);
    connect(m_sidebar, &Sidebar::copyCancelRequested, watcher, [watcher, progressId](int id) {
        if (id == progressId) watcher->cancel();
    });
    connect(watcher, &QFutureWatcher<QPair<bool, QString>>::finished, this,
            [this, watcher, progressId, clipboardToClear]() {
        const auto result = watcher->result();
        const bool cancelled = watcher->isCanceled();
        watcher->deleteLater();
        m_sidebar->endCopyProgress(progressId);
        if (cancelled) { refresh(); return; }
        if (result.first) {
            if (clipboardToClear && QApplication::clipboard()->mimeData() == clipboardToClear) {
                m_clipboardUrls.clear(); m_clipboardCut = false; QApplication::clipboard()->clear();
            }
            refresh();
        } else {
            HiveMessageBox::warning(this, tr("Operation Failed"),
                                 result.second.isEmpty() ? tr("Could not complete the operation.") : result.second);
        }
    });

    auto future = QtConcurrent::run([resolvedUrls, dest, action, verb, progressId, sidebar, watcher, totalBytes, existing]() -> QPair<bool, QString> {
        const qint64 scale = 1000;
        qint64 lastPosted = -1;
        auto report = [&](qint64 done) {
            if (totalBytes <= 0) return;
            const qint64 pct = qMin(scale, done * scale / totalBytes);
            if (pct == lastPosted) return;
            lastPosted = pct;
            QMetaObject::invokeMethod(sidebar, [sidebar, progressId, pct, done, totalBytes, verb]() {
                const QString label = QStringLiteral("%1 %2% (%3 / %4)")
                    .arg(verb).arg(pct / 10).arg(Fs::formatSize(done), Fs::formatSize(totalBytes));
                sidebar->updateCopyProgress(progressId, int(pct), 1000, label);
            }, Qt::QueuedConnection);
        };

        qint64 base = 0;
        for (const QUrl &u : resolvedUrls) {
            if (watcher->isCanceled()) break;
            if (!u.isLocalFile()) continue;
            const qint64 itemTotal = action == Qt::LinkAction ? 0 : Fs::totalSizeOfPath(u.toLocalFile());
            QString e;
            bool itemOk = false;
            if (action == Qt::MoveAction) {
                itemOk = Fs::moveFileOrDir(u.toLocalFile(), dest.toLocalFile(), &e,
                    [&](qint64 done, qint64) -> bool {
                        if (watcher->isCanceled()) return false;
                        report(base + done); return true;
                    }, existing);
            } else if (action == Qt::LinkAction) {
                itemOk = Fs::linkFileOrDir(u.toLocalFile(), dest.toLocalFile(), &e);
            } else {
                itemOk = Fs::copyFileOrDir(u.toLocalFile(), dest.toLocalFile(), &e,
                    [&](qint64 done, qint64) -> bool {
                        if (watcher->isCanceled()) return false;
                        report(base + done); return true;
                    }, existing);
            }
            if (!itemOk) {
                if (watcher->isCanceled()) break;
                return {false, e};
            }
            if (action == Qt::MoveAction && Fs::isInTrash(u)) {
                Fs::removeTrashInfoFor(u.toLocalFile());
            }
            base += itemTotal;
            report(base);
        }
        return {true, QString()};
    });
    watcher->setFuture(future);
}

void MainWindow::pasteClipboard()
{
    if (m_toolbar->isSearchVisible()) {
        if (auto *le = m_toolbar->findChild<QLineEdit *>()) {
            if (le->hasFocus()) { le->paste(); return; }
        }
    }
    QUrl dest = m_current;
    if (m_mode == ColumnsMode) {
        const QUrl paneDir = m_columnsView->currentDirectory();
        if (paneDir.isValid()) dest = paneDir;
    }
    pasteInto(dest);
}

void MainWindow::onSearchTextChanged(const QString &text)
{
    m_model->setFilterText(text);
    m_columnsView->setFilterText(text);
}

void MainWindow::onSortRequested(int column, Qt::SortOrder order)
{
    m_model->sortBy(column, order);
    m_columnsView->setSort(column, order);
    m_toolbar->setSortState(column, order);
}

void MainWindow::showAppImageInstaller(const QUrl &appImageUrl)
{
    auto *dlg = new AppImageInstallerDialog(appImageUrl, this);
    connect(dlg, &AppImageInstallerDialog::installed, this, [this](const QString &, const QString &) {
        refresh();
    });
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->show();
}

void MainWindow::showEntryContextMenu(const QUrl &url, const QPoint &globalPos)
{
    const QList<QUrl> sel = selectedUrls();
    const QList<QUrl> targets = sel.contains(url) ? sel : QList<QUrl>{url};
    const bool inTrash = Fs::isTrashUrl(url) || Fs::isInTrash(url);

    if (!url.isValid() || (!url.isLocalFile() && !inTrash))
        return;

    QMenu menu(this);
    stylePopupMenu(&menu);
    m_contextTargets = targets;

    if (inTrash) {
        QAction *restoreAct = menu.addAction(breeze(QStringLiteral("edit-undo")), tr("Restore"), this, [this, targets]() {
            QString err;
            if (!Fs::restoreFromTrash(targets, &err)) {
                HiveMessageBox::warning(this, tr("Restore Failed"),
                                     err.isEmpty() ? tr("Could not restore items.") : err);
                return;
            }
            refresh();
            // Restore bisa mengosongkan Trash: sesuaikan ikon panel.
            if (m_sidebar)
                m_sidebar->refreshTrashIcon();
        });
        restoreAct->setEnabled(!targets.isEmpty());

        // Delete Permanently hanya lewat shortcut Shift+Delete, tidak ditampilkan di menu.
        m_deletePermanentlyAction->setEnabled(!targets.isEmpty());

        menu.addSeparator();
        menu.addAction(breeze(QStringLiteral("document-properties")), tr("Properties"), this, [this, url]() {
            const QString path = Fs::trashedLocalPath(url);
            if (!path.isEmpty())
                PropertiesDialog::showForPath(path, this);
            else
                PropertiesDialog::showFor(url, this);
        });
        menu.exec(globalPos);
        restoreContextActions();
        return;
    }

    if (m_current.scheme() == QLatin1String("applications")) {
        showApplicationContextMenu(url, globalPos);
        return;
    }

    const QFileInfo fi(url.toLocalFile());
    const bool isDir = fi.isDir();
    const bool isAppImage = Fs::isAppImageFile(url);
    const bool inApps = Fs::isInApplicationsFolder(url);

    // Open / AppImage actions (Explorer-like top group)
    QAction *openAct = menu.addAction(breeze(QStringLiteral("document-open")), tr("Open"), this, [this, url]() { openEntry(url); });
    QFont openFont = openAct->font(); openFont.setBold(true); openAct->setFont(openFont);
    if (!isDir) {
        QMenu *openWithMenu = menu.addMenu(breeze(QStringLiteral("document-open")), tr("Open with"));
        stylePopupMenu(openWithMenu);
        const QString desktop = Fs::defaultDesktopForPath(url.toLocalFile());
        if (!desktop.isEmpty()) {
            const QString appName = Fs::appNameForDesktop(desktop);
            openWithMenu->addAction(breeze(QStringLiteral("document-open")), appName.isEmpty() ? tr("Default application") : appName, this, [this, url, desktop]() {
                QString err;
                if (!Fs::openWithDesktop(desktop, url.toLocalFile(), &err))
                    HiveMessageBox::warning(this, tr("Open with"), err.isEmpty() ? tr("Failed to launch application.") : err);
            });
            openWithMenu->addSeparator();
        }
        openWithMenu->addAction(breeze(QStringLiteral("document-open")), tr("Choose application…"), this, [this, url]() {
            const QString program = QFileDialog::getOpenFileName(
                this, tr("Choose application"), QString(),
                tr("Executables (*);;All Files (*)"));
            if (program.isEmpty())
                return;
            QString err;
            if (!Fs::openFileWith(url.toLocalFile(), program, &err))
                HiveMessageBox::warning(this, tr("Open with"), err.isEmpty() ? tr("Failed to launch.") : err);
        });
    }
    if (isAppImage) {
        menu.addAction(breeze(QStringLiteral("system-run")), tr("Run AppImage"), this, [url]() { QString err; Fs::runAppImage(url.toLocalFile(), &err); });
        if (!inApps)
            menu.addAction(breeze(QStringLiteral("preferences-system")), tr("Integrate into Applications"), this, [this, url]() { showAppImageInstaller(url); });
        else
            menu.addAction(breeze(QStringLiteral("edit-delete")), tr("Uninstall AppImage"), this, [this, url]() { uninstallAppImageFromFolder(url); });
        menu.addAction(breeze(QStringLiteral("archive-extract")), tr("Extract AppImage Contents"), this, [this, url]() {
            QString err;
            const QString dir = Fs::extractAppImageContents(url.toLocalFile(), &err);
            if (dir.isEmpty()) HiveMessageBox::warning(this, tr("Extraction Error"), err.isEmpty() ? tr("Failed to extract AppImage.") : err);
            else { HiveMessageBox::information(this, tr("AppImage Extracted"), tr("Contents extracted to \"%1\".").arg(QDir(dir).dirName())); refresh(); }
        });
    }

    // BeeRAR archive actions
    if (!Fs::beeRARExecutable().isEmpty()) {
        QStringList archives;
        QStringList localTargets;
        for (const QUrl &u : targets) {
            if (!u.isLocalFile())
                continue;
            localTargets << u.toLocalFile();
            if (Fs::isArchiveFile(u))
                archives << u.toLocalFile();
        }
        const auto runBeeRAR = [this](const QStringList &args) {
            QString err;
            if (!Fs::runBeeRAR(args, &err) && !err.isEmpty())
                HiveMessageBox::warning(this, tr("BeeRAR"), err);
        };
        if (!archives.isEmpty()) {
            QMenu *beeMenu = menu.addMenu(breeze(QStringLiteral("package-x-generic")), tr("BeeRAR"));
            stylePopupMenu(beeMenu);
            if (archives.size() == 1)
                beeMenu->addAction(breeze(QStringLiteral("archive-extract")), tr("Open archive"), this, [runBeeRAR, archives]() { runBeeRAR(archives); });
            beeMenu->addAction(breeze(QStringLiteral("archive-extract")), tr("Extract here"), this, [runBeeRAR, archives]() {
                QStringList args{QStringLiteral("--extract-here")};
                args += archives;
                runBeeRAR(args);
            });
            beeMenu->addAction(breeze(QStringLiteral("archive-extract")), tr("Extract to folder"), this, [runBeeRAR, archives]() {
                QStringList args{QStringLiteral("--extract-to-folder")};
                args += archives;
                runBeeRAR(args);
            });
        } else if (!localTargets.isEmpty()) {
            menu.addAction(breeze(QStringLiteral("package-x-generic")), tr("Add to new archive (BeeRAR)"), this, [runBeeRAR, localTargets]() {
                QStringList args{QStringLiteral("--add")};
                args += localTargets;
                runBeeRAR(args);
            });
        }
    }

    menu.addSeparator();

    if (isDir) {
        menu.addAction(breeze(QStringLiteral("utilities-terminal")), tr("Open Terminal Here"), this, [this, url]() {
            QString err;
            if (!Fs::openTerminal(url.toLocalFile(), &err))
                HiveMessageBox::warning(this, tr("Open Terminal"),
                                     err.isEmpty() ? tr("Failed to open terminal.") : err);
        });
        menu.addSeparator();
    }

    if (isDir && url.isLocalFile()) {
        // Klik kanan pada folder standar (Desktop/Music/Pictures/Public/
        // Templates/Videos) dapat menampilkan/menyembunyikan barisnya di
        // panel samping; status tersimpan permanen (Sidebar/QSettings).
        const QString folderPath = QDir::cleanPath(url.toLocalFile());
        struct StandardFolder { QStandardPaths::StandardLocation loc; const char *label; };
        const QList<StandardFolder> standardDirs = {
            {QStandardPaths::DesktopLocation, "Desktop"},
            {QStandardPaths::MusicLocation, "Music"},
            {QStandardPaths::PicturesLocation, "Pictures"},
            {QStandardPaths::PublicShareLocation, "Public"},
            {QStandardPaths::TemplatesLocation, "Templates"},
            {QStandardPaths::MoviesLocation, "Videos"},
        };
        // Folder Home/Documents/Downloads selalu tampil: tidak perlu aksi.
        for (const StandardFolder &sd : standardDirs) {
            const QString stdPath = QDir::cleanPath(QStandardPaths::writableLocation(sd.loc));
            if (folderPath.compare(stdPath, Qt::CaseInsensitive) == 0) {
                const bool shown = m_sidebar->isStandardRowVisible(url);
                QAction *toggleAct = menu.addAction(
                    breeze(QStringLiteral("view-choose")),
                    shown ? tr("Hide in Side Panel") : tr("Show in Side Panel"),
                    this, [this, url, shown]() {
                        m_sidebar->setStandardRowVisible(url, !shown);
                    });
                toggleAct->setCheckable(true);
                toggleAct->setChecked(shown);
                break;
            }
        }
    }

    // Cut/Copy/Paste group
    QAction *cutAct = menu.addAction(breeze(QStringLiteral("edit-cut")), tr("Cut"), this, [this, targets]() { cutUrls(targets); });
    QAction *copyAct = menu.addAction(breeze(QStringLiteral("edit-copy")), tr("Copy"), this, [this, targets]() { copyUrls(targets); });
    cutAct->setShortcut(QKeySequence::Cut);
    copyAct->setShortcut(QKeySequence::Copy);
    cutAct->setEnabled(!targets.isEmpty());
    copyAct->setEnabled(!targets.isEmpty());

    QUrl pasteDest = m_current;
    if (isDir) pasteDest = url;
    else if (m_mode == ColumnsMode) { const QUrl pd = m_columnsView->currentDirectory(); if (pd.isValid()) pasteDest = pd; }
    QAction *pasteAct = menu.addAction(breeze(QStringLiteral("edit-paste")), tr("Paste"), this, [this, pasteDest]() { pasteInto(pasteDest); });
    pasteAct->setShortcut(QKeySequence::Paste);
    const QMimeData *cm = QApplication::clipboard()->mimeData();
    pasteAct->setEnabled(cm && cm->hasUrls() && pasteDest.isLocalFile());

    menu.addSeparator();

    QAction *copyPathAct = menu.addAction(breeze(QStringLiteral("edit-copy")), tr("Copy as path"), this, [targets]() {
        QStringList paths;
        for (const QUrl &u : targets) if (u.isLocalFile()) paths << u.toLocalFile();
        QApplication::clipboard()->setText(paths.join(QLatin1Char('\n')));
    });
    copyPathAct->setEnabled(!targets.isEmpty());

    m_renameAction->setEnabled(targets.size() == 1);
    m_deleteAction->setEnabled(!targets.isEmpty());
    m_deletePermanentlyAction->setEnabled(!targets.isEmpty());
    menu.addAction(m_renameAction);
    menu.addAction(m_deleteAction);
    // Delete Permanently hanya lewat shortcut Shift+Delete.

    menu.addSeparator();
    menu.addAction(breeze(QStringLiteral("document-properties")), tr("Properties"), this, [this, url]() {
        PropertiesDialog::showFor(url, this);
    });

    menu.exec(globalPos);
    restoreContextActions();
}

void MainWindow::showApplicationContextMenu(const QUrl &url, const QPoint &globalPos)
{
    // Entri di Applications adalah file .desktop: menunya berisi aksi aplikasi,
    // bukan aksi file biasa (cut/rename/delete/open with).
    const QString path = url.toLocalFile();
    const QFileInfo info(path);
    const QString appLabel = info.completeBaseName();
    const bool userEntry = Fs::isUserDesktopEntry(path);
    const QString package = userEntry ? QString() : Fs::packageOwningPath(path);

    QMenu menu(this);
    stylePopupMenu(&menu);
    m_contextTargets = {url};

    QAction *openAct = menu.addAction(breeze(QStringLiteral("document-open")), tr("Open"),
                                      this, [this, url]() { openEntry(url); });
    QFont openFont = openAct->font();
    openFont.setBold(true);
    openAct->setFont(openFont);

    menu.addAction(breeze(QStringLiteral("pin")), tr("Add to Task Manager"), this, [this, url]() {
        // Sukses tidak perlu dialog: ikonnya langsung terlihat di panel. Dialog
        // hanya untuk kegagalan, agar penyebabnya jelas.
        QString err;
        if (!Fs::pinToTaskManager(url.toLocalFile(), &err)) {
            HiveMessageBox::warning(this, tr("Add to Task Manager"),
                                    err.isEmpty() ? tr("Could not pin this application.") : err);
        }
    });

    QAction *uninstallAct = menu.addAction(breeze(QStringLiteral("edit-delete")),
                                           tr("Uninstall application"), this,
                                           [this, url, package, userEntry]() {
        uninstallApplication(url, package, userEntry);
    });
    uninstallAct->setEnabled(userEntry || !package.isEmpty());

    menu.addSeparator();
    menu.addAction(breeze(QStringLiteral("document-properties")), tr("Properties"), this,
                   [this, url]() { PropertiesDialog::showFor(url, this); });

    menu.exec(globalPos);
    restoreContextActions();
}

void MainWindow::uninstallAppImageFromFolder(const QUrl &url)
{
    const QString path = url.toLocalFile();
    const QString fileName = QFileInfo(path).fileName();

    const auto answer = HiveMessageBox::question(
        this, tr("Uninstall AppImage"),
        tr("Remove \"%1\"? This permanently deletes the AppImage and its Applications entry; it cannot be undone.")
            .arg(fileName),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    // Entri integrasi dulu agar tidak ada menu yatim, lalu file-nya.
    Fs::removeIntegratedDesktopEntry(path);

    QString err;
    if (!Fs::uninstallAppImage(path, &err)) {
        HiveMessageBox::warning(this, tr("Uninstall AppImage"),
                                err.isEmpty() ? tr("Could not remove \"%1\".").arg(fileName) : err);
        return;
    }
    refresh();
}

void MainWindow::uninstallApplication(const QUrl &url, const QString &package, bool userEntry)
{
    const QString path = url.toLocalFile();
    const QString appLabel = QFileInfo(path).completeBaseName();

    if (userEntry) {
        // AppImage terintegrasi Hive: uninstall pdf tidak cukup menghapus
        // entrinya — file .AppImage di ~/Applications ikut dihapus.
        const QString appImage = Fs::appImageExecutableForDesktop(path);
        const auto answer = HiveMessageBox::question(
            this, tr("Uninstall application"),
            appImage.isEmpty()
                ? tr("Remove the desktop entry \"%1\" from Applications? The application itself is not deleted.")
                      .arg(appLabel)
                : tr("Remove \"%1\"? This deletes both the desktop entry and the AppImage file \"%2\".")
                      .arg(appLabel, QFileInfo(appImage).fileName()),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes)
            return;

        // Urutan penting: entri dulu, lalu AppImage-nya. Bila AppImage gagal
        // dihapus, entri tetap hilang sehingga tidak ada menu yatim.
        if (!QFile::remove(path)) {
            HiveMessageBox::warning(this, tr("Uninstall application"),
                                    tr("Could not remove \"%1\".").arg(appLabel));
            return;
        }
        if (!appImage.isEmpty()) {
            QString removeError;
            if (!Fs::uninstallAppImage(appImage, &removeError)) {
                HiveMessageBox::warning(this, tr("Uninstall application"),
                                        tr("The desktop entry was removed, but the AppImage could not be deleted: %1")
                                            .arg(removeError));
            }
        }
        refresh();
        return;
    }

    if (package.isEmpty())
        return;

    const auto answer = HiveMessageBox::question(
        this, tr("Uninstall application"),
        tr("Remove the package \"%1\"? This needs administrator privileges and cannot be undone.")
            .arg(package),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    // Spinner di ikon aplikasi selama paket dihapus (bisa butuh beberapa detik).
    m_model->setItemBusy(url, true);

    auto *proc = new QProcess(this);
    connect(proc, &QProcess::finished, this,
            [this, proc, package, url](int exitCode, QProcess::ExitStatus status) {
        m_model->setItemBusy(url, false);
        const QString err = QString::fromLocal8Bit(proc->readAllStandardError()).trimmed();
        proc->deleteLater();
        if (status != QProcess::NormalExit || exitCode != 0) {
            HiveMessageBox::warning(this, tr("Uninstall Failed"),
                                    err.isEmpty()
                                        ? tr("Could not remove the package \"%1\".").arg(package)
                                        : err.right(600));
            return;
        }
        refresh();
    });
    connect(proc, &QProcess::errorOccurred, this, [this, proc, url](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart)
            return;
        m_model->setItemBusy(url, false);
        proc->deleteLater();
        HiveMessageBox::warning(this, tr("Uninstall Failed"),
                                tr("Could not start pkexec or apt-get."));
    });
    proc->start(QStringLiteral("pkexec"),
                {QStringLiteral("apt-get"), QStringLiteral("remove"), QStringLiteral("-y"), package});
}

void MainWindow::showBackgroundContextMenu(const QPoint &globalPos)
{
    QUrl dest = m_current;
    if (m_mode == ColumnsMode) {
        const QUrl pd = m_columnsView->currentDirectory();
        if (pd.isValid()) dest = pd;
    }
    QMenu menu(this);
    stylePopupMenu(&menu);

    // View / Sort / Refresh group (Explorer-like)
    QMenu *viewMenu = menu.addMenu(breeze(QStringLiteral("view-list-icons")), tr("View"));
    stylePopupMenu(viewMenu);
    viewMenu->addAction(breeze(QStringLiteral("view-list-icons")), tr("Icons"), this, [this]() { setViewMode(IconMode); })->setCheckable(true);
    viewMenu->actions().last()->setChecked(m_mode == IconMode);
    viewMenu->addAction(breeze(QStringLiteral("view-list-details")), tr("List"), this, [this]() { setViewMode(ListMode); })->setCheckable(true);
    viewMenu->actions().last()->setChecked(m_mode == ListMode);
    viewMenu->addAction(breeze(QStringLiteral("view-column")), tr("Columns"), this, [this]() { setViewMode(ColumnsMode); })->setCheckable(true);
    viewMenu->actions().last()->setChecked(m_mode == ColumnsMode);
    viewMenu->addAction(breeze(QStringLiteral("view-preview")), tr("Gallery"), this, [this]() { setViewMode(GalleryMode); })->setCheckable(true);
    viewMenu->actions().last()->setChecked(m_mode == GalleryMode);

    QMenu *sortMenu = menu.addMenu(breeze(QStringLiteral("view-sort-ascending")), tr("Sort by"));
    stylePopupMenu(sortMenu);
    auto addSort = [&](const QString &label, int col) {
        QAction *a = sortMenu->addAction(label, this, [this, col]() { onSortRequested(col, m_model->sortColumn() == col && m_model->sortOrder() == Qt::AscendingOrder ? Qt::DescendingOrder : Qt::AscendingOrder); });
        a->setCheckable(true);
        a->setChecked(m_model->sortColumn() == col);
    };
    addSort(tr("Name"), DirectoryModel::NameColumn);
    addSort(tr("Size"), DirectoryModel::SizeColumn);
    addSort(tr("Date modified"), DirectoryModel::ModifiedColumn);
    addSort(tr("Kind"), DirectoryModel::KindColumn);

    menu.addAction(breeze(QStringLiteral("view-refresh")), tr("Refresh"), this, [this]() { refresh(); });
    menu.addSeparator();

    if (Fs::isTrashUrl(dest) || Fs::isInTrash(dest)) {
        menu.addAction(breeze(QStringLiteral("user-trash")), tr("Empty Trash"), this, [this]() { confirmEmptyTrash(); });
        menu.addSeparator();
    }

    QAction *pasteAct = menu.addAction(breeze(QStringLiteral("edit-paste")), tr("Paste"), this, [this, dest]() { pasteInto(dest); });
    pasteAct->setShortcut(QKeySequence::Paste);
    const QMimeData *cm = QApplication::clipboard()->mimeData();
    pasteAct->setEnabled(cm && cm->hasUrls() && (dest.isLocalFile() || Fs::isTrashUrl(dest)));

    QAction *pasteShortcut = menu.addAction(breeze(QStringLiteral("link")), tr("Paste shortcut"), this, [this, dest]() {
        const QMimeData *md = QApplication::clipboard()->mimeData();
        if (!md || !md->hasUrls() || (!dest.isLocalFile() && !Fs::isTrashUrl(dest))) return;
        QString err;
        for (const QUrl &u : md->urls()) {
            if (!u.isLocalFile()) continue;
            if (!Fs::linkFileOrDir(u.toLocalFile(), dest.toLocalFile(), &err)) {
                HiveMessageBox::warning(this, tr("Paste Shortcut Failed"), err);
                break;
            }
        }
        refresh();
    });
    pasteShortcut->setEnabled(cm && cm->hasUrls() && dest.isLocalFile());

    menu.addSeparator();
    QMenu *newMenu = menu.addMenu(breeze(QStringLiteral("document-new")), tr("New"));
    stylePopupMenu(newMenu);
    newMenu->setEnabled(dest.isLocalFile());
    newMenu->addAction(breeze(QStringLiteral("folder-new")), tr("Folder"), this, [this, dest]() {
        QString err, name;
        if (!Fs::createNewFolder(dest, &err, &name)) {
            HiveMessageBox::warning(this, tr("New Folder"), err.isEmpty() ? tr("Could not create folder.") : err);
            return;
        }
        refresh();
        const QUrl newUrl = QUrl::fromLocalFile(QDir(dest.toLocalFile()).absoluteFilePath(name));
        QTimer::singleShot(50, this, [this, newUrl]() { startInlineRename({newUrl}); });
    });
    if (!Fs::beeRARExecutable().isEmpty()) {
        newMenu->addAction(breeze(QStringLiteral("package-x-generic")), tr("Archive (BeeRAR)"), this, [this]() {
            QString err;
            if (!Fs::runBeeRAR({QStringLiteral("--add")}, &err) && !err.isEmpty())
                HiveMessageBox::warning(this, tr("BeeRAR"), err);
        });
    }

    if (dest.isLocalFile()) {
        menu.addAction(breeze(QStringLiteral("utilities-terminal")), tr("Open Terminal Here"), this, [this, dest]() {
            QString err;
            if (!Fs::openTerminal(dest.toLocalFile(), &err))
                HiveMessageBox::warning(this, tr("Open Terminal"),
                                     err.isEmpty() ? tr("Failed to open terminal.") : err);
        });
    }

    menu.addSeparator();
    menu.addAction(breeze(QStringLiteral("document-properties")), tr("Properties"), this, [this, dest]() {
        PropertiesDialog::showFor(dest, this);
    });

    menu.exec(globalPos);
}

void MainWindow::restoreContextActions()
{
    m_contextTargets.clear();
    if (m_renameAction)
        m_renameAction->setEnabled(true);
    if (m_deleteAction)
        m_deleteAction->setEnabled(true);
    if (m_deletePermanentlyAction)
        m_deletePermanentlyAction->setEnabled(true);
}

void MainWindow::renameSelected()
{
    startInlineRename(m_contextTargets.isEmpty() ? selectedUrls() : m_contextTargets);
}

void MainWindow::startInlineRename(const QList<QUrl> &urls)
{
    if (urls.size() != 1)
        return;
    const QUrl url = urls.first();
    if (!url.isLocalFile() || Fs::isTrashUrl(url) || Fs::isInTrash(url))
        return;

    if (m_mode == ColumnsMode) {
        m_columnsView->editUrl(url);
        return;
    }

    QAbstractItemView *view = nullptr;
    if (m_mode == IconMode)
        view = m_iconView;
    else if (m_mode == ListMode)
        view = m_listView;
    else if (m_mode == GalleryMode)
        view = m_galleryView->findChild<QAbstractItemView *>();
    if (!view)
        return;

    const QModelIndex index = m_model->indexForUrl(url);
    if (!index.isValid())
        return;
    view->setFocus();
    view->setCurrentIndex(index);
    view->scrollTo(index);
    view->edit(index);
}

void MainWindow::performRename(const QUrl &url, const QString &name)
{
    if (!url.isLocalFile() || Fs::isTrashUrl(url) || Fs::isInTrash(url))
        return;
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || trimmed.contains(QLatin1Char('/')))
        return;
    const QFileInfo info(url.toLocalFile());
    if (trimmed == info.fileName())
        return;

    QString error;
    if (!Fs::renameEntry(url, trimmed, &error)) {
        HiveMessageBox::warning(this,
                             tr("Rename Failed"),
                             error.isEmpty() ? tr("Could not rename item.") : error);
        return;
    }
    refresh();
}

void MainWindow::deleteSelected()
{
    const QList<QUrl> urls = m_contextTargets.isEmpty() ? selectedUrls() : m_contextTargets;
    if (urls.isEmpty())
        return;
    for (const QUrl &url : urls) {
        if (Fs::isTrashUrl(url) || Fs::isInTrash(url)) {
            deleteUrls(urls, true);
            return;
        }
    }
    deleteUrls(urls, false);
}

void MainWindow::deletePermanentlySelected()
{
    const QList<QUrl> urls = m_contextTargets.isEmpty() ? selectedUrls() : m_contextTargets;
    deleteUrls(urls, true);
}

void MainWindow::deleteUrls(const QList<QUrl> &urls, bool permanent)
{
    if (urls.isEmpty())
        return;
    if (permanent && !confirmPermanentDelete(urls))
        return;

    QString error;
    const bool ok = permanent ? Fs::deletePermanently(urls, &error) : Fs::moveToTrash(urls, &error);
    if (!ok) {
        const QString fallback =
            permanent ? tr("Could not delete items.") : tr("Could not move items to Trash.");
        HiveMessageBox::warning(this, tr("Delete Failed"), error.isEmpty() ? fallback : error);
        return;
    }
    refresh();
    // Pendekatan Trash (moveToTrash) <-> kosong (delete permanen/restore)
    // mengubah ikon panel.
    if (m_sidebar)
        m_sidebar->refreshTrashIcon();
}

bool MainWindow::confirmPermanentDelete(const QList<QUrl> &urls)
{
    const QString text = urls.size() == 1
                             ? tr("Permanently delete the selected item? This cannot be undone.")
                             : tr("Permanently delete %1 selected items? This cannot be undone.")
                                   .arg(urls.size());
    return HiveMessageBox::question(this,
                                 tr("Delete Permanently"),
                                 text,
                                 HiveMessageBox::Yes | HiveMessageBox::Cancel,
                                 HiveMessageBox::Cancel)
           == HiveMessageBox::Yes;
}

void MainWindow::updateChrome()
{
    const QString title = displayTitle(m_current);
    m_toolbar->setTitle(title);
    m_toolbar->setCanGoBack(!m_backStack.isEmpty());
    m_toolbar->setCanGoForward(!m_forwardStack.isEmpty());
    m_toolbar->setTrashMode(Fs::isTrashUrl(m_current) || Fs::isInTrash(m_current));
    m_sidebar->setCurrentUrl(m_current);
    m_breadcrumb->setUrl(m_current);
    m_breadcrumb->setItemCount(m_model->entryCount());
    setWindowTitle(tr("%1 — Hive").arg(title));
}

void MainWindow::showConnectToServerDialog(const Remote::Target &prefill,
                                           const QString &error)
{
    if (m_connectDialog && m_connectDialog->isVisible()) {
        m_connectDialog->raise();
        m_connectDialog->activateWindow();
        if (!error.isEmpty())
            m_connectDialog->showError(error);
        return;
    }

    auto *dialog = new ConnectToServerDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    m_connectDialog = dialog;
    if (prefill.isValid())
        dialog->setTarget(prefill);
    if (!error.isEmpty())
        dialog->showError(error);
    connect(dialog, &ConnectToServerDialog::connected, this,
            [this](const Remote::Target &target) { navigateTo(target.startUrl()); });
    dialog->open();
    dialog->raise();
    dialog->activateWindow();
}

QString MainWindow::currentMountId() const
{
    if (!m_current.isLocalFile())
        return {};
    auto *mounts = RemoteMounts::instance();
    const QString local = m_current.toLocalFile();
    if (!mounts->isRemoteLocalPath(local))
        return {};
    const QUrl remote = mounts->remoteUrlForLocalPath(local);
    if (remote.isEmpty())
        return {};
    return Remote::idForRoot(Remote::rootUrlFor(remote));
}

QString MainWindow::currentMountPoint() const
{
    const QString id = currentMountId();
    return id.isEmpty() ? QString() : RemoteMounts::instance()->mountPointFor(id);
}

void MainWindow::pruneHistoryUnder(const QString &mountPoint)
{
    const auto under = [&mountPoint](const QUrl &url) {
        if (!url.isLocalFile())
            return false;
        const QString path = QDir::cleanPath(url.toLocalFile());
        return path == mountPoint || path.startsWith(mountPoint + QLatin1Char('/'));
    };
    m_backStack.erase(std::remove_if(m_backStack.begin(), m_backStack.end(), under),
                      m_backStack.end());
    m_forwardStack.erase(std::remove_if(m_forwardStack.begin(), m_forwardStack.end(), under),
                         m_forwardStack.end());
}

void MainWindow::handleRemoteGone(const QString &id, const QString &error, bool unexpected)
{
    if (!m_pendingRemoteUrl.isEmpty()
        && Remote::idForRoot(Remote::rootUrlFor(m_pendingRemoteUrl)) == id)
        m_pendingRemoteUrl = QUrl();

    const QString mountPoint = m_mountPoints.take(id);
    if (!mountPoint.isEmpty()) {
        pruneHistoryUnder(mountPoint);
        if (m_current.isLocalFile()) {
            const QString current = QDir::cleanPath(m_current.toLocalFile());
            if (current == mountPoint || current.startsWith(mountPoint + QLatin1Char('/')))
                navigateTo(QUrl::fromLocalFile(QDir::homePath()));
        }
    }
    updateChrome();

    if (unexpected && !error.isEmpty())
        HiveMessageBox::warning(this, tr("Connection Lost"), error);
}

void MainWindow::updateMaximizedChrome()
{
    const bool maximized = isMaximized();
    if (m_toolbar)
        m_toolbar->setWindowControlsVisible(!maximized);
    const QList<QWidget *> widgets = {m_frame, m_contentPanel, m_toolbar, m_sidebar, m_breadcrumb};
    for (QWidget *widget : widgets) {
        if (!widget)
            continue;
        // Nama "hiveMaximized": properti dinamis "maximized" tertutup oleh
        // meta-property QWidget, sehingga selector QSS tidak pernah cocok
        // untuk widget anak (sidebar selalu membaca false).
        widget->setProperty("hiveMaximized", maximized);
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
        widget->update();
    }
}

void MainWindow::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);

    if (m_globalMenuRequested || !m_menuRoot)
        return;
    m_globalMenuRequested = true;

    // Jangan pernah menyentuh DBus/properti X11 sebelum jendela tampil. Jika
    // registrar global menu lambat, jendela tetap sudah terlihat dan responsif;
    // hanya integrasi menu yang tertunda.
    QTimer::singleShot(0, this, [this]() {
        HiveGlobalMenu::install(m_menuRoot, this);
    });
}

void MainWindow::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange)
        updateMaximizedChrome();
}

void MainWindow::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    const bool dark = ThemeManager::instance().dark();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    if (isMaximized()) {
        // Sudut siku penuh saat maximize; tanpa ini cincin 1px di tepi frame
        // transparan dan sudut kanan tampak membulat.
        p.fillRect(rect(), QColor(dark ? QStringLiteral("#1E1E1E") : QStringLiteral("#FFFFFF")));
        return;
    }

    if (!m_composited) {
        // Latar solid sampai tepi jendela; tanpa compositor area transparan
        // dapat tampil hitam atau memperlihatkan jendela di belakangnya.
        p.fillRect(rect(), QColor(dark ? QStringLiteral("#1E1E1E") : QStringLiteral("#FFFFFF")));
        p.setPen(QPen(QColor(dark ? QStringLiteral("#464649") : QStringLiteral("#CFCFD4")), 1.0));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
        return;
    }

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath path;
    path.addRoundedRect(r, 12.0, 12.0);

    p.fillPath(path, QColor(ThemeManager::instance().dark() ? QStringLiteral("#1E1E1E")
                                                             : QStringLiteral("#FFFFFF")));
    p.setPen(QPen(QColor(ThemeManager::instance().dark() ? QStringLiteral("#464649")
                                                         : QStringLiteral("#CFCFD4")), 1.0));
    p.drawPath(path);
}
