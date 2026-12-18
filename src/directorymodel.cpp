#include "directorymodel.h"
#include "fileoperations.h"
#include "remotemounts.h"

#include <KIO/ListJob>
#include <KIO/Job>
#include <KIO/UDSEntry>

#include <QCoreApplication>
#include <QDir>
#include <cstdio>
#include <QFile>
#include <QFileSystemWatcher>
#include <QDirIterator>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QImage>
#include <QSettings>
#include <QStandardPaths>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QEventLoop>
#include <QProcess>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QFile>
#include <QUrlQuery>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <utility>

DirectoryModel::DirectoryModel(QObject *parent)
    : QAbstractTableModel(parent)
{
    m_net = new QNetworkAccessManager(this);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &) {
        refresh();
    });
    // FUSE tidak menyampaikan event inotify: pantau folder remote secara berkala.
    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(5000);
    connect(m_pollTimer, &QTimer::timeout, this, &DirectoryModel::refresh);

    // Spinner pada ikon item yang sedang diproses (uninstall aplikasi).
    m_busyTimer = new QTimer(this);
    m_busyTimer->setInterval(70);
    connect(m_busyTimer, &QTimer::timeout, this, [this]() {
        m_busyPhase = (m_busyPhase + 24) % 360;
        for (const QString &key : std::as_const(m_busyUrls)) {
            const QModelIndex idx = indexForUrl(QUrl(key));
            if (idx.isValid())
                emit dataChanged(idx, idx, {BusyPhaseRole});
        }
    });
}

void DirectoryModel::setItemBusy(const QUrl &url, bool busy)
{
    const QString key = url.toString();
    if (busy == m_busyUrls.contains(key))
        return;
    if (busy)
        m_busyUrls.insert(key);
    else
        m_busyUrls.remove(key);

    const QModelIndex idx = indexForUrl(url);
    if (idx.isValid())
        emit dataChanged(idx, idx, {BusyPhaseRole});

    if (m_busyUrls.isEmpty()) {
        m_busyTimer->stop();
        m_busyPhase = 0;
    } else if (!m_busyTimer->isActive()) {
        m_busyPhase = 0;
        m_busyTimer->start();
    }
}

void DirectoryModel::setDirectory(const QUrl &url)
{
    const QString oldPath = m_dir.isLocalFile() ? m_dir.toLocalFile() : QString();
    if (!oldPath.isEmpty())
        m_watcher.removePath(oldPath);
    m_dir = Fs::normalize(url);
    if (m_dir.scheme() == QLatin1String("recentlyused") && !m_dir.path().endsWith(QLatin1Char('/')))
        m_dir.setPath(m_dir.path() + QLatin1Char('/'));

    // Beri tahu Activity Manager agar folder yang dibuka Hive muncul di
    // recentlyused:/locations/. KIO melakukan ini otomatis untuk akses via KIO,
    // tetapi Hive membuka folder sendiri, jadi perlu lapor manual.
    if (m_dir.isLocalFile()) {
        const QString localPath = QDir::cleanPath(m_dir.toLocalFile());
        if (localPath != QLatin1String("/") && !localPath.isEmpty()) {
            const QString uri = m_dir.toString();
            QDBusMessage msg = QDBusMessage::createMethodCall(
                QStringLiteral("org.kde.ActivityManager"),
                QStringLiteral("/ActivityManager/Resources"),
                QStringLiteral("org.kde.ActivityManager.Resources"),
                QStringLiteral("RegisterResourceEvent"));
            msg << QCoreApplication::applicationName() << 0u << uri << 0u;
            QDBusConnection::sessionBus().call(msg, QDBus::NoBlock);

            QDBusMessage mimeMsg = QDBusMessage::createMethodCall(
                QStringLiteral("org.kde.ActivityManager"),
                QStringLiteral("/ActivityManager/Resources"),
                QStringLiteral("org.kde.ActivityManager.Resources"),
                QStringLiteral("RegisterResourceMimetype"));
            mimeMsg << uri << QStringLiteral("inode/directory");
            QDBusConnection::sessionBus().call(mimeMsg, QDBus::NoBlock);

            QDBusMessage titleMsg = QDBusMessage::createMethodCall(
                QStringLiteral("org.kde.ActivityManager"),
                QStringLiteral("/ActivityManager/Resources"),
                QStringLiteral("org.kde.ActivityManager.Resources"),
                QStringLiteral("RegisterResourceTitle"));
            titleMsg << uri << QFileInfo(localPath).fileName();
            QDBusConnection::sessionBus().call(titleMsg, QDBus::NoBlock);
        }
    }

    const bool remote = isRemoteDirectory();
    const bool recent = m_dir.scheme() == QLatin1String("recentlyused");
    if (m_dir.isLocalFile() && !remote)
        m_watcher.addPath(m_dir.toLocalFile());
    if (remote || recent)
        m_pollTimer->start();
    else
        m_pollTimer->stop();

    m_requested.clear();
    m_reportLoadError = remote;

    if (remote) {
        // Kosongkan tampilan lama; daftar isi menyusul secara asinkron.
        m_all.clear();
        applyView();
    }
    reload();
}

void DirectoryModel::refresh()
{
    m_reportLoadError = false;
    reload();
}

namespace {

struct DesktopApp {
    QString name;
    QString exec;
    QString iconName;
    QString comment;
    QString categories;
    bool noDisplay = false;
    bool hidden = false;
};

DesktopApp readDesktopApp(const QString &filePath)
{
    DesktopApp app;
    QSettings s(filePath, QSettings::IniFormat);
    s.beginGroup(QStringLiteral("Desktop Entry"));
    app.name = s.value(QStringLiteral("Name")).toString();
    app.exec = s.value(QStringLiteral("Exec")).toString();
    app.iconName = s.value(QStringLiteral("Icon")).toString();
    app.comment = s.value(QStringLiteral("Comment")).toString();
    app.categories = s.value(QStringLiteral("Categories")).toString();
    app.noDisplay = s.value(QStringLiteral("NoDisplay"), false).toBool();
    app.hidden = s.value(QStringLiteral("Hidden"), false).toBool();
    s.endGroup();
    return app;
}

bool isApplicationsUrl(const QUrl &url)
{
    return url.scheme() == QLatin1String("applications");
}

bool isHomeApplicationsDir(const QUrl &url)
{
    if (!url.isLocalFile())
        return false;
    const QString homeApps = QDir(QDir::homePath()).filePath(QStringLiteral("Applications"));
    const QString clean = QDir::cleanPath(url.toLocalFile());
    return clean.compare(QDir::cleanPath(homeApps), Qt::CaseInsensitive) == 0;
}

bool isHomeAppImageFile(const QFileInfo &info)
{
    return !info.isDir()
        && info.suffix().compare(QStringLiteral("appimage"), Qt::CaseInsensitive) == 0;
}

QUrl trashUrlForLocalPath(const QString &path)
{
    const QString root = QDir::cleanPath(Fs::trashFilesDirectory()) + QLatin1Char('/');
    QString relative = QDir::cleanPath(path);
    if (relative.startsWith(root))
        relative = relative.mid(root.size());

    QUrl url(QStringLiteral("trash:/"));
    url.setPath(QLatin1Char('/') + relative);
    return url;
}

// Hasil pembacaan DB Activity Manager; dibuat di thread worker.
struct RecentListing {
    QVector<FileEntry> entries;
};

QString recentQueryScript()
{
    // Ditulis sekali per proses; static local dijamin thread-safe oleh C++11.
    static const QString scriptPath = []() {
        const QString path = QDir::tempPath() + QStringLiteral("/hive_recent_query.py");
        const QByteArray py = R"PY(
import sqlite3, json, sys, os
from urllib.parse import unquote, urlparse

db_path = sys.argv[1]
want_locations = sys.argv[2] == "1"

try:
    conn = sqlite3.connect("file:%s?mode=ro" % db_path, uri=True, timeout=2)
except Exception:
    conn = sqlite3.connect(db_path, timeout=2)

cur = conn.cursor()
cur.execute("""SELECT ri.targettedResource, ri.title, ri.mimetype,
  COALESCE(MAX(re.end), MAX(re.start), 0) AS lastUsed
  FROM ResourceInfo ri
  LEFT JOIN ResourceEvent re ON re.targettedResource = ri.targettedResource
  GROUP BY ri.targettedResource
  ORDER BY lastUsed DESC""")

seen = set()
results = []
for target, title, mime, lastUsed in cur.fetchall():
    if not target:
        continue
    if target.startswith("recentlyused:") or target.startswith("applications:"):
        continue
    if "kio-fuse" in target or target.startswith("/run/user"):
        continue
    if target.startswith("file://"):
        p = unquote(urlparse(target).path)
    elif target.startswith("/"):
        p = target
    else:
        continue
    # Hindari stat pada path yang bisa menggantung (FUSE). Gunakan os.path.lexists.
    try:
        if not os.path.lexists(p):
            continue
    except OSError:
        continue
    try:
        is_dir = (mime == "inode/directory") or os.path.isdir(p)
        if want_locations != is_dir:
            continue
        key = os.path.abspath(p)
        if key in seen:
            continue
        seen.add(key)
        name = title if title else os.path.basename(p)
        if not name:
            name = os.path.basename(p)
        results.append({"path": key, "name": name, "isDir": bool(is_dir)})
        if len(results) >= 200:
            break
    except OSError:
        continue

print(json.dumps(results))
conn.close()
)PY";
        QFile f(path);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(py);
            f.close();
        }
        return path;
    }();
    return scriptPath;
}

// Membaca daftar recent di thread worker: query sqlite + stat path bisa lambat
// (DB terkunci atau path FUSE menggantung) dan sebelumnya membekukan UI sampai
// 5 detik setiap kali poll.
QString recentDatabasePath()
{
    // Hook untuk pengujian/diagnostik; default tetap DB Activity Manager.
    const QString override = qEnvironmentVariable("HIVE_RECENT_DATABASE");
    if (!override.isEmpty())
        return override;
    return QDir::homePath()
        + QStringLiteral("/.local/share/kactivitymanagerd/resources/database");
}

RecentListing listRecentItems(const QString &dbPath, bool wantLocations)
{
    RecentListing result;

    QProcess proc;
    proc.start(QStringLiteral("python3"),
               QStringList() << recentQueryScript() << dbPath
                             << (wantLocations ? QStringLiteral("1") : QStringLiteral("0")));
    if (!proc.waitForFinished(5000)) {
        proc.kill();
        proc.waitForFinished(1000);
        return result;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(proc.readAllStandardOutput());
    const QJsonArray arr = doc.isArray() ? doc.array() : QJsonArray();
    const QString folderLabel = QCoreApplication::translate("DirectoryModel", "Folder");
    result.entries.reserve(arr.size());
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        const QString path = o.value(QStringLiteral("path")).toString();
        const QString name = o.value(QStringLiteral("name")).toString();
        const bool isDir = o.value(QStringLiteral("isDir")).toBool();
        if (path.isEmpty())
            continue;
        const QFileInfo info(path);
        if (!info.exists())
            continue;

        FileEntry entry;
        entry.name = name.isEmpty() ? info.fileName() : name;
        entry.url = QUrl::fromLocalFile(info.absoluteFilePath());
        entry.suffix = info.suffix().toLower();
        entry.isDir = isDir;
        entry.kind = isDir ? folderLabel : Fs::kindForFile(info);
        entry.size = isDir ? 0 : info.size();
        entry.modified = info.lastModified();
        entry.isHidden = info.isHidden();
        result.entries.append(entry);
    }
    return result;
}

} // namespace

void DirectoryModel::reload()
{
    if (isApplicationsUrl(m_dir)) {
        m_all.clear();
        const QStringList appDirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
        QSet<QString> seen;
        for (const QString &dirPath : appDirs) {
            QDirIterator it(dirPath, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString filePath = it.next();
                const QFileInfo info(filePath);
                const QString base = info.completeBaseName().toLower();
                if (seen.contains(base))
                    continue;

                const DesktopApp app = readDesktopApp(filePath);
                if (app.noDisplay || app.hidden || app.name.isEmpty())
                    continue;

                seen.insert(base);
                FileEntry entry;
                entry.name = app.name;
                entry.url = QUrl::fromLocalFile(info.absoluteFilePath());
                entry.suffix = QStringLiteral("desktop");
                entry.kind = tr("Application");
                entry.size = info.size();
                entry.modified = info.lastModified();
                entry.isDir = false;
                entry.isHidden = info.isHidden();
                m_all.append(entry);
            }
        }

        applyView();
        return;
    }

    if (m_dir.scheme() == QLatin1String("trash")) {
        m_all.clear();
        const QString localDir = Fs::trashedLocalPath(m_dir);
        if (!localDir.isEmpty()) {
            QDir dir(localDir);
            const QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;
            const QFileInfoList infos = dir.entryInfoList(filters, QDir::NoSort);
            m_all.reserve(infos.size());
            for (const QFileInfo &info : infos) {
                FileEntry entry;
                entry.name = info.fileName();
                entry.url = trashUrlForLocalPath(info.absoluteFilePath());
                entry.suffix = info.suffix().toLower();
                entry.kind = Fs::kindForFile(info);
                entry.size = info.isDir() ? 0 : info.size();
                entry.modified = info.lastModified();
                entry.isDir = info.isDir();
                entry.isHidden = info.isHidden();
                m_all.append(entry);
            }
        }
        applyView();
        return;
    }

    if (m_dir.scheme() == QLatin1String("recentlyused")) {
        reloadRecent();
        return;
    }

    if (m_dir.isLocalFile()) {
        if (isRemoteDirectory()) {
            // Daftar isi remote diambil di thread worker; tampilan terakhir
            // dipertahankan sampai data baru siap (penting saat muat ulang
            // berkala agar tidak berkedip).
            reloadRemote();
            return;
        }

        m_all.clear();
        QDir dir(m_dir.toLocalFile());
        QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot;
        if (m_showHidden)
            filters |= QDir::Hidden | QDir::System;

        const QFileInfoList infos = dir.entryInfoList(filters, QDir::NoSort);
        m_all.reserve(infos.size());
        // Tampilan folder Applications di Hive: AppImage disembunyikan di sini
        // saja (tanpa rename/dotfile) agar folder tampak bersih; file aslinya
        // tetap ada untuk launcher menu. Non-AppImage tetap ditampilkan.
        // Pengguna: "hide saya appimage di ~/Applications tapi jangan pakai
        // metode dot, hide di hive saja"
        const bool hideHomeAppImages = isHomeApplicationsDir(m_dir) && !m_showHidden;
        for (const QFileInfo &info : infos) {
            if (hideHomeAppImages && isHomeAppImageFile(info))
                continue;
            FileEntry entry;
            entry.name = info.fileName();
            entry.url = QUrl::fromLocalFile(info.absoluteFilePath());
            entry.suffix = info.suffix().toLower();
            entry.kind = Fs::kindForFile(info);
            entry.size = info.isDir() ? 0 : info.size();
            entry.modified = info.lastModified();
            entry.isDir = info.isDir();
            entry.isHidden = info.isHidden();
            m_all.append(entry);
        }
    } else {
        // Skema tak dikenal: tidak ada isi yang bisa ditampilkan.
        m_all.clear();
    }

    applyView();
}

namespace {

// Hasil pemuatan folder remote; dihasilkan di thread worker.
struct RemoteListing {
    QVector<FileEntry> entries;
    QString error;
};

RemoteListing listRemoteDirectory(const QString &path, bool showHidden)
{
    RemoteListing result;
    const QFileInfo dirInfo(path);
    if (!dirInfo.exists() || !dirInfo.isDir()) {
        result.error = QCoreApplication::tr(
            "The folder is no longer available on the server.");
        return result;
    }

    QDir dir(path);
    QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot;
    if (showHidden)
        filters |= QDir::Hidden | QDir::System;

    const QFileInfoList infos = dir.entryInfoList(filters, QDir::NoSort);
    result.entries.reserve(infos.size());
    for (const QFileInfo &info : infos) {
        FileEntry entry;
        entry.name = info.fileName();
        entry.url = QUrl::fromLocalFile(info.absoluteFilePath());
        entry.suffix = info.suffix().toLower();
        entry.kind = Fs::kindForFile(info);
        entry.size = info.isDir() ? 0 : info.size();
        entry.modified = info.lastModified();
        entry.isDir = info.isDir();
        entry.isHidden = info.isHidden();
        result.entries.append(entry);
    }
    return result;
}

// Ikon/cover remote: dibaca di worker agar membuka file FUSE tidak memblokir UI.
struct RemoteIconResult {
    QIcon icon;
    bool cover = false;
};

RemoteIconResult buildRemoteIcon(const FileEntry &entry)
{
    RemoteIconResult result;
    result.icon = Fs::iconForEntry(entry.isDir, entry.suffix, entry.url);
    if (!entry.isDir && Fs::isAudioSuffix(entry.suffix))
        result.cover = Fs::audioHasCoverArt(entry.url.toLocalFile(), 128);
    return result;
}

} // namespace

bool DirectoryModel::isRemoteDirectory() const
{
    return m_dir.isLocalFile()
        && RemoteMounts::instance()->isRemoteLocalPath(m_dir.toLocalFile());
}

bool DirectoryModel::isRemoteFileUrl(const QUrl &url) const
{
    return url.isLocalFile()
        && RemoteMounts::instance()->isRemoteLocalPath(url.toLocalFile());
}

void DirectoryModel::reloadRemote()
{
    const int generation = ++m_loadGeneration;
    const QUrl dirAtStart = m_dir;
    const QString path = m_dir.toLocalFile();
    const bool showHidden = m_showHidden;
    const bool reportError = m_reportLoadError;
    m_reportLoadError = false;

    auto *watcher = new QFutureWatcher<RemoteListing>(this);
    connect(watcher, &QFutureWatcher<RemoteListing>::finished, this,
            [this, generation, dirAtStart, reportError, watcher]() {
        const RemoteListing result = watcher->result();
        watcher->deleteLater();
        if (generation != m_loadGeneration || dirAtStart != m_dir)
            return; // sudah pindah folder atau ada muat ulang yang lebih baru
        if (!result.error.isEmpty()) {
            if (reportError)
                emit loadError(result.error);
            return; // pertahankan tampilan terakhir
        }
        m_all = result.entries;
        applyView();
    });
    watcher->setFuture(QtConcurrent::run(listRemoteDirectory, path, showHidden));
}

void DirectoryModel::reloadRecent()
{
    const int generation = ++m_loadGeneration;
    const QUrl dirAtStart = m_dir;
    const bool wantLocations = m_dir.path().contains(QLatin1String("locations"));
    const QString dbPath = recentDatabasePath();

    auto *watcher = new QFutureWatcher<RecentListing>(this);
    connect(watcher, &QFutureWatcher<RecentListing>::finished, this,
            [this, generation, dirAtStart, watcher]() {
        const RecentListing result = watcher->result();
        watcher->deleteLater();
        if (generation != m_loadGeneration || dirAtStart != m_dir)
            return; // sudah pindah folder atau ada muat ulang yang lebih baru
        m_all = result.entries;
        applyView();
    });
    watcher->setFuture(QtConcurrent::run(listRecentItems, dbPath, wantLocations));
}

QIcon DirectoryModel::decorationForEntry(const FileEntry &entry) const
{
    // Membaca isi file remote untuk thumbnail bisa memblokir UI. Ikon generik
    // berbasis sufiks ditampilkan dulu (tanpa membuka file sama sekali), lalu
    // hasilkan asinkron dan perbarui barisnya.
    if (entry.isDir || !isRemoteFileUrl(entry.url))
        return Fs::iconForEntry(entry.isDir, entry.suffix, entry.url);

    const QString path = entry.url.toLocalFile();
    const auto it = m_remoteIcons.constFind(path);
    if (it != m_remoteIcons.constEnd())
        return it.value();

    scheduleRemoteIcon(entry, path);
    return Fs::iconForEntry(false, entry.suffix, QUrl());
}

void DirectoryModel::scheduleRemoteIcon(const FileEntry &entry, const QString &path) const
{
    if (m_iconPending.contains(path))
        return;
    m_iconPending.insert(path);

    auto *self = const_cast<DirectoryModel *>(this);
    auto *watcher = new QFutureWatcher<RemoteIconResult>(self);
    connect(watcher, &QFutureWatcher<RemoteIconResult>::finished, self,
            [self, path, watcher]() {
        const RemoteIconResult result = watcher->result();
        watcher->deleteLater();
        self->m_iconPending.remove(path);
        if (result.icon.isNull())
            return;
        if (self->m_remoteIcons.size() > 512)
            self->m_remoteIcons.clear();
        self->m_remoteIcons.insert(path, result.icon);
        if (result.cover)
            self->m_remoteCovers.insert(path);
        QUrl idxUrl = QUrl::fromLocalFile(path);
    if (Fs::isInTrash(idxUrl))
        idxUrl = Fs::trashUrlForLocalPath(path);
    const QModelIndex idx = self->indexForUrl(idxUrl);
        if (idx.isValid()) {
            emit self->dataChanged(idx, idx,
                                   {Qt::DecorationRole, DirectoryModel::HasCoverArtRole});
        }
    });
    watcher->setFuture(QtConcurrent::run(buildRemoteIcon, entry));
}

void DirectoryModel::setShowHidden(bool show)
{
    if (m_showHidden == show)
        return;
    m_showHidden = show;
    reload();
}

void DirectoryModel::setFilterText(const QString &text)
{
    if (m_filter == text)
        return;
    m_filter = text;
    applyView();
}

void DirectoryModel::sortBy(int column, Qt::SortOrder order)
{
    if (m_sortColumn == column && m_sortOrder == order)
        return;
    m_sortColumn = column;
    m_sortOrder = order;
    applyView();
}

void DirectoryModel::sort(int column, Qt::SortOrder order)
{
    sortBy(column, order);
}

bool DirectoryModel::isDirectory(const QUrl &url) const
{
    for (const FileEntry &entry : m_entries) {
        if (entry.url == url)
            return entry.isDir;
    }
    return false;
}

QModelIndex DirectoryModel::indexForUrl(const QUrl &url) const
{
    for (int row = 0; row < m_entries.size(); ++row) {
        if (m_entries.at(row).url == url)
            return index(row, NameColumn);
    }
    return QModelIndex();
}

const FileEntry *DirectoryModel::entryAt(int row) const
{
    if (row < 0 || row >= m_entries.size())
        return nullptr;
    return &m_entries.at(row);
}

void DirectoryModel::applyView()
{
    m_entries.clear();
    m_entries.reserve(m_all.size());

    for (const FileEntry &entry : m_all) {
        if (!m_filter.isEmpty() && !entry.name.contains(m_filter, Qt::CaseInsensitive))
            continue;
        m_entries.append(entry);
    }

    const bool ascending = m_sortOrder == Qt::AscendingOrder;
    auto compare = [this, ascending](const FileEntry &a, const FileEntry &b) {
        if (a.isDir != b.isDir)
            return a.isDir;

        int result = 0;
        switch (m_sortColumn) {
        case SizeColumn:
            result = a.size < b.size ? -1 : (a.size > b.size ? 1 : 0);
            break;
        case ModifiedColumn:
            result = a.modified < b.modified ? -1 : (a.modified > b.modified ? 1 : 0);
            break;
        case KindColumn:
            result = QString::compare(a.kind, b.kind, Qt::CaseInsensitive);
            break;
        case NameColumn:
        default:
            result = QString::compare(a.name, b.name, Qt::CaseInsensitive);
            break;
        }

        if (result == 0)
            result = QString::compare(a.name, b.name, Qt::CaseInsensitive);

        return ascending ? result < 0 : result > 0;
    };

    std::stable_sort(m_entries.begin(), m_entries.end(), compare);

    // Buang penanda proses untuk item yang sudah tidak ada (mis. paket terhapus),
    // supaya timer spinner tidak berjalan terus tanpa ikon yang digambar.
    if (!m_busyUrls.isEmpty()) {
        QSet<QString> present;
        present.reserve(m_entries.size());
        for (const FileEntry &entry : std::as_const(m_entries))
            present.insert(entry.url.toString());
        for (auto it = m_busyUrls.begin(); it != m_busyUrls.end();) {
            if (present.contains(*it)) {
                ++it;
            } else {
                it = m_busyUrls.erase(it);
            }
        }
        if (m_busyUrls.isEmpty())
            m_busyTimer->stop();
    }

    beginResetModel();
    endResetModel();
    emit countChanged(m_entries.size());

    scheduleOnlineCovers();
}

void DirectoryModel::scheduleOnlineCovers()
{
    if (!m_net)
        return;
    for (const FileEntry &entry : m_entries) {
        const QString entryLocalPath = entry.url.isLocalFile() ? entry.url.toLocalFile() : Fs::trashedLocalPath(entry.url);
        if (entry.isDir || entryLocalPath.isEmpty() || !Fs::isAudioSuffix(entry.suffix))
            continue;
        const QString path = entryLocalPath;
        const QString thumb = Fs::audioCoverCachePath(path, 128);
        if (QFile::exists(thumb) || QFile::exists(thumb + QStringLiteral(".none")))
            continue;
        if (m_requested.contains(path))
            continue;
        m_requested.insert(path);

        QUrl url(QStringLiteral("https://itunes.apple.com/search"));
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("term"), QFileInfo(path).completeBaseName());
        query.addQueryItem(QStringLiteral("entity"), QStringLiteral("song"));
        query.addQueryItem(QStringLiteral("limit"), QStringLiteral("5"));
        url.setQuery(query);

        QNetworkReply *reply = m_net->get(QNetworkRequest(url));
        connect(reply, &QNetworkReply::finished, this, [this, reply, path, thumb]() {
            reply->deleteLater();
            m_requested.remove(path);
            if (reply->error() != QNetworkReply::NoError) {
                writeNoneMarker(thumb);
                return;
            }
            const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
            QString artUrl;
            for (const QJsonValue &v : doc.object().value(QStringLiteral("results")).toArray()) {
                const QString u = v.toObject().value(QStringLiteral("artworkUrl100")).toString();
                if (!u.isEmpty()) { artUrl = u; break; }
            }
            if (artUrl.isEmpty()) {
                writeNoneMarker(thumb);
                return;
            }
            artUrl.replace(QStringLiteral("100x100bb"), QStringLiteral("600x600bb"));

            QNetworkReply *imgReply = m_net->get(QNetworkRequest(QUrl(artUrl)));
            connect(imgReply, &QNetworkReply::finished, this, [this, imgReply, path, thumb]() {
                imgReply->deleteLater();
                if (imgReply->error() != QNetworkReply::NoError) {
                    writeNoneMarker(thumb);
                    return;
                }
                QImage img = QImage::fromData(imgReply->readAll());
                if (img.isNull()) {
                    writeNoneMarker(thumb);
                    return;
                }
                img = img.scaled(128, 128, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                img.save(thumb, "PNG");
                emitCoverChanged(path);
            });
        });
    }
}

void DirectoryModel::writeNoneMarker(const QString &thumbPath)
{
    QFile nf(thumbPath + QStringLiteral(".none"));
    nf.open(QIODevice::WriteOnly);
    nf.write("1");
}

void DirectoryModel::emitCoverChanged(const QString &path)
{
    const QModelIndex idx = indexForUrl(QUrl::fromLocalFile(path));
    if (idx.isValid())
        emit dataChanged(idx, idx);
}

int DirectoryModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_entries.size();
}

int DirectoryModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant DirectoryModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size())
        return QVariant();

    const FileEntry &entry = m_entries.at(index.row());

    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case NameColumn:
            return entry.name;
        case SizeColumn:
            return entry.isDir ? QStringLiteral("--") : Fs::formatSize(entry.size);
        case ModifiedColumn:
            return entry.modified.isValid()
                ? entry.modified.toString(QStringLiteral("d MMM yyyy  HH:mm"))
                : QStringLiteral("--");
        case KindColumn:
            return entry.kind;
        default:
            break;
        }
        break;
    case Qt::EditRole:
        if (index.column() == NameColumn)
            return entry.name;
        break;
    case Qt::DecorationRole:
        if (index.column() == NameColumn)
            return decorationForEntry(entry);
        break;
    case Qt::TextAlignmentRole:
        if (index.column() == SizeColumn)
            return QVariant(int(Qt::AlignRight | Qt::AlignVCenter));
        return QVariant(int(Qt::AlignLeft | Qt::AlignVCenter));
    case Qt::ToolTipRole:
        return entry.name + QLatin1Char('\n') + entry.url.toDisplayString();
    case BusyPhaseRole:
        return m_busyUrls.contains(entry.url.toString()) ? m_busyPhase : -1;
    case ThumbnailRole:
        return !entry.isDir && (entry.url.isLocalFile() || Fs::isTrashUrl(entry.url))
            && (Fs::isImageSuffix(entry.suffix) || Fs::isAudioSuffix(entry.suffix)
                || Fs::isVideoSuffix(entry.suffix) || Fs::isPdfSuffix(entry.suffix));
    case IsVideoRole:
        return !entry.isDir && Fs::isVideoSuffix(entry.suffix);
    case IsAudioRole:
        return !entry.isDir && Fs::isAudioSuffix(entry.suffix);
    case HasCoverArtRole: {
        // true hanya bila file audio benar-benar punya cover art (tertutup di
        // metadata, gambar folder, cache bMusic, atau hasil prefetch online).
        // MP3 tanpa cover memakai ikon audio fallback -> false, tanpa border.
        if (entry.isDir || (!entry.url.isLocalFile() && !Fs::isTrashUrl(entry.url)))
            return false;
        if (isRemoteFileUrl(entry.url))
            return Fs::isAudioSuffix(entry.suffix)
                && m_remoteCovers.contains(entry.url.toLocalFile());
        const QString localPath = entry.url.isLocalFile() ? entry.url.toLocalFile() : Fs::trashedLocalPath(entry.url);
        return Fs::isAudioSuffix(entry.suffix)
            && Fs::audioHasCoverArt(localPath, 128);
    }
    case UrlRole:
        return entry.url;
    case IsDirRole:
        return entry.isDir;
    case SizeRole:
        return entry.size;
    case ModifiedRole:
        return entry.modified;
    case KindRole:
        return entry.kind;
    case NameRole:
        return entry.name;
    case IsHiddenRole:
        return entry.isHidden;
    default:
        break;
    }

    return QVariant();
}

Qt::ItemFlags DirectoryModel::flags(const QModelIndex &index) const
{
    if (!index.isValid())
        return Qt::NoItemFlags;
    Qt::ItemFlags result = QAbstractTableModel::flags(index);
    result |= Qt::ItemIsDragEnabled;
    if (index.column() == NameColumn)
        result |= Qt::ItemIsEditable;
    return result;
}

Qt::DropActions DirectoryModel::supportedDragActions() const
{
    return Qt::CopyAction | Qt::MoveAction | Qt::LinkAction;
}

bool DirectoryModel::setData(const QModelIndex &index, const QVariant &value, int role)
{
    if (!index.isValid() || index.column() != NameColumn || role != Qt::EditRole)
        return false;
    const QUrl url = index.data(UrlRole).toUrl();
    const QString name = value.toString().trimmed();
    if (!url.isValid() || name.isEmpty())
        return false;
    Q_EMIT renameRequested(url, name);
    return true;
}

QVariant DirectoryModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return QVariant();

    switch (section) {
    case NameColumn:
        return tr("Name");
    case SizeColumn:
        return tr("Size");
    case ModifiedColumn:
        return tr("Date Modified");
    case KindColumn:
        return tr("Kind");
    default:
        return QVariant();
    }
}
