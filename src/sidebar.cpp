#include "sidebar.h"
#include "fileoperations.h"
#include "dragdrop.h"
#include "remote.h"
#include "remotemounts.h"
#include "theme.h"

#include <utility>

#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPen>
#include <QPushButton>
#include <QScrollArea>
#include <QSizePolicy>
#include <QStandardPaths>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QSettings>

class CircularProgress : public QWidget {
public:
    explicit CircularProgress(QWidget *parent = nullptr) : QWidget(parent) {
        setFixedSize(22, 22);
    }
    void setRange(int min, int max) { m_min = min; m_max = max; update(); }
    void setValue(int value) { m_value = value; update(); }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = rect().adjusted(3, 3, -3, -3);
        QPen bg(QColor(127,127,127,60), 3, Qt::SolidLine, Qt::RoundCap);
        p.setPen(bg);
        p.drawArc(r, 0, 360 * 16);
        if (m_max <= m_min) {
            // indeterminate spinner
            QPen fg(QColor("#4a90d9"), 3, Qt::SolidLine, Qt::RoundCap);
            p.setPen(fg);
            const int span = 120 * 16;
            p.drawArc(r, (90 * 16) - (m_spin * 16), -span);
            m_spin = (m_spin + 30) % 360;
            QTimer::singleShot(80, this, QOverload<>::of(&QWidget::update));
            return;
        }
        const double pct = qBound(0.0, double(m_value - m_min) / double(m_max - m_min), 1.0);
        QPen fg(QColor("#4a90d9"), 3, Qt::SolidLine, Qt::RoundCap);
        p.setPen(fg);
        p.drawArc(r, 90 * 16, -int(pct * 360.0 * 16.0));
    }
private:
    int m_min = 0, m_max = 100, m_value = 0;
    int m_spin = 0;
};

Sidebar::Sidebar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("sidebarPanel"));
    setAttribute(Qt::WA_StyledBackground, true);
    setFixedWidth(212);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 10, 0, 10);
    outer->setSpacing(0);

    auto *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("sidebarScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    auto *container = new QWidget;
    container->setObjectName(QStringLiteral("sidebarContainer"));
    container->setAttribute(Qt::WA_StyledBackground, true);
    m_rowsLayout = new QVBoxLayout(container);
    m_rowsLayout->setContentsMargins(10, 0, 10, 0);
    m_rowsLayout->setSpacing(1);

    addHeader(tr("Favorites"));
    addRow(tr("Applications"),
           Fs::themedIcon(QStringLiteral("view-app-grid-symbolic"),
                          QStringLiteral("applications-all"),
                          QStyle::SP_ComputerIcon),
           QUrl(QStringLiteral("applications:///")));
    rebuildStandardRows();

    m_locationsHeader = new QLabel(tr("Locations"), this);
    m_locationsHeader->setProperty("sidebarHeader", true);
    m_rowsLayout->addWidget(m_locationsHeader);
    // Baris Home (Locations) dibuat sebelum header ada: sisipkan sekarang.
    insertHomeRowIfPending();
    // Baris Trash dibuat lewat addTrashRow() (bukan addRow biasa) agar
    // tombolnya bisa disimpan untuk refreshTrashIcon().
    addTrashRow();
    addRow(tr("File System"),
           Fs::themedIcon(QStringLiteral("drive-harddisk"),
                          QStringLiteral("drive-harddisk-symbolic"),
                          QStyle::SP_DriveHDIcon),
           QUrl::fromLocalFile(QStringLiteral("/")));

    // Penanda akhir section Locations: baris dinamis disisipkan sebelum ini.
    m_locationsEnd = new QWidget(container);
    m_locationsEnd->setFixedHeight(0);
    m_rowsLayout->addWidget(m_locationsEnd);

    // Section Recent.
    addHeader(tr("Recent"));
    addRow(tr("Recent Files"),
           Fs::themedIcon(QStringLiteral("document-open-recent"),
                          QStringLiteral("document-open-recent-symbolic"),
                          QStyle::SP_FileIcon),
           QUrl(QStringLiteral("recentlyused:/files/")));
    addRow(tr("Recent Locations"),
           Fs::themedIcon(QStringLiteral("folder-open-recent"),
                          QStringLiteral("folder-open-recent-symbolic"),
                          QStyle::SP_DirIcon),
           QUrl(QStringLiteral("recentlyused:/locations/")));

    // Penanda bawah seluruh daftar; connect button & stretch di akhir.
    m_stretch = new QWidget(container);
    m_stretch->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_rowsLayout->addWidget(m_stretch);

    auto *connectButton = createRowButton(
        tr("Connect to Server"),
        Fs::themedIcon(QStringLiteral("network-server"),
                       QStringLiteral("network-server-symbolic"),
                       QStyle::SP_DriveNetIcon));
    const int stretchIndex = m_stretch ? m_rowsLayout->indexOf(m_stretch) : -1;
    if (stretchIndex >= 0)
        m_rowsLayout->insertWidget(stretchIndex, connectButton);
    else
        m_rowsLayout->addWidget(connectButton);
    connect(connectButton, &QPushButton::clicked, this,
            &Sidebar::connectToServerRequested);

    rebuildServerRows();
    auto *mounts = RemoteMounts::instance();
    connect(mounts, &RemoteMounts::bookmarksChanged, this, &Sidebar::rebuildServerRows);
    connect(mounts, &RemoteMounts::mountsChanged, this, &Sidebar::rebuildServerRows);

    // Copy/paste progress section
    m_copySection = new QWidget(container);
    m_copySection->setObjectName(QStringLiteral("sidebarCopyProgress"));
    m_copySection->setVisible(false);
    m_copyLayout = new QVBoxLayout(m_copySection);
    m_copyLayout->setContentsMargins(10, 8, 10, 8);
    m_copyLayout->setSpacing(6);
    auto *cpTitle = new QLabel(tr("Progress"), m_copySection);
    cpTitle->setProperty("sidebarHeader", true);
    cpTitle->setStyleSheet(QStringLiteral("font-size:11px; font-weight:600; color:palette(mid); padding-left:0px;"));
    m_copyLayout->addWidget(cpTitle);
    m_rowsLayout->addWidget(m_copySection);

    scroll->setWidget(container);
    outer->addWidget(scroll);
}

void Sidebar::addHeader(const QString &text)
{
    auto *label = new QLabel(text, this);
    label->setProperty("sidebarHeader", true);
    m_rowsLayout->addWidget(label);
}

// Baris pintasan standar: Home selalu tampil, kini di kelompok Locations
// (paling atas); sisanya di Favorites. Desktop/Music/Pictures/Public/
// Templates/Videos diatur lewat klik kanan pada foldernya (default
// tersembunyi, status tersimpan di QSettings).
QList<Sidebar::StandardRowDef> Sidebar::standardRows()
{
    return {
        {QStandardPaths::HomeLocation, QStringLiteral("Home"),
         QStringLiteral("user-home"), QStringLiteral("go-home"), QStyle::SP_DirHomeIcon, true, true},
        {QStandardPaths::DesktopLocation, QStringLiteral("Desktop"),
         QStringLiteral("user-desktop"), QStringLiteral("user-desktop"), QStyle::SP_DesktopIcon, false},
        {QStandardPaths::DocumentsLocation, QStringLiteral("Documents"),
         QStringLiteral("folder-documents"), QStringLiteral("folder-documents"),
         QStyle::SP_DirIcon, true},
        {QStandardPaths::DownloadLocation, QStringLiteral("Downloads"),
         QStringLiteral("folder-download"), QStringLiteral("folder-download"),
         QStyle::SP_DirIcon, true},
        {QStandardPaths::MusicLocation, QStringLiteral("Music"),
         QStringLiteral("folder-music"), QStringLiteral("folder-music"), QStyle::SP_DirIcon, false},
        {QStandardPaths::PicturesLocation, QStringLiteral("Pictures"),
         QStringLiteral("folder-pictures"), QStringLiteral("folder-pictures"), QStyle::SP_DirIcon, false},
        {QStandardPaths::PublicShareLocation, QStringLiteral("Public"),
         QStringLiteral("folder-publicshare"), QStringLiteral("folder-publicshare"),
         QStyle::SP_DirIcon, false},
        {QStandardPaths::TemplatesLocation, QStringLiteral("Templates"),
         QStringLiteral("folder-templates"), QStringLiteral("folder-templates"),
         QStyle::SP_DirIcon, false},
        {QStandardPaths::MoviesLocation, QStringLiteral("Videos"),
         QStringLiteral("folder-videos"), QStringLiteral("folder-videos"), QStyle::SP_DirIcon, false},
    };
}

static QString standardRowSettingsKey(const QString &path)
{
    return QStringLiteral("sidebar/rowVisible/") + path;
}

void Sidebar::addStandardRow(const StandardRowDef &def)
{
    const QString path = QStandardPaths::writableLocation(def.location);
    if (path.isEmpty())
        return;
    const QIcon icon = Fs::themedIcon(def.iconName, def.fallbackIcon, def.standard);
    const QUrl url = QUrl::fromLocalFile(path);
    // Status tersimpan pengguna menimpa default; baris selalu-tampil diabaikan.
    const bool visible = def.alwaysVisible
        || isStandardRowVisible(url);
    QPushButton *button = createRowButton(def.label, icon);
    button->setAcceptDrops(true);
    button->installEventFilter(this);
    // Baris Favorites disisipkan sebelum header Locations (setelah
    // Applications); baris Locations (Home) disisipkan tepat setelah header
    // Locations, sebelum Trash/File System dan baris server dinamis.
    if (def.inLocations) {
        insertStandardRowAfterLocations(button);
    } else if (m_locationsHeader) {
        const int idx = m_rowsLayout->indexOf(m_locationsHeader);
        if (idx >= 0)
            m_rowsLayout->insertWidget(idx, button);
        else
            m_rowsLayout->addWidget(button);
    } else {
        m_rowsLayout->addWidget(button);
    }
    m_rows.append({button, Fs::normalize(url)});
    m_standardRows.append({button, Fs::normalize(url)});
    if (def.inLocations)
        m_homeRow = button;
    if (!visible)
        button->setVisible(false);
    connect(button, &QPushButton::clicked, this, [this, url]() {
        emit locationRequested(Fs::normalize(url));
    });
    // Klik kanan langsung pada barisnya: Hide from Side Panel. Baris yang
    // selalu tampil (Home/Documents/Downloads) tidak diberi menu ini.
    if (!def.alwaysVisible) {
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(button, &QWidget::customContextMenuRequested, this,
                [this, url, button](const QPoint &pos) {
                    showStandardRowMenu(Fs::normalize(url), button->mapToGlobal(pos));
                });
    }
}

void Sidebar::insertStandardRowAfterLocations(QWidget *widget)
{
    if (!m_locationsHeader) {
        // Header belum dibuat (rebuild awal di konstruktor): tampilkan
        // sekarang di akhir layout Favorites, lalu konstruktor akan
        // memindahkannya tepat setelah header Locations.
        m_rowsLayout->addWidget(widget);
        return;
    }
    const int idx = m_rowsLayout->indexOf(m_locationsHeader);
    if (idx >= 0)
        m_rowsLayout->insertWidget(idx + 1, widget);
    else
        m_rowsLayout->addWidget(widget);
}

void Sidebar::insertHomeRowIfPending()
{
    if (!m_homeRow || !m_locationsHeader)
        return;
    if (m_rowsLayout->indexOf(m_homeRow) == m_rowsLayout->indexOf(m_locationsHeader) + 1)
        return;
    m_rowsLayout->removeWidget(m_homeRow);
    insertStandardRowAfterLocations(m_homeRow);
}

void Sidebar::showStandardRowMenu(const QUrl &url, const QPoint &globalPos)
{
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    polishPopupMenu(menu);

    QAction *hideAct = menu->addAction(
        Fs::themedIcon(QStringLiteral("view-choose"),
                       QStringLiteral("view-choose"), QStyle::SP_DirIcon),
        tr("Hide in Side Panel"));
    connect(hideAct, &QAction::triggered, this, [this, url]() {
        setStandardRowVisible(url, false);
    });
    menu->addSeparator();
    QAction *openAct = menu->addAction(
        Fs::themedIcon(QStringLiteral("document-open"),
                       QStringLiteral("document-open"), QStyle::SP_DirOpenIcon),
        tr("Open"));
    connect(openAct, &QAction::triggered, this, [this, url]() {
        emit locationRequested(url);
    });

    menu->popup(globalPos);
}

void Sidebar::rebuildStandardRows()
{
    for (const StandardRowEntry &row : std::as_const(m_standardRows)) {
        if (!row.button)
            continue;
        m_rowsLayout->removeWidget(row.button);
        // Hapus juga dari m_rows agar setCurrentUrl tidak menyorot baris mati.
        for (int i = m_rows.size() - 1; i >= 0; --i) {
            if (m_rows.at(i).button == row.button)
                m_rows.removeAt(i);
        }
        row.button->deleteLater();
    }
    m_standardRows.clear();
    m_homeRow = nullptr;
    for (const StandardRowDef &def : standardRows())
        addStandardRow(def);
    insertHomeRowIfPending();
}

void Sidebar::setStandardRowVisible(const QUrl &url, bool visible)
{
    if (!url.isLocalFile())
        return;
    const QString path = QDir::cleanPath(url.toLocalFile());
    QSettings settings;
    settings.setValue(standardRowSettingsKey(path), visible);
    settings.sync();
    rebuildStandardRows();
}

bool Sidebar::isStandardRowVisible(const QUrl &url) const
{
    if (!url.isLocalFile())
        return false;
    const QString path = QDir::cleanPath(url.toLocalFile());
    QSettings settings;
    // Default: folder yang bisa diatur (Desktop/Music/Pictures/Public/
    // Templates/Videos) tersembunyi sampai pengguna menampilkannya lewat
    // klik kanan pada foldernya; baris tetap selalu tampil diabaikan.
    return settings.value(standardRowSettingsKey(path), false).toBool();
}

void Sidebar::addRow(const QString &label, const QIcon &icon, const QUrl &url)
{
    QPushButton *button = createRowButton(label, icon);
    button->setAcceptDrops(true);
    button->installEventFilter(this);

    m_rowsLayout->addWidget(button);
    m_rows.append({button, Fs::normalize(url)});

    connect(button, &QPushButton::clicked, this, [this, url]() {
        emit locationRequested(Fs::normalize(url));
    });
}

void Sidebar::addTrashRow()
{
    QPushButton *button = createRowButton(tr("Trash"),
        Fs::themedIcon(Fs::isTrashEmpty()
                           ? QStringLiteral("user-trash")
                           : QStringLiteral("user-trash-full"),
                       Fs::isTrashEmpty()
                           ? QStringLiteral("user-trash-symbolic")
                           : QStringLiteral("user-trash-full-symbolic"),
                       QStyle::SP_TrashIcon));
    button->setAcceptDrops(true);
    button->installEventFilter(this);

    m_rowsLayout->addWidget(button);
    m_rows.append({button, Fs::normalize(QUrl(QStringLiteral("trash:/")))});
    m_trashRow = button;

    const QUrl url(QStringLiteral("trash:/"));
    connect(button, &QPushButton::clicked, this, [this, url]() {
        emit locationRequested(Fs::normalize(url));
    });
}

void Sidebar::refreshTrashIcon()
{
    if (!m_trashRow)
        return;
    const bool empty = Fs::isTrashEmpty();
    m_trashRow->setIcon(Fs::themedIcon(
        empty ? QStringLiteral("user-trash") : QStringLiteral("user-trash-full"),
        empty ? QStringLiteral("user-trash-symbolic")
              : QStringLiteral("user-trash-full-symbolic"),
        QStyle::SP_TrashIcon));
    m_trashRow->setToolTip(empty ? tr("Trash (empty)") : tr("Trash"));
}

QPushButton *Sidebar::createRowButton(const QString &label, const QIcon &icon)
{
    auto *button = new QPushButton(icon, label, this);
    button->setProperty("sidebarRow", true);
    button->setCursor(Qt::PointingHandCursor);
    button->setIconSize(QSize(16, 16));
    button->setFixedHeight(30);
    button->setFocusPolicy(Qt::NoFocus);
    return button;
}

void Sidebar::insertBeforeStretch(QWidget *widget)
{
    QWidget *anchor = m_locationsEnd ? m_locationsEnd : m_stretch;
    const int index = anchor ? m_rowsLayout->indexOf(anchor) : -1;
    if (index >= 0)
        m_rowsLayout->insertWidget(index, widget);
    else
        m_rowsLayout->addWidget(widget);
}

void Sidebar::rebuildServerRows()
{
    for (const ServerRow &row : std::as_const(m_serverRows)) {
        if (!row.button)
            continue;
        m_rowsLayout->removeWidget(row.button);
        row.button->deleteLater();
    }
    m_serverRows.clear();

    auto *mounts = RemoteMounts::instance();
    QList<QPair<QString, Remote::Target>> entries;
    QStringList ids;
    QStringList labels;

    for (const RemoteMounts::Bookmark &bookmark : mounts->bookmarks()) {
        const QString id = bookmark.target.id();
        if (ids.contains(id))
            continue;
        ids.append(id);
        entries.append({id, bookmark.target});
        labels.append(bookmark.label.isEmpty() ? bookmark.target.displayName()
                                               : bookmark.label);
    }
    for (const QString &id : mounts->mountedIds()) {
        if (ids.contains(id))
            continue;
        const Remote::Target target = mounts->targetForMount(id);
        if (!target.isValid())
            continue;
        ids.append(id);
        entries.append({id, target});
        labels.append(target.displayName());
    }

    for (int i = 0; i < entries.size(); ++i) {
        const QString id = entries.at(i).first;
        const Remote::Target target = entries.at(i).second;
        QPushButton *button = createRowButton(
            labels.at(i),
            Fs::themedIcon(QStringLiteral("folder-remote"),
                           QStringLiteral("network-server"),
                           QStyle::SP_DirIcon));
        button->setToolTip(target.address());
        insertBeforeStretch(button);
        m_serverRows.append({id, button, target.startUrl()});

        const QUrl url = target.startUrl();
        connect(button, &QPushButton::clicked, this, [this, url]() {
            emit locationRequested(url);
        });
        button->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(button, &QWidget::customContextMenuRequested, this,
                [this, id, button](const QPoint &pos) {
                    showServerMenu(id, button->mapToGlobal(pos));
                });
    }
}

void Sidebar::showServerMenu(const QString &id, const QPoint &globalPos)
{
    auto *mounts = RemoteMounts::instance();
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    polishPopupMenu(menu);

    if (mounts->isMounted(id) || mounts->isMounting(id)) {
        QAction *disconnect = menu->addAction(
            Fs::themedIcon(QStringLiteral("media-eject"),
                           QStringLiteral("media-eject-symbolic"),
                           QStyle::SP_DialogCancelButton),
            mounts->isMounted(id) ? tr("Disconnect") : tr("Cancel Connection"));
        connect(disconnect, &QAction::triggered, this, [this, id]() {
            emit disconnectServerRequested(id);
        });
    }

    QAction *forget = menu->addAction(
        Fs::themedIcon(QStringLiteral("edit-delete"),
                       QStringLiteral("edit-delete-symbolic"),
                       QStyle::SP_TrashIcon),
        tr("Forget"));
    connect(forget, &QAction::triggered, this, [this, id]() {
        emit forgetServerRequested(id);
    });

    menu->popup(globalPos);
}

void Sidebar::setRowActive(QPushButton *button, bool active)
{
    if (!button || button->property("active").toBool() == active)
        return;
    button->setProperty("active", active);
    button->style()->unpolish(button);
    button->style()->polish(button);
}

bool Sidebar::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
        auto *dragEvent = static_cast<QDragMoveEvent *>(event);
        if (dragEvent->mimeData() && dragEvent->mimeData()->hasUrls()) {
            dragEvent->acceptProposedAction();
            return true;
        }
    } else if (event->type() == QEvent::Drop) {
        auto *dropEvent = static_cast<QDropEvent *>(event);
        const QMimeData *mime = dropEvent->mimeData();
        if (!mime || !mime->hasUrls())
            return QWidget::eventFilter(watched, event);
        for (const Row &row : std::as_const(m_rows)) {
            if (row.button != watched || (!row.url.isLocalFile() && !Fs::isTrashUrl(row.url)))
                continue;

            DragDrop::DropInfo info;
            info.urls = mime->urls();
            info.dest = row.url;
            info.action = DragDrop::actionFor(dropEvent);
            info.globalPos = row.button->mapToGlobal(dropEvent->position().toPoint());
            info.source = this;
            info.showMenu = DragDrop::dropShowsActionMenu(dropEvent);

            if (info.showMenu)
                dropEvent->setDropAction(Qt::IgnoreAction);
            else
                dropEvent->setDropAction(info.action);
            dropEvent->accept();
            emit filesDropped(info);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void Sidebar::setCurrentUrl(const QUrl &url)
{
    const QUrl normalized = Fs::normalize(url);

    // Path lokal di dalam mount remote diterjemahkan kembali ke akar remote-nya
    // agar baris server tersimpan bisa disorot.
    QString remoteRootId;
    if (normalized.isLocalFile()) {
        const QString local = normalized.toLocalFile();
        if (RemoteMounts::instance()->isRemoteLocalPath(local)) {
            const QUrl remote = RemoteMounts::instance()->remoteUrlForLocalPath(local);
            if (!remote.isEmpty())
                remoteRootId = Remote::idForRoot(Remote::rootUrlFor(remote));
        }
    }

    for (const Row &row : std::as_const(m_rows))
        setRowActive(row.button, row.url == normalized);

    for (const ServerRow &row : std::as_const(m_serverRows)) {
        const bool active = !remoteRootId.isEmpty()
            && Remote::idForRoot(Remote::rootUrlFor(row.url)) == remoteRootId;
        setRowActive(row.button, active);
    }
}

int Sidebar::beginCopyProgress(const QString &text, int max)
{
    if (!m_copySection || !m_copyLayout) return -1;
    const int id = m_nextCopyId++;
    auto *rowW = new QWidget(m_copySection);
    auto *rowL = new QHBoxLayout(rowW);
    rowL->setContentsMargins(0, 0, 0, 0);
    rowL->setSpacing(8);

    auto *circle = new CircularProgress(rowW);
    if (max > 0) { circle->setRange(0, max); circle->setValue(0); }
    else { circle->setRange(0, 0); circle->setValue(0); }

    auto *label = new QLabel(text, rowW);
    label->setWordWrap(true);
    label->setStyleSheet(QStringLiteral("font-size:11px; color:palette(text);"));

    auto *cancel = new QPushButton(QStringLiteral("\u2715"), rowW);
    cancel->setToolTip(tr("Cancel"));
    cancel->setCursor(Qt::PointingHandCursor);
    cancel->setFocusPolicy(Qt::NoFocus);
    cancel->setFixedSize(20, 20);
    cancel->setStyleSheet(QStringLiteral(
        "QPushButton{border:none; border-radius:10px; font-size:11px; color:palette(mid); background:transparent;}"
        "QPushButton:hover{background:rgba(127,127,127,0.2); color:palette(text);}"));
    connect(cancel, &QPushButton::clicked, this, [this, id]() { emit copyCancelRequested(id); });

    rowL->addWidget(circle, 0, Qt::AlignVCenter);
    rowL->addWidget(label, 1);
    rowL->addWidget(cancel, 0, Qt::AlignTop);

    m_copyLayout->addWidget(rowW);
    m_copyTasks.append({id, rowW, circle, label, cancel});
    m_copySection->setVisible(true);
    return id;
}

void Sidebar::updateCopyProgress(int id, int value, int max, const QString &text)
{
    for (const CopyTask &t : std::as_const(m_copyTasks)) {
        if (t.id != id) continue;
        if (!text.isEmpty()) t.label->setText(text);
        if (max > 0) { t.circle->setRange(0, max); t.circle->setValue(value); }
        else { t.circle->setRange(0, 0); t.circle->setValue(0); }
        return;
    }
}

void Sidebar::endCopyProgress(int id)
{
    for (int i = 0; i < m_copyTasks.size(); ++i) {
        if (m_copyTasks[i].id != id) continue;
        CopyTask t = m_copyTasks.takeAt(i);
        if (t.row) { m_copyLayout->removeWidget(t.row); t.row->deleteLater(); }
        break;
    }
    if (m_copyTasks.isEmpty() && m_copySection) m_copySection->setVisible(false);
}
