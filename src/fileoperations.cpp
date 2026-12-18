#include "fileoperations.h"
#include <cstdio>

#include <QApplication>
#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QMimeType>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStyle>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>

namespace Fs {

QString formatSize(qint64 bytes)
{
    if (bytes < 0)
        return QStringLiteral("--");
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);

    static const char *units[] = {"KB", "MB", "GB", "TB"};
    double value = static_cast<double>(bytes);
    int unit = -1;
    do {
        value /= 1024.0;
        ++unit;
    } while (value >= 1024.0 && unit < 3);

    const int precision = value >= 100.0 ? 0 : 1;
    return QString::number(value, 'f', precision) + QLatin1Char(' ') + QString::fromLatin1(units[unit]);
}

QString kindForFile(const QFileInfo &info)
{
    if (info.isDir())
        return QObject::tr("Folder");
    if (info.isSymLink())
        return QObject::tr("Alias");
    if (info.suffix().isEmpty())
        return QObject::tr("File");

    QMimeDatabase db;
    const QMimeType mime = db.mimeTypeForFile(info, QMimeDatabase::MatchExtension);
    if (!mime.comment().isEmpty())
        return mime.comment();
    return info.suffix().toUpper() + QObject::tr(" file");
}

QIcon iconForDesktopFile(const QString &desktopFilePath)
{
    static QHash<QString, QIcon> cache;
    const QFileInfo info(desktopFilePath);
    const QString key = QStringLiteral("desktop:") + info.absoluteFilePath() + QLatin1Char(':')
        + QString::number(info.lastModified().toMSecsSinceEpoch());
    const auto cached = cache.constFind(key);
    if (cached != cache.constEnd())
        return cached.value();

    QSettings s(desktopFilePath, QSettings::IniFormat);
    s.beginGroup(QStringLiteral("Desktop Entry"));
    const QString iconName = s.value(QStringLiteral("Icon")).toString().trimmed();
    s.endGroup();

    QIcon icon;
    if (!iconName.isEmpty()) {
        if (QFileInfo(iconName).isAbsolute() && QFile::exists(iconName))
            icon = QIcon(iconName);
        if (icon.isNull())
            icon = QIcon::fromTheme(iconName);
    }

    // Some AppImage-generated desktop entries may have a missing/bad Icon=;
    // try common XDG icon locations by desktop file stem.
    if (icon.isNull()) {
        const QString stem = info.completeBaseName();
        const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        const QStringList candidates = {
            QDir(dataDir).filePath(QStringLiteral("icons/hicolor/128x128/apps/%1.png").arg(stem)),
            QDir(dataDir).filePath(QStringLiteral("icons/hicolor/256x256/apps/%1.png").arg(stem)),
            QDir(dataDir).filePath(QStringLiteral("icons/hicolor/scalable/apps/%1.svg").arg(stem)),
        };
        for (const QString &candidate : candidates) {
            if (QFile::exists(candidate)) {
                icon = QIcon(candidate);
                break;
            }
        }
    }

    if (icon.isNull())
        icon = themedIcon(QStringLiteral("application-x-executable"), QStyle::SP_FileIcon);

    if (cache.size() > 512)
        cache.clear();
    cache.insert(key, icon);
    return icon;
}

QString standardFolderIconResource(const QUrl &url)
{
    if (!url.isLocalFile()) return {};
    const QString path = QDir::cleanPath(url.toLocalFile());
    const auto match = [&](QStandardPaths::StandardLocation loc, const char *resource) -> QString {
        const QString p = QDir::cleanPath(QStandardPaths::writableLocation(loc));
        return (!p.isEmpty() && path == p) ? QString::fromLatin1(resource) : QString();
    };
    QString r;
    if (!(r = match(QStandardPaths::DesktopLocation, ":/hive/folder-desktop.svg")).isEmpty()) return r;
    if (!(r = match(QStandardPaths::DocumentsLocation, ":/hive/folder-documents.svg")).isEmpty()) return r;
    if (!(r = match(QStandardPaths::DownloadLocation, ":/hive/folder-downloads.svg")).isEmpty()) return r;
    if (!(r = match(QStandardPaths::MusicLocation, ":/hive/folder-music.svg")).isEmpty()) return r;
    if (!(r = match(QStandardPaths::PicturesLocation, ":/hive/folder-pictures.svg")).isEmpty()) return r;
    if (!(r = match(QStandardPaths::PublicShareLocation, ":/hive/folder-public.svg")).isEmpty()) return r;
    if (!(r = match(QStandardPaths::TemplatesLocation, ":/hive/folder-templates.svg")).isEmpty()) return r;
    if (!(r = match(QStandardPaths::MoviesLocation, ":/hive/folder-videos.svg")).isEmpty()) return r;

    const QString homeApps = QDir::cleanPath(QDir(QDir::homePath()).filePath(QStringLiteral("Applications")));
    if (path.compare(homeApps, Qt::CaseInsensitive) == 0)
        return QStringLiteral(":/hive/folder-applications.svg");

    return {};
}

QIcon standardFolderIcon(const QUrl &url)
{
    const QString resource = standardFolderIconResource(url);
    if (resource.isEmpty())
        return {};

    static QHash<QString, QIcon> cache;
    const auto cached = cache.constFind(resource);
    if (cached != cache.constEnd())
        return cached.value();

    const QIcon icon(resource);
    if (!icon.isNull())
        cache.insert(resource, icon);
    return icon;
}

static QString standardDirIcon(const QUrl &url)
{
    if (!url.isLocalFile()) return {};
    const QString path = QDir::cleanPath(url.toLocalFile());
    const auto match = [&](QStandardPaths::StandardLocation loc, const char *icon) -> QString {
        const QString p = QDir::cleanPath(QStandardPaths::writableLocation(loc));
        return (!p.isEmpty() && path == p) ? QString::fromLatin1(icon) : QString();
    };
    QString i;
    if (!(i = match(QStandardPaths::HomeLocation, "user-home")).isEmpty()) return i;
    return {};
}

QIcon iconForEntry(bool isDir, const QString &suffix, const QUrl &url)
{
    const bool trash = isTrashUrl(url);
    const QString localPath = trash ? trashedLocalPath(url)
        : (url.isLocalFile() ? url.toLocalFile() : QString());
    const QUrl localUrl = localPath.isEmpty() ? url : QUrl::fromLocalFile(localPath);

    if (isDir) {
        const QIcon special = standardFolderIcon(localUrl);
        if (!special.isNull())
            return special;
        const QString iconName = standardDirIcon(localUrl);
        if (!iconName.isEmpty()) {
            QIcon icon = QIcon::fromTheme(iconName);
            if (!icon.isNull()) return icon;
        }
        static const QIcon hiveFolder(QStringLiteral(":/hive/folder-closed.svg"));
        if (!hiveFolder.isNull())
            return hiveFolder;
    }
    if (!isDir && suffix.compare(QLatin1String("desktop"), Qt::CaseInsensitive) == 0 && !localPath.isEmpty())
        return iconForDesktopFile(localPath);
    if (!isDir && !localPath.isEmpty()) {
        if (suffix.compare(QLatin1String("appimage"), Qt::CaseInsensitive) == 0)
            return appImageIcon(localPath);
        const QFileInfo info(localPath);
        if ((suffix.isEmpty() || info.isExecutable()) && isAppImageFile(localUrl))
            return appImageIcon(localPath);
    }
    if (!isDir && suffix.compare(QLatin1String("deb"), Qt::CaseInsensitive) == 0 && !localPath.isEmpty()) {
        static const QIcon debIcon(QStringLiteral(":/hive/deb.svg"));
        if (!debIcon.isNull())
            return debIcon;
    }
    if (!isDir && isImageSuffix(suffix) && !localPath.isEmpty())
        return imageThumbnail(localPath, 128);
    if (!isDir && isVideoSuffix(suffix) && !localPath.isEmpty()) {
        QIcon t = videoThumbnail(localPath, 128);
        if (!t.isNull()) return t;
    }
    if (!isDir && isAudioSuffix(suffix) && !localPath.isEmpty()) {
        QIcon t = audioCoverThumbnail(localPath, 128);
        if (!t.isNull()) return t;
    }
    if (!isDir && isPdfSuffix(suffix) && !localPath.isEmpty()) {
        QIcon t = pdfThumbnail(localPath, 128);
        if (!t.isNull()) return t;
    }

    static QHash<QString, QIcon> cache;
    static const QHash<QString, QString> suffixIcons = {
        {QStringLiteral("zip"), QStringLiteral("package-x-generic")},
        {QStringLiteral("tar"), QStringLiteral("package-x-generic")},
        {QStringLiteral("gz"), QStringLiteral("package-x-generic")},
        {QStringLiteral("bz2"), QStringLiteral("package-x-generic")},
        {QStringLiteral("xz"), QStringLiteral("package-x-generic")},
        {QStringLiteral("7z"), QStringLiteral("package-x-generic")},
        {QStringLiteral("rar"), QStringLiteral("package-x-generic")},
        {QStringLiteral("pdf"), QStringLiteral("application-pdf")},
        {QStringLiteral("iso"), QStringLiteral("application-x-cd-image")},
        {QStringLiteral("img"), QStringLiteral("application-x-cd-image")},
        {QStringLiteral("deb"), QStringLiteral("application-x-deb")},
        {QStringLiteral("rpm"), QStringLiteral("application-x-rpm")},
        {QStringLiteral("appimage"), QStringLiteral("application-vnd.appimage")},
        {QStringLiteral("png"), QStringLiteral("image-x-generic")},
        {QStringLiteral("jpg"), QStringLiteral("image-x-generic")},
        {QStringLiteral("jpeg"), QStringLiteral("image-x-generic")},
        {QStringLiteral("webp"), QStringLiteral("image-x-generic")},
        {QStringLiteral("gif"), QStringLiteral("image-x-generic")},
        {QStringLiteral("svg"), QStringLiteral("image-x-generic")},
        {QStringLiteral("mp3"), QStringLiteral("audio-x-generic")},
        {QStringLiteral("flac"), QStringLiteral("audio-x-generic")},
        {QStringLiteral("wav"), QStringLiteral("audio-x-generic")},
        {QStringLiteral("ogg"), QStringLiteral("audio-x-generic")},
        {QStringLiteral("mp4"), QStringLiteral("video-x-generic")},
        {QStringLiteral("mkv"), QStringLiteral("video-x-generic")},
        {QStringLiteral("webm"), QStringLiteral("video-x-generic")},
        {QStringLiteral("avi"), QStringLiteral("video-x-generic")},
        {QStringLiteral("txt"), QStringLiteral("text-x-generic")},
        {QStringLiteral("md"), QStringLiteral("text-markdown")},
        {QStringLiteral("json"), QStringLiteral("application-json")},
        {QStringLiteral("html"), QStringLiteral("text-html")},
        {QStringLiteral("sh"), QStringLiteral("text-x-script")},
        {QStringLiteral("py"), QStringLiteral("text-x-python")},
        {QStringLiteral("cpp"), QStringLiteral("text-x-c++src")},
        {QStringLiteral("h"), QStringLiteral("text-x-chdr")},
        {QStringLiteral("rs"), QStringLiteral("text-rust")},
        {QStringLiteral("js"), QStringLiteral("application-javascript")},
        {QStringLiteral("doc"), QStringLiteral("x-office-document")},
        {QStringLiteral("docx"), QStringLiteral("x-office-document")},
        {QStringLiteral("xls"), QStringLiteral("x-office-spreadsheet")},
        {QStringLiteral("xlsx"), QStringLiteral("x-office-spreadsheet")},
        {QStringLiteral("ppt"), QStringLiteral("x-office-presentation")},
        {QStringLiteral("pptx"), QStringLiteral("x-office-presentation")},
    };

    const QString key = isDir
        ? QStringLiteral("dir:") + (localPath.isEmpty() ? url.toString() : localPath)
        : QStringLiteral("file:") + suffix.toLower();

    const auto cached = cache.constFind(key);
    if (cached != cache.constEnd())
        return cached.value();

    QIcon icon;
    if (isDir) {
        icon = themedIcon(QStringLiteral("folder"), QStringLiteral("inode-directory"),
                          QStyle::SP_DirIcon);
    } else {
        const QString lower = suffix.toLower();
        if (lower == QLatin1String("appimage")) {
            const QStringList candidates = {
                QStringLiteral("application-vnd.appimage"),
                QStringLiteral("appimage"),
                QStringLiteral("application-x-appimage"),
                QStringLiteral("application-x-iso9660-appimage"),
                QStringLiteral("application-x-executable"),
            };
            for (const QString &name : candidates) {
                icon = QIcon::fromTheme(name);
                if (!icon.isNull())
                    break;
            }
            if (icon.isNull())
                icon = themedIcon(QStringLiteral("application-x-executable"), QStyle::SP_FileIcon);
        } else {
            icon = QIcon::fromTheme(suffixIcons.value(lower));
            if (icon.isNull()) {
                QMimeDatabase db;
                const QMimeType mime = suffix.isEmpty()
                    ? db.mimeTypeForName(QStringLiteral("application/octet-stream"))
                    : db.mimeTypeForFile(QStringLiteral("file.") + suffix, QMimeDatabase::MatchExtension);

                if (!mime.iconName().isEmpty())
                    icon = QIcon::fromTheme(mime.iconName());
                if (icon.isNull() && !mime.genericIconName().isEmpty())
                    icon = QIcon::fromTheme(mime.genericIconName());
            }
            if (icon.isNull())
                icon = themedIcon(QStringLiteral("text-x-generic"), QStyle::SP_FileIcon);
        }
    }

    if (cache.size() > 512)
        cache.clear();
    cache.insert(key, icon);
    return icon;
}

QIcon themedIcon(const QString &name, QStyle::StandardPixmap fallback)
{
    return themedIcon(name, QString(), fallback);
}

QIcon themedIcon(const QString &name, const QString &fallbackName, QStyle::StandardPixmap fallback)
{
    QIcon icon = QIcon::fromTheme(name);
    if (icon.isNull() && !fallbackName.isEmpty())
        icon = QIcon::fromTheme(fallbackName);
    if (icon.isNull() && qApp)
        icon = qApp->style()->standardIcon(fallback);
    return icon;
}

QUrl normalize(const QUrl &url)
{
    if (url.isLocalFile()) {
        QString path = QDir::cleanPath(url.toLocalFile());
        // KIO FUSE memasang trash:/ sebagai folder lokal; arahkan kembali ke
        // skema internal Hive agar Trash dikenali dan bisa dipulihkan.
        static const QRegularExpression kioTrashRe(
            QStringLiteral("^/run/user/\\d+/kio-fuse-[^/]+/trash/?$"));
        if (kioTrashRe.match(path).hasMatch())
            return QUrl(QStringLiteral("trash:/"));

        // KIO FUSE juga memasang recentlyused:/ sebagai folder lokal; arahkan
        // kembali ke skema internal Hive agar daftar Recent Files/Locations
        // dikonversi dengan benar, bukan menampilkan nama mentah kio-fuse.
        static const QRegularExpression kioRecentRe(
            QStringLiteral("^/run/user/\\d+/kio-fuse-[^/]+/recentlyused(?:/(files|locations))?/?$"));
        const QRegularExpressionMatch recentMatch = kioRecentRe.match(path);
        if (recentMatch.hasMatch()) {
            const QString category = recentMatch.captured(1).isEmpty()
                ? QStringLiteral("files")
                : recentMatch.captured(1);
            return QUrl(QStringLiteral("recentlyused:/%1/").arg(category));
        }
        if (path.isEmpty())
            path = QStringLiteral("/");
        return QUrl::fromLocalFile(path);
    }
    if (url.scheme() == QLatin1String("trash") || url.scheme() == QLatin1String("recentlyused")) {
        QString path = url.path();
        if (path.isEmpty())
            path = QStringLiteral("/");
        path = QDir::cleanPath(path);
        if (path.isEmpty())
            path = QStringLiteral("/");
        QUrl out(url.scheme() + QStringLiteral(":/"));
        out.setPath(path);
        return out;
    }
    return url;
}

QUrl parentOf(const QUrl &url)
{
    if (url.isLocalFile()) {
        QDir dir(url.toLocalFile());
        if (dir.cdUp())
            return QUrl::fromLocalFile(dir.absolutePath());
        return QUrl();
    }

    if (url.scheme() == QLatin1String("trash") || url.scheme() == QLatin1String("recentlyused")) {
        QUrl parent = url.adjusted(QUrl::StripTrailingSlash);
        QString path = parent.path();
        if (path.isEmpty() || path == QLatin1String("/"))
            return QUrl();
        const int slash = path.lastIndexOf(QLatin1Char('/'));
        path = slash <= 0 ? QStringLiteral("/") : path.left(slash);
        parent.setPath(path);
        return Fs::normalize(parent);
    }

    QUrl parent = url.adjusted(QUrl::StripTrailingSlash);
    QString path = parent.path();
    if (path.isEmpty() || path == QLatin1String("/"))
        return QUrl();

    const int slash = path.lastIndexOf(QLatin1Char('/'));
    path = slash <= 0 ? QStringLiteral("/") : path.left(slash);
    parent.setPath(path);
    return parent;
}

QString folderTitle(const QUrl &url)
{
    if (!url.isLocalFile()) {
        if (url.scheme() == QLatin1String("trash"))
            return QObject::tr("Trash");
        if (url.scheme() == QLatin1String("recentlyused")) {
            const QString path = url.path();
            if (path.startsWith(QLatin1String("/locations")))
                return QObject::tr("Recent Locations");
            return QObject::tr("Recent Files");
        }
        if (url.scheme() == QLatin1String("applications"))
            return QObject::tr("Applications");
        const QString last = url.fileName();
        return last.isEmpty() ? url.toDisplayString() : last;
    }

    const QString path = QDir::cleanPath(url.toLocalFile());
    if (path == QLatin1String("/"))
        return QObject::tr("File System");

    const QString name = QFileInfo(path).fileName();
    return name.isEmpty() ? path : name;
}

QList<QPair<QString, QUrl>> breadcrumb(const QUrl &url)
{
    QList<QPair<QString, QUrl>> crumbs;

    if (!url.isLocalFile()) {
        QString label = url.toDisplayString();
        if (url.scheme() == QLatin1String("trash"))
            label = QObject::tr("Trash");
        else if (url.scheme() == QLatin1String("recentlyused")) {
            if (url.path().startsWith(QLatin1String("/locations")))
                label = QObject::tr("Recent Locations");
            else
                label = QObject::tr("Recent Files");
        } else if (url.scheme() == QLatin1String("applications"))
            label = QObject::tr("Applications");
        crumbs.append({label, url});
        return crumbs;
    }

    const QString path = QDir::cleanPath(url.toLocalFile());
    crumbs.append({QObject::tr("File System"), QUrl::fromLocalFile(QStringLiteral("/"))});

    QString current;
    const QStringList parts = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        current += QLatin1Char('/') + part;
        crumbs.append({part, QUrl::fromLocalFile(current)});
    }

    return crumbs;
}

bool isImageSuffix(const QString &suffix)
{
    static const QStringList suffixes = {
        QStringLiteral("png"),  QStringLiteral("jpg"),  QStringLiteral("jpeg"),
        QStringLiteral("webp"), QStringLiteral("bmp"),  QStringLiteral("gif"),
        QStringLiteral("tif"),  QStringLiteral("tiff"), QStringLiteral("svg"),
        QStringLiteral("avif"), QStringLiteral("heic"), QStringLiteral("ico"),
    };
    return suffixes.contains(suffix.toLower());
}

bool isVideoSuffix(const QString &suffix)
{
    static const QStringList suffixes = {
        QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("webm"),
        QStringLiteral("avi"), QStringLiteral("mov"), QStringLiteral("mpg"),
        QStringLiteral("mpeg"), QStringLiteral("m4v"), QStringLiteral("flv"),
    };
    return suffixes.contains(suffix.toLower());
}

bool isPdfSuffix(const QString &suffix)
{
    return suffix.compare(QLatin1String("pdf"), Qt::CaseInsensitive) == 0;
}

QIcon pdfThumbnail(const QString &pdfPath, int size)
{
    static QHash<QString, QIcon> cache;
    const QFileInfo info(pdfPath);
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    QDir dir(base + QStringLiteral("/hive/thumbnails/pdf"));
    dir.mkpath(QStringLiteral("."));
    const QString key = QString::fromLatin1(QCryptographicHash::hash(
        (info.absoluteFilePath() + QLatin1Char('|')
         + QString::number(info.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|')
         + QString::number(info.size()) + QLatin1Char('|')
         + QString::number(size)).toUtf8(), QCryptographicHash::Sha1).toHex());
    if (cache.contains(key))
        return cache.value(key);

    const QString thumbPath = dir.filePath(key + QStringLiteral(".png"));
    if (QFile::exists(thumbPath)) {
        QIcon icon(thumbPath);
        if (!icon.isNull()) {
            if (cache.size() > 256) cache.clear();
            cache.insert(key, icon);
            return icon;
        }
    }

    // Halaman pertama dirender lewat poppler-utils (pdftoppm).
    const QString prefix = dir.filePath(key + QStringLiteral("-page"));
    QProcess proc;
    proc.start(QStringLiteral("pdftoppm"), QStringList()
               << QStringLiteral("-png")
               << QStringLiteral("-singlefile")
               << QStringLiteral("-f") << QStringLiteral("1")
               << QStringLiteral("-l") << QStringLiteral("1")
               << QStringLiteral("-scale-to") << QString::number(size)
               << pdfPath << prefix);
    proc.waitForFinished(15000);
    const QString rendered = prefix + QStringLiteral(".png");
    QImage img(rendered);
    QFile::remove(rendered);
    if (img.isNull())
        return QIcon();
    if (img.width() > size || img.height() > size)
        img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    img.save(thumbPath, "PNG");
    const QIcon icon(QPixmap::fromImage(img));
    if (cache.size() > 256) cache.clear();
    cache.insert(key, icon);
    return icon;
}

QIcon videoThumbnail(const QString &videoPath, int size)
{
    const QFileInfo info(videoPath);
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    QDir dir(base + QStringLiteral("/hive/thumbnails/videos"));
    dir.mkpath(QStringLiteral("."));
    const QString key = QString::fromLatin1(QCryptographicHash::hash((info.absoluteFilePath() + "|" + QString::number(info.lastModified().toMSecsSinceEpoch()) + "|wide").toUtf8(), QCryptographicHash::Sha1).toHex());
    const QString thumbPath = dir.filePath(key + QStringLiteral(".png"));
    if (QFile::exists(thumbPath)) {
        QIcon icon(thumbPath);
        if (!icon.isNull()) return icon;
    }
    // use ffmpeg to extract a frame, berbentuk layar lebar 16:9
    const int w = size;
    const int h = qMax(1, size * 9 / 16);
    QProcess proc;
    proc.start(QStringLiteral("ffmpeg"), QStringList() << QStringLiteral("-y") << QStringLiteral("-i") << videoPath << QStringLiteral("-ss") << QStringLiteral("00:00:00") << QStringLiteral("-frames:v") << QStringLiteral("1") << QStringLiteral("-update") << QStringLiteral("1") << QStringLiteral("-vf") << QStringLiteral("scale=%1:%2:force_original_aspect_ratio=increase,crop=%1:%2").arg(w).arg(h) << thumbPath);
    proc.waitForFinished(10000);
    if (QFile::exists(thumbPath)) {
        return QIcon(thumbPath);
    }
    return QIcon();
}

static QImage decodeEmbeddedPicture(const QByteArray &data)
{
    if (data.size() < 8)
        return QImage();
    QBuffer buffer(const_cast<QByteArray *>(&data));
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer);
    reader.setAutoTransform(true);
    return reader.read();
}

// Parse an ID3v2 APIC frame directly (no subprocess). Handles v2.3 and v2.4.
static QImage extractId3Cover(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QImage();
    const QByteArray header = f.read(10);
    if (header.size() < 10 || header.mid(0, 3) != QByteArray("ID3"))
        return QImage();
    const int major = static_cast<unsigned char>(header[3]);
    if (major < 3 || major > 4)
        return QImage();

    auto syncsafe = [](const uchar *p) -> quint32 {
        return (quint32(p[0] & 0x7F) << 21) | (quint32(p[1] & 0x7F) << 14)
            | (quint32(p[2] & 0x7F) << 7) | quint32(p[3] & 0x7F);
    };
    const quint32 tagSize = syncsafe(reinterpret_cast<const uchar *>(header.constData() + 6));
    const QByteArray body = f.read(tagSize);
    if (body.size() < int(tagSize))
        return QImage();

    int pos = 0;
    const int end = body.size();
    while (pos + 10 <= end) {
        const QByteArray frameId = body.mid(pos, 4);
        if (frameId == QByteArray("\0\0\0\0", 4))
            break;
        quint32 frameSize = 0;
        if (major == 4)
            frameSize = syncsafe(reinterpret_cast<const uchar *>(body.constData() + pos + 4));
        else
            frameSize = (quint32(uchar(body[pos + 4])) << 24) | (quint32(uchar(body[pos + 5])) << 16)
                | (quint32(uchar(body[pos + 6])) << 8) | quint32(uchar(body[pos + 7]));
        pos += 10;
        if (frameSize == 0 || pos + frameSize > end)
            break;
        if (frameId == QByteArray("APIC")) {
            const QByteArray frame = body.mid(pos, frameSize);
            int i = 0;
            if (i >= frame.size())
                return QImage();
            const uchar encoding = uchar(frame[i]);
            ++i;
            // MIME type: null-terminated latin1.
            int mimeEnd = frame.indexOf('\0', i);
            if (mimeEnd < 0)
                return QImage();
            i = mimeEnd + 1;
            if (i >= frame.size())
                return QImage();
            ++i; // picture type byte
            // Description: null-terminated, width depends on encoding.
            if (encoding == 1 || encoding == 2) {
                while (i + 1 < frame.size()) {
                    if (frame[i] == '\0' && frame[i + 1] == '\0') { i += 2; break; }
                    i += 2;
                }
            } else {
                int descEnd = frame.indexOf('\0', i);
                if (descEnd < 0)
                    return QImage();
                i = descEnd + 1;
            }
            if (i >= frame.size())
                return QImage();
            return decodeEmbeddedPicture(frame.mid(i));
        }
        pos += frameSize;
    }
    return QImage();
}

// Parse a FLAC PICTURE metadata block directly (no subprocess).
static QImage extractFlacCover(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QImage();
    const QByteArray magic = f.read(4);
    if (magic != QByteArray("fLaC"))
        return QImage();

    auto readU32 = [](const uchar *p) -> quint32 {
        return (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | quint32(p[3]);
    };

    while (!f.atEnd()) {
        const QByteArray blockHeader = f.read(4);
        if (blockHeader.size() < 4)
            break;
        const bool last = uchar(blockHeader[0]) & 0x80;
        const int blockType = uchar(blockHeader[0]) & 0x7F;
        const quint32 len = (quint32(uchar(blockHeader[1])) << 16)
            | (quint32(uchar(blockHeader[2])) << 8) | quint32(uchar(blockHeader[3]));
        if (blockType == 6) {
            const QByteArray block = f.read(len);
            if (block.size() < int(len))
                break;
            int i = 0;
            if (block.size() < 4) return QImage();
            i += 4; // picture type
            if (block.size() < i + 4) return QImage();
            const quint32 mimeLen = readU32(reinterpret_cast<const uchar *>(block.constData() + i));
            i += 4 + mimeLen;
            if (block.size() < i + 4) return QImage();
            const quint32 descLen = readU32(reinterpret_cast<const uchar *>(block.constData() + i));
            i += 4 + descLen + 16; // skip desc + width/height/depth/colors
            if (block.size() < i + 4) return QImage();
            const quint32 dataLen = readU32(reinterpret_cast<const uchar *>(block.constData() + i));
            i += 4;
            if (block.size() < i + int(dataLen)) return QImage();
            return decodeEmbeddedPicture(block.mid(i, dataLen));
        }
        if (!f.seek(f.pos() + len))
            break;
        if (last)
            break;
    }
    return QImage();
}

static QImage extractEmbeddedCover(const QString &path, const QString &suffix)
{
    const QString lower = suffix.toLower();
    if (lower == QLatin1String("mp3") || lower == QLatin1String("mp2"))
        return extractId3Cover(path);
    if (lower == QLatin1String("flac"))
        return extractFlacCover(path);
    return QImage();
}

// Gambar sampul di folder yang sama (cover/folder/front/album/thumb/art).
static QImage localFolderCover(const QString &audioPath)
{
    const QDir dir(QFileInfo(audioPath).absolutePath());
    static const char* kNames[] = {"cover", "folder", "front", "album", "thumb", "artwork", "art"};
    static const char* kExts[] = {"jpg", "jpeg", "png", "webp", "bmp", "gif"};
    for (const char* n : kNames) {
        for (const char* e : kExts) {
            const QString cand = dir.filePath(QStringLiteral("%1.%2").arg(QLatin1String(n), QLatin1String(e)));
            if (!QFile::exists(cand)) continue;
            const QImage img(cand);
            if (!img.isNull()) return img;
        }
    }
    return QImage();
}

// Path cache thumbnail audio (dipakai juga oleh prefetch async di model).
QString audioCoverCachePath(const QString &audioPath, int size)
{
    const QFileInfo info(audioPath);
    const QString key = QString::fromLatin1(QCryptographicHash::hash(
        (info.absoluteFilePath() + QLatin1Char('|')
         + QString::number(info.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|')
         + QString::number(size)).toUtf8(),
        QCryptographicHash::Sha1).toHex());
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    QDir dir(base + QStringLiteral("/hive/thumbnails/audio"));
    dir.mkpath(QStringLiteral("."));
    return dir.filePath(key + QStringLiteral(".png"));
}

// Cache cover milik bMusic (bila pernah diputar di sana) — pakai ulang tanpa network.
static QImage bMusicCover(const QString &audioPath)
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/Merdekasoft/bMusic/covers");
    const QByteArray key = QCryptographicHash::hash(audioPath.toUtf8(), QCryptographicHash::Sha1).toHex();
    const QString path = QDir(base).filePath(QString::fromLatin1(key) + QStringLiteral(".png"));
    if (!QFile::exists(path))
        return QImage();
    return QImage(path);
}

bool isAudioSuffix(const QString &suffix)
{
    static const QStringList suffixes = {
        QStringLiteral("mp3"), QStringLiteral("flac"), QStringLiteral("m4a"),
        QStringLiteral("aac"), QStringLiteral("ogg"), QStringLiteral("opus"),
        QStringLiteral("wav"), QStringLiteral("wma"), QStringLiteral("aiff"),
        QStringLiteral("aif"), QStringLiteral("alac"), QStringLiteral("ape"),
        QStringLiteral("wv"), QStringLiteral("mp2"), QStringLiteral("amr"),
    };
    return suffixes.contains(suffix.toLower());
}

QIcon audioCoverThumbnail(const QString &audioPath, int size)
{
    static QHash<QString, QIcon> cache;
    const QFileInfo info(audioPath);
    const QString key = QString::fromLatin1(QCryptographicHash::hash(
        (info.absoluteFilePath() + QLatin1Char('|')
         + QString::number(info.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|')
         + QString::number(size)).toUtf8(),
        QCryptographicHash::Sha1).toHex());
    const auto cached = cache.constFind(key);
    if (cached != cache.constEnd())
        return cached.value();

    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    QDir dir(base + QStringLiteral("/hive/thumbnails/audio"));
    dir.mkpath(QStringLiteral("."));
    const QString thumbPath = dir.filePath(key + QStringLiteral(".png"));
    const QString nonePath = thumbPath + QStringLiteral(".none");

    if (QFile::exists(thumbPath)) {
        QIcon icon(thumbPath);
        if (!icon.isNull()) {
            if (cache.size() > 512)
                cache.clear();
            cache.insert(key, icon);
            return icon;
        }
        QFile::remove(thumbPath);
    }
    // Sudah pasti tidak punya cover (ditandai prefetch) -> jangan ulangi.
    if (QFile::exists(nonePath))
        return QIcon();

    // 1) Cover tertanam (ID3/FLAC) — cepat, tanpa subprocess.
    QImage img = extractEmbeddedCover(audioPath, info.suffix());
    // 2) Gambar sampul di folder yang sama.
    if (img.isNull())
        img = localFolderCover(audioPath);
    // 3) Pakai ulang cover yang sudah di-cache bMusic.
    if (img.isNull())
        img = bMusicCover(audioPath);
    // Catatan: prefetch online (jaringan) dilakukan async oleh model, bukan di sini,
    // agar tidak memblokir/terjebak event loop saat view sedang digambar.

    if (!img.isNull()) {
        if (img.width() > size || img.height() > size)
            img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        img.save(thumbPath, "PNG");
        QIcon icon(QPixmap::fromImage(img));
        if (cache.size() > 512)
            cache.clear();
        cache.insert(key, icon);
        return icon;
    }
    return QIcon();
}

bool audioHasCoverArt(const QString &audioPath, int size)
{
    // Sumber kebenaran tunggal: audioCoverThumbnail mengembalikan ikon nyata
    // hanya bila ada cover (embedded/folder/bMusic/online). Ikon fallback audio
    // tidak pernah lewat sini, jadi null berarti tidak punya cover art.
    return !audioCoverThumbnail(audioPath, size).isNull();
}

static QString thumbCacheKey(const QString &imagePath, int size)
{
    const QFileInfo info(imagePath);
    const QString raw = info.absoluteFilePath() + QLatin1Char('|')
        + QString::number(info.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|')
        + QString::number(info.size()) + QLatin1Char('|') + QString::number(size);
    return QString::fromLatin1(QCryptographicHash::hash(raw.toUtf8(), QCryptographicHash::Sha1).toHex());
}

static QString imageThumbCachePath(const QString &imagePath, int size)
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    QDir dir(base + QStringLiteral("/hive/thumbnails/images"));
    dir.mkpath(QStringLiteral("."));
    return dir.filePath(thumbCacheKey(imagePath, size) + QStringLiteral(".png"));
}

QIcon imageThumbnail(const QString &imagePath, int size)
{
    static QHash<QString, QIcon> cache;
    const QFileInfo info(imagePath);
    const QString key = thumbCacheKey(imagePath, size);
    if (cache.contains(key)) return cache.value(key);

    const QString thumbPath = imageThumbCachePath(imagePath, size);
    if (QFile::exists(thumbPath)) {
        QIcon icon(thumbPath);
        if (!icon.isNull()) { if (cache.size() > 512) cache.clear(); cache.insert(key, icon); return icon; }
    }

    QImageReader reader(imagePath);
    reader.setAutoTransform(true);
    const QSize orig = reader.size();
    if (orig.isValid()) {
        const QSize scaled = orig.scaled(size, size, Qt::KeepAspectRatio);
        reader.setScaledSize(scaled);
    }
    QImage img = reader.read();
    QIcon icon;
    if (!img.isNull()) {
        if (img.width() > size || img.height() > size)
            img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        img.save(thumbPath, "PNG");
        icon = QIcon(QPixmap::fromImage(img));
    }
    if (icon.isNull()) {
        icon = themedIcon(QStringLiteral("image-x-generic"),
                          QStringLiteral("image-x-generic-symbolic"),
                          QStyle::SP_FileIcon);
        // Do not cache a null fallback: a later plugin/style change must be able to recover.
        if (icon.isNull())
            return icon;
    }
    if (cache.size() > 512) cache.clear();
    cache.insert(key, icon);
    return icon;
}

namespace {

void setError(QString *error, const QString &message)
{
    if (error)
        *error = message;
}

bool removeExistingTarget(const QString &path, QString *error)
{
    const QFileInfo info(path);
    if (!info.exists())
        return true;
    const bool ok = info.isSymLink() || !info.isDir()
        ? QFile::remove(path)
        : QDir(path).removeRecursively();
    if (!ok)
        setError(error, QObject::tr("Failed to replace '%1'.").arg(info.fileName()));
    return ok;
}

bool ensureExecutable(const QString &path)
{
    QFileInfo info(path);
    if (!info.exists())
        return false;
    QFileDevice::Permissions perms = QFile::permissions(path);
    const QFileDevice::Permissions execBits =
        QFileDevice::ExeOwner | QFileDevice::ExeUser | QFileDevice::ExeGroup | QFileDevice::ExeOther;
    if ((perms & execBits) == 0)
        return QFile::setPermissions(path, perms | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
    return true;
}

QString uniqueTempDir(const QString &prefix)
{
    const QString base = QDir::tempPath() + QLatin1Char('/') + prefix
        + QStringLiteral("_%1_%2").arg(QCoreApplication::applicationPid())
        .arg(QDateTime::currentMSecsSinceEpoch());
    QString candidate = base;
    int n = 1;
    while (QFileInfo::exists(candidate))
        candidate = base + QStringLiteral("_%1").arg(n++);
    QDir().mkpath(candidate);
    return candidate;
}

QString uniqueExtractDir(const QString &parent, const QString &stem)
{
    QString candidate = QDir(parent).filePath(stem + QStringLiteral("_extracted"));
    int n = 2;
    while (QFileInfo::exists(candidate))
        candidate = QDir(parent).filePath(stem + QStringLiteral("_extracted_%1").arg(n++));
    return candidate;
}

bool moveDir(const QString &src, const QString &dst)
{
    if (QDir().rename(src, dst))
        return true;

    QDir srcDir(src);
    if (!srcDir.exists())
        return false;
    if (!QDir().mkpath(dst))
        return false;

    const QFileInfoList entries = srcDir.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden | QDir::System);
    for (const QFileInfo &entry : entries) {
        const QString target = QDir(dst).filePath(entry.fileName());
        if (entry.isDir()) {
            if (!moveDir(entry.absoluteFilePath(), target))
                return false;
        } else {
            if (QFileInfo::exists(target))
                QFile::remove(target);
            if (!QFile::rename(entry.absoluteFilePath(), target)) {
                if (!QFile::copy(entry.absoluteFilePath(), target))
                    return false;
                QFile::remove(entry.absoluteFilePath());
            }
        }
    }
    return srcDir.rmdir(src);
}

QString sanitizeAppId(const QString &stem)
{
    QString out;
    out.reserve(stem.size());
    for (const QChar c : stem.toLower()) {
        if (c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_'))
            out.append(c);
        else
            out.append(QLatin1Char('_'));
    }
    return out.isEmpty() ? QStringLiteral("application") : out;
}

struct DesktopMeta {
    QString name;
    QString comment;
    QString categories = QStringLiteral("Utility;");
    bool terminal = false;
};

DesktopMeta readDesktopMeta(const QString &root, const QString &fallbackName)
{
    DesktopMeta meta;
    meta.name = fallbackName;
    meta.comment = QStringLiteral("Integrated AppImage: %1").arg(fallbackName);

    QDirIterator it(root, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::NoIteratorFlags);
    while (it.hasNext()) {
        const QString desktopPath = it.next();
        QFile f(desktopPath);
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        bool inDesktopEntry = false;
        while (!f.atEnd()) {
            const QString line = QString::fromUtf8(f.readLine()).trimmed();
            if (line.startsWith(QLatin1Char('['))) {
                inDesktopEntry = line == QLatin1String("[Desktop Entry]");
                continue;
            }
            if (!inDesktopEntry || line.startsWith(QLatin1Char('#')))
                continue;
            const int eq = line.indexOf(QLatin1Char('='));
            if (eq <= 0)
                continue;
            const QString key = line.left(eq).trimmed();
            const QString value = line.mid(eq + 1).trimmed();
            if (key == QLatin1String("Name") && !value.isEmpty())
                meta.name = value;
            else if (key == QLatin1String("Comment"))
                meta.comment = value;
            else if (key == QLatin1String("Categories"))
                meta.categories = value;
            else if (key == QLatin1String("Terminal"))
                meta.terminal = value.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0;
        }
        break;
    }
    return meta;
}

qint64 iconScore(const QString &path, const QString &dirIconTarget)
{
    qint64 score = 0;
    const QString fileName = QFileInfo(path).fileName();
    const QString p = path;

    if (!dirIconTarget.isEmpty()) {
        if (fileName == dirIconTarget)
            score += 100000;
        else if (fileName.contains(QString(dirIconTarget).remove(QLatin1String(".png"))))
            score += 50000;
    }

    if (p.contains(QLatin1String("/apps/")) || p.endsWith(QLatin1String("/apps")))
        score += 20000;
    else if (p.contains(QLatin1String("/mimetypes/")))
        score -= 30000;

    const QImage img(path);
    if (!img.isNull()) {
        if (img.width() == img.height())
            score += 10000;
        score += qint64(qMin(img.width(), 512)) * qint64(qMin(img.height(), 512));
    } else {
        score += QFileInfo(path).size() / 10;
    }
    return score;
}

QString findBestIcon(const QString &root)
{
    const QString dirIcon = QDir(root).filePath(QStringLiteral(".DirIcon"));
    QString dirIconTarget;
    const QFileInfo dirIconInfo(dirIcon);
    if (dirIconInfo.isSymLink())
        dirIconTarget = QFileInfo(dirIconInfo.symLinkTarget()).fileName();

    QStringList candidates;
    QDirIterator it(root, {QStringLiteral("*.png"), QStringLiteral("*.svg")},
                     QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext())
        candidates.append(it.next());
    if (QFileInfo::exists(dirIcon) && !candidates.contains(dirIcon))
        candidates.append(dirIcon);
    if (candidates.isEmpty())
        return QString();

    auto best = std::max_element(candidates.begin(), candidates.end(),
                                 [&dirIconTarget](const QString &a, const QString &b) {
                                     return iconScore(a, dirIconTarget) < iconScore(b, dirIconTarget);
                                 });
    return best == candidates.end() ? QString() : *best;
}


bool runAppImageExtract(const QString &appImagePath, const QString &workDir, const QStringList &patterns)
{
    for (const QString &pattern : patterns) {
        QProcess proc;
        proc.setWorkingDirectory(workDir);
        proc.start(appImagePath, {QStringLiteral("--appimage-extract"), pattern});
        proc.waitForFinished(120000);
    }
    return QDir(workDir).exists(QStringLiteral("squashfs-root"));
}

} // namespace

static QString appImageCacheKey(const QString &appImagePath)
{
    const QFileInfo info(appImagePath);
    const QString raw = info.absoluteFilePath() + QLatin1Char('|')
        + QString::number(info.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|')
        + QString::number(info.size());
    return QString::fromLatin1(QCryptographicHash::hash(raw.toUtf8(), QCryptographicHash::Sha1).toHex());
}

static QString appImageThumbCachePath(const QString &appImagePath)
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    QDir dir(base + QStringLiteral("/hive/thumbnails/appimages"));
    dir.mkpath(QStringLiteral("."));
    return dir.filePath(appImageCacheKey(appImagePath) + QStringLiteral(".png"));
}

QIcon appImageIcon(const QString &appImagePath)
{
    static QHash<QString, QIcon> cache;
    const QString key = appImageCacheKey(appImagePath);
    const auto cached = cache.constFind(key);
    if (cached != cache.constEnd())
        return cached.value();

    const QString thumbPath = appImageThumbCachePath(appImagePath);
    if (QFile::exists(thumbPath)) {
        QIcon icon(thumbPath);
        if (!icon.isNull()) {
            cache.insert(key, icon);
            return icon;
        }
    }

    ensureExecutable(appImagePath);
    const QString tmpDir = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                               .filePath(QStringLiteral("hive-appimg-icon-")
                                         + QString::fromLatin1(QCryptographicHash::hash(
                                               appImagePath.toUtf8(), QCryptographicHash::Sha1).toHex().left(12)));
    QDir(tmpDir).removeRecursively();
    QDir().mkpath(tmpDir);

    // AppImage runtimes only honour the first --appimage-extract pattern, so
    // run one short process per pattern. Theme icons are usually symlinks into
    // share/icons; extracting only *.png leaves those targets missing and a
    // generic icon was shown instead of the application icon.
    static const QStringList patterns = {
        QStringLiteral(".DirIcon"),
        QStringLiteral("*.desktop"),
        QStringLiteral("*.png"),
        QStringLiteral("*.svg"),
        QStringLiteral("share/icons/*"),
        QStringLiteral("usr/share/icons/*"),
        QStringLiteral("icons/*"),
        QStringLiteral("usr/share/pixmaps/*"),
    };
    for (const QString &pattern : patterns) {
        QProcess proc;
        proc.setWorkingDirectory(tmpDir);
        proc.start(appImagePath, {QStringLiteral("--appimage-extract"), pattern});
        proc.waitForFinished(4000);
    }

    const QString root = QDir(tmpDir).filePath(QStringLiteral("squashfs-root"));
    const QString iconPath = findBestIcon(root);
    QIcon icon;
    if (!iconPath.isEmpty()) {
        icon = QIcon(iconPath);
        if (!icon.isNull()) {
            const QPixmap pm = icon.pixmap(256, 256);
            if (!pm.isNull())
                pm.save(thumbPath, "PNG");
        }
    }
    QDir(tmpDir).removeRecursively();

    if (icon.isNull())
        icon = themedIcon(QStringLiteral("application-vnd.appimage"),
                          QStringLiteral("application-x-executable"), QStyle::SP_FileIcon);
    if (icon.isNull())
        return icon; // allow a later retry instead of caching the failure
    if (cache.size() > 256)
        cache.clear();
    cache.insert(key, icon);
    return icon;
}


bool isAppImageFile(const QUrl &url)
{
    if (!url.isLocalFile())
        return false;
    const QString path = url.toLocalFile();
    const QFileInfo info(path);
    const QString ext = info.suffix().toLower();
    if (ext == QLatin1String("appimage"))
        return true;

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray header = f.read(64);
    if (header.size() >= 11
        && static_cast<unsigned char>(header[0]) == 0x7f
        && header[1] == 'E' && header[2] == 'L' && header[3] == 'F'
        && static_cast<unsigned char>(header[8]) == 0x41
        && static_cast<unsigned char>(header[9]) == 0x49
        && static_cast<unsigned char>(header[10]) == 0x02) {
        return true;
    }

    QMimeDatabase db;
    const QMimeType mime = db.mimeTypeForFile(path, QMimeDatabase::MatchContent);
    const QString name = mime.name().toLower();
    return name == QLatin1String("application/vnd.appimage")
        || name == QLatin1String("application/x-iso9660-appimage");
}

bool isUserDesktopEntry(const QString &desktopFilePath)
{
    const QString clean = QDir::cleanPath(desktopFilePath);
    const QString home = QDir::homePath();
    if (clean.startsWith(QDir::cleanPath(home) + QStringLiteral("/Applications/")))
        return true;
    const QString userApps = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    return !userApps.isEmpty()
        && clean.startsWith(QDir::cleanPath(userApps) + QLatin1Char('/'));
}

QString packageOwningPath(const QString &path)
{
    QProcess proc;
    proc.start(QStringLiteral("dpkg-query"),
               {QStringLiteral("-S"), path});
    if (!proc.waitForStarted(3000))
        return QString();
    proc.waitForFinished(10000);
    const QString out = QString::fromLocal8Bit(proc.readAllStandardOutput());
    const QStringList lines = out.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const int sep = line.indexOf(QStringLiteral(": "));
        if (sep <= 0)
            continue;
        // "paket:amd64: /usr/share/..." -> buang arsitekturnya.
        return line.left(sep).section(QLatin1Char(':'), 0, 0).trimmed();
    }
    return QString();
}

// Id launcher Plasma: path relatif terhadap folder aplikasi, '/' jadi '-'.
static QString launcherIdForPath(const QString &desktopFilePath)
{
    const QString clean = QDir::cleanPath(desktopFilePath);
    const QStringList dirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    for (const QString &dir : dirs) {
        const QString root = QDir::cleanPath(dir) + QLatin1Char('/');
        if (!clean.startsWith(root))
            continue;
        QString rel = clean.mid(root.size());
        rel.replace(QLatin1Char('/'), QLatin1Char('-'));
        return rel;
    }
    return QString();
}

bool taskManagerLauncherId(const QString &desktopFilePath, QString *launcherId,
                           QString *error)
{
    const QFileInfo info(desktopFilePath);
    if (!info.exists() || !info.isFile()) {
        setError(error, QObject::tr("Desktop entry not found: %1").arg(desktopFilePath));
        return false;
    }

    // Sudah berada di folder aplikasi XDG: id bisa diresolusi Plasma apa adanya.
    QString id = launcherIdForPath(info.absoluteFilePath());
    if (!id.isEmpty()) {
        if (launcherId)
            *launcherId = id;
        return true;
    }

    // Entri di luar XDG (mis. ~/Applications): Plasma tidak akan menemukan
    // "applications:<file>.desktop", jadi salin dulu ke folder aplikasi pengguna.
    const QString userDir = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    if (userDir.isEmpty() || !QDir().mkpath(userDir)) {
        setError(error, QObject::tr("Cannot create the applications folder: %1").arg(userDir));
        return false;
    }

    const QString target = userDir + QLatin1Char('/') + info.fileName();
    const bool sameFile = QFileInfo::exists(target)
        && QFileInfo(target).canonicalFilePath() == info.canonicalFilePath();
    if (!sameFile && !QFile::exists(target)) {
        if (!QFile::copy(info.absoluteFilePath(), target)) {
            setError(error, QObject::tr("Cannot copy the desktop entry to %1").arg(userDir));
            return false;
        }
    } else if (!sameFile) {
        // Nama sama tapi isi berbeda: entri yang dipilih pengguna yang menang.
        QFile::remove(target);
        if (!QFile::copy(info.absoluteFilePath(), target)) {
            setError(error, QObject::tr("Cannot update the desktop entry in %1").arg(userDir));
            return false;
        }
    }

    if (launcherId)
        *launcherId = info.fileName();
    return true;
}

// Cek apakah panel Plasma punya widget task manager (icontasks/taskmanager).
static bool hasPlasmaTaskManager()
{
    const QString cfg = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/plasma-org.kde.plasma.desktop-appletsrc");
    QFile file(cfg);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    // File KConfig memakai grup bersarang "[Containments][5]", yang tidak
    // dibaca QSettings sebagai grup; cari penanda plugin apa adanya.
    const QString text = QString::fromLocal8Bit(file.readAll());
    return text.contains(QLatin1String("plugin=org.kde.plasma.icontasks"))
        || text.contains(QLatin1String("plugin=org.kde.plasma.taskmanager"));
}

// Jalankan JavaScript di plasmashell dan ambil stdout-nya. Script Plasma bisa
// melaporkan hasil lewat print(), jadi keberhasilan tidak lagi ditebak dari exit
// code qdbus saja.
static bool runPlasmaScript(const QString &script, QString *output, QString *error)
{
    QStringList failures;
    const QStringList tools = {QStringLiteral("qdbus6"), QStringLiteral("qdbus")};
    for (const QString &tool : tools) {
        QProcess proc;
        proc.start(tool, {QStringLiteral("org.kde.plasmashell"),
                          QStringLiteral("/PlasmaShell"),
                          QStringLiteral("org.kde.PlasmaShell.evaluateScript"),
                          script});
        if (!proc.waitForStarted(3000)) {
            failures.append(QObject::tr("%1 not found").arg(tool));
            continue;
        }
        if (!proc.waitForFinished(15000)) {
            proc.kill();
            proc.waitForFinished(1000);
            failures.append(QObject::tr("%1 timed out").arg(tool));
            continue;
        }

        const QString err = QString::fromLocal8Bit(proc.readAllStandardError()).trimmed();
        if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
            failures.append(err.isEmpty()
                ? QObject::tr("%1 failed with exit code %2")
                      .arg(tool).arg(proc.exitCode())
                : err);
            continue;
        }

        if (output)
            *output = QString::fromLocal8Bit(proc.readAllStandardOutput());
        return true;
    }

    setError(error, failures.join(QStringLiteral("; ")));
    return false;
}

bool pinToTaskManager(const QString &desktopFilePath, QString *error)
{
    if (!hasPlasmaTaskManager()) {
        setError(error, QObject::tr(
            "No task manager found on the Plasma panel. Add the Task Manager widget first."));
        return false;
    }

    QString id;
    if (!taskManagerLauncherId(desktopFilePath, &id, error))
        return false;

    // Ditulis lewat script Plasma; reloadConfig() membuat widget memuat ulang
    // daftar launcher seketika tanpa restart plasmashell. Hasil penulisan dibaca
    // ulang di dalam script dan dilaporkan lewat print() sebagai bukti.
    const QString script = QStringLiteral(
        "var entry = '%1';\n"
        "var total = 0;\n"
        "var result = 'none';\n"
        "function hivePin(w) {\n"
        "  total++;\n"
        "  w.currentConfigGroup = ['General'];\n"
        "  var list = w.readConfig('launchers', []);\n"
        "  if (typeof list === 'string')\n"
        "    list = list.split(',');\n"
        "  var current = [];\n"
        "  for (var k = 0; k < list.length; k++)\n"
        "    current.push(String(list[k]));\n"
        "  if (current.indexOf(entry) >= 0) {\n"
        "    result = 'already';\n"
        "    return;\n"
        "  }\n"
        "  current.push(entry);\n"
        "  w.writeConfig('launchers', current);\n"
        "  w.reloadConfig();\n"
        "  w.currentConfigGroup = ['General'];\n"
        "  var check = w.readConfig('launchers', []);\n"
        "  if (typeof check === 'string')\n"
        "    check = check.split(',');\n"
        "  var verified = false;\n"
        "  for (var m = 0; m < check.length; m++)\n"
        "    if (String(check[m]) === entry)\n"
        "      verified = true;\n"
        "  result = verified ? 'pinned' : 'rejected';\n"
        "}\n"
        "var allPanels = panels();\n"
        "for (var i = 0; i < allPanels.length; i++) {\n"
        "  var widgets = allPanels[i].widgets();\n"
        "  for (var j = 0; j < widgets.length; j++) {\n"
        "    var t = String(widgets[j].type);\n"
        "    if (t === 'org.kde.plasma.icontasks' || t === 'org.kde.plasma.taskmanager')\n"
        "      hivePin(widgets[j]);\n"
        "  }\n"
        "}\n"
        "print('HIVE_PIN ' + result + ' ' + total);\n")
        // Nilai launcher Plasma wajib memakai skema "applications:"; tanpa itu
        // entri tersimpan di konfigurasi tapi tidak pernah tampil di panel.
        .arg(QStringLiteral("applications:") + id);

    QString output;
    QString scriptError;
    if (!runPlasmaScript(script, &output, &scriptError)) {
        setError(error, QObject::tr("Could not reach plasmashell: %1").arg(scriptError));
        return false;
    }

    // Cari baris hasil dari script: "HIVE_PIN <status> <jumlah widget>".
    QString status;
    int widgetCount = 0;
    const QStringList lines = output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (!trimmed.startsWith(QLatin1String("HIVE_PIN ")))
            continue;
        const QStringList parts = trimmed.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() >= 3) {
            status = parts.at(1);
            widgetCount = parts.at(2).toInt();
        }
    }

    if (widgetCount <= 0) {
        setError(error, QObject::tr(
            "No task manager widget answered on the Plasma panel. Check that the panel "
            "has an Icons-only Task Manager."));
        return false;
    }
    if (status == QLatin1String("pinned") || status == QLatin1String("already"))
        return true;
    if (status == QLatin1String("rejected")) {
        setError(error, QObject::tr(
            "Plasma did not keep the launcher \"applications:%1\". The desktop entry may "
            "be invalid or hidden.").arg(id));
        return false;
    }

    setError(error, QObject::tr(
        "Plasma did not report the pin result. Try restarting the Plasma shell."));
    return false;
}

bool isInApplicationsFolder(const QUrl &url)
{
    if (!url.isLocalFile())
        return false;
    const QString home = QDir::homePath();
    if (home.isEmpty())
        return false;
    const QDir appsDir(home + QStringLiteral("/Applications"));
    const QString appsPath = appsDir.absolutePath();

    const QString canonicalPath = QFileInfo(url.toLocalFile()).canonicalFilePath();
    const QString canonicalApps = QFileInfo(appsPath).canonicalFilePath();
    if (!canonicalPath.isEmpty() && !canonicalApps.isEmpty())
        return canonicalPath.startsWith(canonicalApps + QLatin1Char('/')) || canonicalPath == canonicalApps;

    const QString cleanPath = QDir::cleanPath(url.toLocalFile());
    return cleanPath.startsWith(appsPath + QLatin1Char('/')) || cleanPath == appsPath;
}

bool runAppImage(const QString &path, QString *error)
{
    const QFileInfo info(path);
    if (!info.exists()) {
        setError(error, QObject::tr("AppImage does not exist: %1").arg(path));
        return false;
    }
    ensureExecutable(path);

    const QString workdir = info.absolutePath().isEmpty() ? QStringLiteral("/tmp") : info.absolutePath();

    auto tryStart = [&](const QStringList &args) -> bool {
        QProcess *proc = new QProcess(qApp);
        proc->setWorkingDirectory(workdir);
        proc->setProgram(path);
        proc->setArguments(args);
        QObject::connect(proc, &QProcess::errorOccurred, proc, &QObject::deleteLater);
        QObject::connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                         proc, &QObject::deleteLater);
        proc->start();
        if (!proc->waitForStarted(3000)) {
            proc->deleteLater();
            return false;
        }
        return true;
    };

    if (tryStart({}))
        return true;
    if (tryStart({QStringLiteral("--appimage-extract-and-run")}))
        return true;

    setError(error, QObject::tr("Failed to execute AppImage at %1").arg(path));
    return false;
}

QString extractAppImageContents(const QString &path, QString *error)
{
    const QFileInfo info(path);
    if (!info.exists()) {
        setError(error, QObject::tr("AppImage does not exist: %1").arg(path));
        return QString();
    }
    ensureExecutable(path);

    const QString parentDir = info.absolutePath();
    const QString stem = info.completeBaseName().isEmpty() ? QStringLiteral("appimage") : info.completeBaseName();
    const QString targetDir = uniqueExtractDir(parentDir, stem);
    const QString tempDir = uniqueTempDir(QStringLiteral("hive_ai_extract"));

    QProcess proc;
    proc.setWorkingDirectory(tempDir);
    proc.start(path, {QStringLiteral("--appimage-extract")});
    if (!proc.waitForFinished(300000)) {
        proc.kill();
        QDir(tempDir).removeRecursively();
        setError(error, QObject::tr("AppImage extraction timed out."));
        return QString();
    }

    const QString squashfsRoot = QDir(tempDir).filePath(QStringLiteral("squashfs-root"));
    if (!QDir(squashfsRoot).exists()) {
        const QString err = QString::fromLocal8Bit(proc.readAllStandardError()).trimmed();
        QDir(tempDir).removeRecursively();
        setError(error, err.isEmpty() ? QObject::tr("AppImage extraction failed.") : err);
        return QString();
    }

    if (!moveDir(squashfsRoot, targetDir)) {
        QDir(tempDir).removeRecursively();
        setError(error, QObject::tr("Failed to move extracted contents to %1").arg(targetDir));
        return QString();
    }

    QDir(tempDir).removeRecursively();
    return targetDir;
}

QString integrateAppImage(const QString &path, QString *error)
{
    const QFileInfo info(path);
    if (!info.exists()) {
        setError(error, QObject::tr("AppImage does not exist: %1").arg(path));
        return QString();
    }
    ensureExecutable(path);

    const QString absPath = info.canonicalFilePath().isEmpty() ? info.absoluteFilePath() : info.canonicalFilePath();
    const QString stem = info.completeBaseName().isEmpty() ? QStringLiteral("application") : info.completeBaseName();
    const QString appId = sanitizeAppId(stem);

    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString appsDir = QDir(dataDir).filePath(QStringLiteral("applications"));
    const QString iconsDir = QDir(dataDir).filePath(QStringLiteral("icons/hicolor/128x128/apps"));
    QDir().mkpath(appsDir);
    QDir().mkpath(iconsDir);

    const QString tempDir = uniqueTempDir(QStringLiteral("hive_ai_integrate"));
    runAppImageExtract(absPath, tempDir,
                       {QStringLiteral("*.desktop"), QStringLiteral(".DirIcon"), QStringLiteral("*.png"),
                        QStringLiteral("usr/share/icons/*"), QStringLiteral("share/icons/*")});

    const QString root = QDir(tempDir).filePath(QStringLiteral("squashfs-root"));
    const DesktopMeta meta = QDir(root).exists() ? readDesktopMeta(root, stem) : DesktopMeta{stem, QStringLiteral("Integrated AppImage: %1").arg(stem), QStringLiteral("Utility;"), false};

    QString iconDestName = QStringLiteral("appimage_%1").arg(appId);
    const QString bestIcon = QDir(root).exists() ? findBestIcon(root) : QString();
    if (!bestIcon.isEmpty()) {
        const QString iconFile = QDir(iconsDir).filePath(iconDestName + QStringLiteral(".png"));
        QFile::remove(iconFile);
        if (!QFile::copy(bestIcon, iconFile))
            iconDestName = QStringLiteral("application-vnd.appimage");
    } else {
        iconDestName = QStringLiteral("application-vnd.appimage");
    }

    const QString desktopPath = QDir(appsDir).filePath(QStringLiteral("appimage_%1.desktop").arg(appId));
    const QString desktopContent = QStringLiteral(
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=%1\n"
        "Comment=%2\n"
        "Exec=\"%3\" %U\n"
        "Icon=%4\n"
        "Terminal=%5\n"
        "Categories=%6\n"
        "X-AppImage-IntegratedBy=Hive\n")
                                       .arg(meta.name, meta.comment, absPath, iconDestName,
                                            meta.terminal ? QStringLiteral("true") : QStringLiteral("false"),
                                            meta.categories);

    QSaveFile desktopFile(desktopPath);
    if (!desktopFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QDir(tempDir).removeRecursively();
        setError(error, QObject::tr("Failed to write desktop entry: %1").arg(desktopPath));
        return QString();
    }
    desktopFile.write(desktopContent.toUtf8());
    if (!desktopFile.commit()) {
        QDir(tempDir).removeRecursively();
        setError(error, QObject::tr("Failed to save desktop entry: %1").arg(desktopPath));
        return QString();
    }

    QProcess::startDetached(QStringLiteral("update-desktop-database"), {appsDir});
    QDir(tempDir).removeRecursively();
    return meta.name;
}

QString appImageInstallDestination(const QString &sourcePath)
{
    const QString home = QDir::homePath();
    if (home.isEmpty())
        return QString();
    return QDir(QDir(home).filePath(QStringLiteral("Applications")))
        .filePath(QFileInfo(sourcePath).fileName());
}

bool uninstallAppImage(const QString &appImagePath, QString *error)
{
    if (!isInApplicationsFolder(QUrl::fromLocalFile(appImagePath))) {
        setError(error, QObject::tr("Only AppImages in ~/Applications can be uninstalled here."));
        return false;
    }
    if (!isAppImageFile(QUrl::fromLocalFile(appImagePath))) {
        setError(error, QObject::tr("\"%1\" is not an AppImage.").arg(appImagePath));
        return false;
    }
    if (!QFile::remove(appImagePath)) {
        setError(error, QObject::tr("Could not remove \"%1\".").arg(appImagePath));
        return false;
    }

    cleanupIntegratedAppImage(appImagePath);
    return true;
}

bool installAppImageToApplications(const QString &sourcePath, QString *appName,
                                   QString *destPath, QString *error)
{
    const QFileInfo srcInfo(sourcePath);
    if (!srcInfo.exists()) {
        setError(error, QObject::tr("AppImage does not exist: %1").arg(sourcePath));
        return false;
    }

    const QString target = appImageInstallDestination(sourcePath);
    if (target.isEmpty()) {
        setError(error, QObject::tr("Could not locate home directory."));
        return false;
    }
    const QString applicationsDir = QFileInfo(target).absolutePath();
    if (!QDir().mkpath(applicationsDir)) {
        setError(error, QObject::tr("Failed to create ~/Applications."));
        return false;
    }
    const QString srcCanonical = srcInfo.canonicalFilePath();
    const QString dstCanonical = QFileInfo(target).canonicalFilePath();
    const bool needCopy = srcCanonical.isEmpty() || dstCanonical.isEmpty() ? srcInfo.absoluteFilePath() != QFileInfo(target).absoluteFilePath() : srcCanonical != dstCanonical;

    if (needCopy) {
        if (QFileInfo::exists(target))
            QFile::remove(target);
        if (!QFile::copy(srcInfo.absoluteFilePath(), target)) {
            setError(error, QObject::tr("Failed to copy AppImage into ~/Applications."));
            return false;
        }
    }

    ensureExecutable(target);
    QString integrateError;
    const QString name = integrateAppImage(target, &integrateError);
    if (name.isEmpty()) {
        setError(error, integrateError.isEmpty() ? QObject::tr("Failed to integrate AppImage.") : integrateError);
        return false;
    }

    if (appName)
        *appName = name;
    if (destPath)
        *destPath = target;
    return true;
}

namespace {

QString readRawDesktopValue(const QString &filePath, const QString &key)
{
    // QSettings interprets INI quotes/escapes, but Desktop Entry Exec values use
    // their own quoting rules. Read the raw line so splitDesktopExec() can parse
    // it correctly.
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    QTextStream in(&file);
    bool inDesktopEntry = false;
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            inDesktopEntry = line.compare(QStringLiteral("[Desktop Entry]"), Qt::CaseInsensitive) == 0;
            continue;
        }
        if (!inDesktopEntry)
            continue;
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq > 0 && line.left(eq).trimmed().compare(key, Qt::CaseInsensitive) == 0)
            return line.mid(eq + 1).trimmed();
    }
    return QString();
}

QStringList splitDesktopExec(const QString &exec)
{
    QStringList args;
    QString current;
    bool inQuote = false;
    bool escaped = false;

    for (int i = 0; i < exec.size(); ++i) {
        const QChar ch = exec.at(i);
        if (escaped) {
            current += ch;
            escaped = false;
            continue;
        }
        if (ch == QLatin1Char('\\')) {
            escaped = true;
            continue;
        }
        if (ch == QLatin1Char('"')) {
            inQuote = !inQuote;
            continue;
        }
        if (!inQuote && ch.isSpace()) {
            if (!current.isEmpty()) {
                args.append(current);
                current.clear();
            }
            continue;
        }
        current += ch;
    }
    if (escaped)
        current += QLatin1Char('\\');
    if (!current.isEmpty())
        args.append(current);
    return args;
}

QString cleanDesktopArg(const QString &arg, const QString &appName)
{
    static const QString fieldCodes = QStringLiteral("fFuUdDnNickvm");
    QString out;
    for (int i = 0; i < arg.size(); ++i) {
        if (arg.at(i) == QLatin1Char('%') && i + 1 < arg.size()) {
            const QChar next = arg.at(i + 1);
            if (next == QLatin1Char('%')) {
                out += QLatin1Char('%');
                ++i;
                continue;
            }
            if (fieldCodes.contains(next)) {
                if (next == QLatin1Char('c'))
                    out += appName;
                ++i;
                continue;
            }
        }
        out += arg.at(i);
    }
    return out;
}

QString resolveExecutable(const QString &program, const QString &desktopDir)
{
    if (program.isEmpty())
        return QString();
    const QFileInfo info(program);
    if (info.isAbsolute())
        return info.isExecutable() ? program : QString();
    if (program.contains(QLatin1Char('/'))) {
        const QString candidate = QDir(desktopDir).filePath(program);
        return QFileInfo(candidate).isExecutable() ? candidate : QString();
    }
    return QStandardPaths::findExecutable(program);
}

bool wrapInTerminal(QString *program, QStringList *args)
{
    static const char *const terminals[] = {
        "x-terminal-emulator", "konsole", "gnome-terminal",
        "xfce4-terminal", "kitty", "alacritty", "xterm"
    };
    for (const char *name : terminals) {
        const QString found = QStandardPaths::findExecutable(QString::fromLatin1(name));
        if (found.isEmpty())
            continue;
        QStringList terminalArgs;
        const QString command = *program;
        const QStringList commandArgs = *args;
        if (qstrcmp(name, "gnome-terminal") == 0)
            terminalArgs << QStringLiteral("--");
        else if (qstrcmp(name, "xfce4-terminal") == 0)
            terminalArgs << QStringLiteral("-x");
        else if (qstrcmp(name, "kitty") != 0)
            terminalArgs << QStringLiteral("-e");
        terminalArgs << command << commandArgs;
        *program = found;
        *args = terminalArgs;
        return true;
    }
    return false;
}

void setLaunchError(QString *error, const QString &message)
{
    if (error)
        *error = message;
}

} // namespace

QString appImageExecutableForDesktop(const QString &desktopFilePath)
{
    // Entri terintegrasi Hive menulis Exec persis berupa path absolut AppImage
    // di ~/Applications; hanya bentuk itu yang dianggap milik integrasi.
    const QString exec = readRawDesktopValue(desktopFilePath, QStringLiteral("Exec"));
    const QStringList args = splitDesktopExec(exec);
    if (args.isEmpty())
        return QString();
    const QString candidate = args.first();
    if (!QFileInfo::exists(candidate) || !isAppImageFile(QUrl::fromLocalFile(candidate)))
        return QString();
    if (!isInApplicationsFolder(QUrl::fromLocalFile(candidate)))
        return QString();
    return candidate;
}

// Path absolut executable dari Exec .desktop ini, tanpa syarat apa pun.
// Untuk uninstall dari folder: entri "integrasi" MuseScore dkk. bisa
// menunjuk AppImage di ~/Applications meski AppImage-nya sudah terhapus.
static QString desktopExecTarget(const QString &desktopFilePath)
{
    const QString exec = readRawDesktopValue(desktopFilePath, QStringLiteral("Exec"));
    const QStringList args = splitDesktopExec(exec);
    return args.isEmpty() ? QString() : args.first();
}

bool removeIntegratedDesktopEntry(const QString &appImagePath)
{
    // Cari entri integrasi Hive yang Exec-nya menunjuk AppImage ini, hapus.
    // Nama file mengikuti pola integrateAppImage(): appimage_<sanitized>.desktop.
    const QString appsDir = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    if (appsDir.isEmpty())
        return false;

    const QString targetClean = QDir::cleanPath(appImagePath);
    bool removed = false;
    QDirIterator it(appsDir, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::NoIteratorFlags);
    while (it.hasNext()) {
        const QString desktopPath = it.next();
        if (!QFileInfo(desktopPath).isWritable())
            continue;
        const QString execTarget = desktopExecTarget(desktopPath);
        if (!execTarget.isEmpty()
            && QDir::cleanPath(execTarget) == targetClean
            && QFile::remove(desktopPath))
            removed = true;
    }
    return removed;
}

void cleanupIntegratedAppImage(const QString &appImagePath)
{
    // Hanya AppImage di ~/Applications yang punya entri integrasi Hive.
    // Path lain (mis. /tmp, folder lain) tidak disentuh sama sekali.
    if (!isInApplicationsFolder(QUrl::fromLocalFile(appImagePath)))
        return;

    // 1) Entri .desktop yang Exec-nya menunjuk AppImage ini.
    const bool removedEntry = removeIntegratedDesktopEntry(appImagePath);

    // Ikon hanya dibersihkan bila file ini memang AppImage (suffix/isi ELF)
    // atau entri integrasinya tadi terhapus. File biasa di ~/Applications
    // dengan stem yang sama tidak boleh ikut menghapus ikon AppImage lain.
    const bool looksLikeAppImage = QFileInfo(appImagePath).suffix().compare(QStringLiteral("appimage"), Qt::CaseInsensitive) == 0
        || (QFileInfo::exists(appImagePath) && isAppImageFile(QUrl::fromLocalFile(appImagePath)));
    if (!removedEntry && !looksLikeAppImage)
        return;

    // 2) Ikon integrasi (appimage_<sanitized>.png). Sesuai namanya hanya
    //    file yang dibuat integrasi Hive yang dihapus.
    const QString iconsDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/icons/hicolor/128x128/apps");
    const QString stem = QFileInfo(appImagePath).completeBaseName();
    const QString iconName = QStringLiteral("appimage_%1.png").arg(sanitizeAppId(stem));
    if (!iconsDir.isEmpty())
        QFile::remove(QDir(iconsDir).filePath(iconName));

    // Refresh cache menu aplikasi bila ada entri yang terhapus.
    if (removedEntry)
        QProcess::startDetached(QStringLiteral("update-desktop-database"),
                                {QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation)});
}

// true bila ada item Trash yang path aslinya sama dengan appImagePath
// (file-nya baru dipindah ke Trash, masih bisa di-Restore -> entri aman).
static bool appImagePendingRestore(const QString &appImagePath)
{
    const QString infoDir = Fs::trashInfoDirectory();
    const QString target = QDir::cleanPath(appImagePath);
    QDirIterator it(infoDir, {QStringLiteral("*.trashinfo")}, QDir::Files, QDirIterator::NoIteratorFlags);
    while (it.hasNext()) {
        QFile infoFile(it.next());
        if (!infoFile.open(QIODevice::ReadOnly))
            continue;
        for (const QByteArray &line : infoFile.readAll().split('\n')) {
            if (!line.startsWith("Path="))
                continue;
            const QString original = QUrl::fromPercentEncoding(line.mid(5).trimmed());
            if (!original.isEmpty() && QDir::cleanPath(original) == target)
                return true;
        }
    }
    return false;
}

int cleanupOrphanedAppImageIntegrations()
{
    int cleaned = 0;
    const QString appsDir = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    if (appsDir.isEmpty())
        return 0;

    // 1) Entri integrasi Hive yatim: Exec menunjuk AppImage ~/Applications
    //    yang sudah tidak ada dan tidak menunggu Restore di Trash.
    //    Hanya entri bermarker Hive atau pola nama appimage_*.desktop
    //    (entri lama sebelum marker ditambahkan) yang disentuh.
    int removedEntries = 0;
    QDirIterator it(appsDir, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::NoIteratorFlags);
    while (it.hasNext()) {
        const QString desktopPath = it.next();
        const bool hiveMarked = readRawDesktopValue(desktopPath, QStringLiteral("X-AppImage-IntegratedBy"))
                                .compare(QStringLiteral("Hive"), Qt::CaseInsensitive) == 0;
        const bool hiveName = QFileInfo(desktopPath).fileName().startsWith(QStringLiteral("appimage_"), Qt::CaseInsensitive);
        if (!hiveMarked && !hiveName)
            continue;
        const QString execTarget = desktopExecTarget(desktopPath);
        if (execTarget.isEmpty())
            continue;
        const QUrl targetUrl = QUrl::fromLocalFile(execTarget);
        if (!isInApplicationsFolder(targetUrl))
            continue;
        if (QFileInfo::exists(execTarget))
            continue;
        if (appImagePendingRestore(execTarget))
            continue;
        if (!QFileInfo(desktopPath).isWritable())
            continue;
        if (QFile::remove(desktopPath)) {
            ++removedEntries;
            ++cleaned;
        }
    }

    // 2) Ikon integrasi appimage_<id>.png yatim: tidak diawali entri .desktop
    //    manapun (Icon= appimage_<id> atau file appimage_<id>.desktop) dan
    //    tidak ada AppImage se-id di ~/Applications / menunggu di Trash.
    const QString iconsDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/icons/hicolor/128x128/apps");
    if (!iconsDir.isEmpty() && QDir(iconsDir).exists()) {
        // Stem AppImage yang masih hidup di ~/Applications (ter-sanitize).
        QSet<QString> liveIds;
        const QString homeApps = QDir::homePath() + QStringLiteral("/Applications");
        QDirIterator ait(homeApps, QDir::Files, QDirIterator::NoIteratorFlags);
        while (ait.hasNext()) {
            liveIds.insert(sanitizeAppId(QFileInfo(ait.next()).completeBaseName()));
        }
        // Icon= yang masih direferensikan entri mana pun di folder aplikasi.
        QSet<QString> referencedIcons;
        QDirIterator dit(appsDir, {QStringLiteral("*.desktop")}, QDir::Files, QDirIterator::NoIteratorFlags);
        while (dit.hasNext()) {
            const QString iconVal = readRawDesktopValue(dit.next(), QStringLiteral("Icon"));
            if (!iconVal.isEmpty())
                referencedIcons.insert(QFileInfo(iconVal).completeBaseName());
        }
        QDirIterator iit(iconsDir, {QStringLiteral("appimage_*.png")}, QDir::Files, QDirIterator::NoIteratorFlags);
        while (iit.hasNext()) {
            const QString iconPath = iit.next();
            const QString stem = QFileInfo(iconPath).completeBaseName();
            const QString id = (stem.startsWith(QStringLiteral("appimage_"), Qt::CaseInsensitive))
                ? stem.mid(QStringLiteral("appimage_").size()) : stem;
            if (referencedIcons.contains(stem))
                continue;
            if (liveIds.contains(id))
                continue;
            // Id bisa cocok dengan target entri yang baru saja terhapus (atau
            // AppImage di Trash) -> jangan hapus ikonnya.
            bool pending = false;
            if (QDir(homeApps).exists()) {
                QDirIterator pit(homeApps, QDir::Files, QDirIterator::NoIteratorFlags);
                while (pit.hasNext()) {
                    const QString cand = pit.next();
                    if (sanitizeAppId(QFileInfo(cand).completeBaseName()) == id
                        && !appImagePendingRestore(cand)) {
                        pending = true; break;
                    }
                }
            }
            if (pending)
                continue;
            if (!QFileInfo(iconPath).isWritable())
                continue;
            if (QFile::remove(iconPath))
                ++cleaned;
        }
    }

    if (removedEntries > 0)
        QProcess::startDetached(QStringLiteral("update-desktop-database"), {appsDir});
    return cleaned;
}

bool launchDesktopFile(const QString &desktopFilePath, QString *error)
{
    const QString exec = readRawDesktopValue(desktopFilePath, QStringLiteral("Exec"));
    const QString tryExec = readRawDesktopValue(desktopFilePath, QStringLiteral("TryExec"));
    const QString workingDir = readRawDesktopValue(desktopFilePath, QStringLiteral("Path"));
    QSettings settings(desktopFilePath, QSettings::IniFormat);
    settings.beginGroup(QStringLiteral("Desktop Entry"));
    const bool terminal = settings.value(QStringLiteral("Terminal"), false).toBool();
    const bool dbusActivatable = settings.value(QStringLiteral("DBusActivatable"), false).toBool();
    const QString appName = settings.value(QStringLiteral("Name"),
                                           QFileInfo(desktopFilePath).completeBaseName()).toString();
    settings.endGroup();

    const QFileInfo fileInfo(desktopFilePath);
    if (!tryExec.isEmpty() && resolveExecutable(tryExec, fileInfo.absolutePath()).isEmpty()) {
        setLaunchError(error, QObject::tr("Application is not installed."));
        return false;
    }

    if (exec.isEmpty()) {
        if (dbusActivatable && QProcess::startDetached(QStringLiteral("gio"),
                                                      {QStringLiteral("launch"),
                                                       fileInfo.fileName()})) {
            return true;
        }
        setLaunchError(error, QObject::tr("This application has no launch command."));
        return false;
    }

    QStringList args = splitDesktopExec(exec);
    for (QString &arg : args)
        arg = cleanDesktopArg(arg, appName);
    args.removeAll(QString());
    if (args.isEmpty()) {
        setLaunchError(error, QObject::tr("This application has an invalid launch command."));
        return false;
    }

    QString program = resolveExecutable(args.takeFirst(), fileInfo.absolutePath());
    if (program.isEmpty()) {
        setLaunchError(error, QObject::tr("Could not find the application executable."));
        return false;
    }

    QString dir = workingDir;
    if (dir.isEmpty() || !QDir(dir).exists())
        dir = QDir::currentPath();

    if (terminal)
        wrapInTerminal(&program, &args);

    if (!QProcess::startDetached(program, args, dir)) {
        setLaunchError(error, QObject::tr("Failed to launch the application."));
        return false;
    }
    return true;
}

QString defaultApplicationForMime(const QString &mimeType)
{
    if (mimeType.isEmpty())
        return QString();

    QProcess process;
    process.start(QStringLiteral("xdg-mime"), {QStringLiteral("query"), QStringLiteral("default"), mimeType});
    if (!process.waitForFinished(3000))
        return QString();

    const QString output = QString::fromUtf8(process.readAllStandardOutput()).trimmed();
    if (output.isEmpty())
        return QString();

    // xdg-mime returns the .desktop file name (e.g., "bnote.desktop")
    // We need to extract the executable name from the .desktop file.
    const QString desktopFile = QStringLiteral("/usr/share/applications/") + output;
    if (!QFileInfo::exists(desktopFile))
        return QString();

    QFile file(desktopFile);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();

    QTextStream in(&file);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.startsWith(QStringLiteral("Exec="))) {
            QString exec = line.mid(5).trimmed();
            // Remove field codes like %F, %U, %f, %u
            exec.remove(QRegularExpression(QStringLiteral("%[fFuU]")));
            // Take the first word as the executable
            const QStringList parts = exec.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
            if (!parts.isEmpty())
                return parts.first();
        }
    }
    return QString();
}

void openFile(const QUrl &url)
{
    QUrl target = url;
    if (isTrashUrl(url)) {
        const QString local = trashedLocalPath(url);
        if (!local.isEmpty())
            target = QUrl::fromLocalFile(local);
    }

    if (isAppImageFile(target)) {
        if (isInApplicationsFolder(target)) {
            QString err;
            if (!runAppImage(target.toLocalFile(), &err) && !err.isEmpty())
                qWarning("Hive: %s", qPrintable(err));
            return;
        }
        // Outside ~/Applications: installer flow is handled by UI; fall back to run.
        QString err;
        if (!runAppImage(target.toLocalFile(), &err))
            QDesktopServices::openUrl(target);
        return;
    }

    if (target.isLocalFile() &&
        target.toLocalFile().endsWith(QStringLiteral(".desktop"), Qt::CaseInsensitive)) {
        QString err;
        if (!launchDesktopFile(target.toLocalFile(), &err) && !err.isEmpty())
            qWarning("Hive: %s", qPrintable(err));
        return;
    }

    // For local files, try to launch default application directly to avoid
    // AppArmor issues with kde-open5 / KIO slaves.
    if (target.isLocalFile()) {
        const QString localPath = target.toLocalFile();
        if (QFileInfo::exists(localPath)) {
            QMimeDatabase db;
            const QMimeType mime = db.mimeTypeForFile(localPath, QMimeDatabase::MatchExtension);
            if (mime.isValid()) {
                QString program = defaultApplicationForMime(mime.name());
                if (!program.isEmpty()) {
                    QString err;
                    if (openFileWith(localPath, program, &err))
                        return;
                    qWarning("Hive: failed to open %s with %s: %s",
                             qPrintable(localPath), qPrintable(program), qPrintable(err));
                }
            }
        }
    }

    QDesktopServices::openUrl(target);
}


static QString uniqueTargetPath(const QDir &dir, const QFileInfo &srcInfo, bool forceCopyName)
{
    const QString base = srcInfo.completeBaseName().isEmpty() ? srcInfo.fileName() : srcInfo.completeBaseName();
    const QString ext = srcInfo.suffix().isEmpty() ? QString() : QStringLiteral(".") + srcInfo.suffix();
    QString target = dir.filePath(srcInfo.fileName());
    if (!forceCopyName && !QFileInfo::exists(target))
        return target;
    // Prefer "name (copy).ext", then "name (copy 2).ext", fallback to numeric.
    const QString copyBase = base + QStringLiteral(" (copy)");
    QString cand = dir.filePath(copyBase + ext);
    if (!QFileInfo::exists(cand)) return cand;
    for (int i = 2; i < 10000; ++i) {
        cand = dir.filePath(QStringLiteral("%1 (copy %2)%3").arg(base).arg(i).arg(ext));
        if (!QFileInfo::exists(cand)) return cand;
    }
    for (int i = 1; i < 10000; ++i) {
        cand = dir.filePath(QStringLiteral("%1 (%2)%3").arg(base).arg(i).arg(ext));
        if (!QFileInfo::exists(cand)) return cand;
    }
    return target;
}

qint64 totalSizeOfPath(const QString &path)
{
    const QFileInfo info(path);
    if (!info.exists()) return 0;
    if (info.isDir() && !info.isSymLink()) {
        qint64 total = 0;
        const QFileInfoList entries = QDir(info.absoluteFilePath()).entryInfoList(
            QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden | QDir::System);
        for (const QFileInfo &e : entries) total += totalSizeOfPath(e.absoluteFilePath());
        return total;
    }
    return info.size();
}

static bool copyFileWithProgress(const QString &src, const QString &dst,
                                 const CopyProgressCallback &progress, QString *error)
{
    QFile in(src);
    if (!in.open(QIODevice::ReadOnly)) {
        setError(error, QObject::tr("Failed to open '%1': %2").arg(src, in.errorString()));
        return false;
    }
    QFile out(dst);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        setError(error, QObject::tr("Failed to create '%1': %2").arg(dst, out.errorString()));
        return false;
    }
    const qint64 total = in.size();
    qint64 done = 0;
    if (progress && !progress(0, total)) {
        out.close();
        QFile::remove(dst);
        setError(error, QObject::tr("Copy cancelled."));
        return false;
    }
    QByteArray buffer(256 * 1024, Qt::Uninitialized);
    while (true) {
        const qint64 n = in.read(buffer.data(), buffer.size());
        if (n == 0) break;
        if (n < 0 || out.write(buffer.constData(), n) != n) {
            out.close();
            QFile::remove(dst);
            setError(error, QObject::tr("Failed to copy '%1': %2").arg(src, out.errorString()));
            return false;
        }
        done += n;
        if (progress && !progress(done, total)) {
            out.close();
            QFile::remove(dst);
            setError(error, QObject::tr("Copy cancelled."));
            return false;
        }
    }
    out.close();
    QFile::setPermissions(dst, QFile::permissions(src));
    return true;
}

bool copyFileOrDir(const QString &src, const QString &dstDir, QString *error,
                   const CopyProgressCallback &progress, ExistingPolicy existing)
{
    const QFileInfo srcInfo(src);
    if (!srcInfo.exists()) { setError(error, QObject::tr("Source does not exist: %1").arg(src)); return false; }
    QDir dir(dstDir);
    if (!dir.exists()) { setError(error, QObject::tr("Destination does not exist: %1").arg(dstDir)); return false; }
    const QString cleanSrc = QDir::cleanPath(srcInfo.absoluteFilePath());
    QString target = dir.filePath(srcInfo.fileName());
    if (cleanSrc == QDir::cleanPath(target)) {
        // Dropping a file onto the folder it already lives in is a no-op.
        if (existing == ExistingPolicy::Replace) return true;
        target = uniqueTargetPath(dir, srcInfo, true);
    } else if (QFileInfo::exists(target)) {
        if (existing == ExistingPolicy::Replace) {
            if (!removeExistingTarget(target, error)) return false;
        } else {
            target = uniqueTargetPath(dir, srcInfo, false);
        }
    }
    if (srcInfo.isDir()) {
        const QString cleanTarget = QDir::cleanPath(QFileInfo(target).absoluteFilePath());
        if (cleanTarget == cleanSrc || cleanTarget.startsWith(cleanSrc + QLatin1Char('/'))) {
            setError(error, QObject::tr("Cannot copy a folder into itself."));
            return false;
        }
        if (!QDir().mkpath(target)) { setError(error, QObject::tr("Failed to create directory: %1").arg(target)); return false; }
        const qint64 total = totalSizeOfPath(srcInfo.absoluteFilePath());
        qint64 done = 0;
        if (progress && !progress(0, total)) {
            QDir(target).removeRecursively();
            setError(error, QObject::tr("Copy cancelled."));
            return false;
        }
        const QFileInfoList entries = QDir(srcInfo.absoluteFilePath()).entryInfoList(
            QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden | QDir::System);
        for (const QFileInfo &e : entries) {
            QString err;
            qint64 childTotal = 0;
            const bool ok = copyFileOrDir(e.absoluteFilePath(), target, &err,
                [&](qint64 d, qint64 t) {
                    childTotal = t;
                    return progress ? progress(done + d, total) : true;
                }, existing);
            if (!ok) { setError(error, err); return false; }
            done += childTotal;
        }
        if (progress) progress(total, total);
        return true;
    }
    if (!copyFileWithProgress(srcInfo.absoluteFilePath(), target, progress, error))
        return false;
    return true;
}

bool moveFileOrDir(const QString &src, const QString &dstDir, QString *error,
                   const CopyProgressCallback &progress, ExistingPolicy existing)
{
    const QFileInfo srcInfo(src);
    if (!srcInfo.exists()) { setError(error, QObject::tr("Source does not exist: %1").arg(src)); return false; }
    QDir dir(dstDir);
    if (!dir.exists()) { setError(error, QObject::tr("Destination does not exist: %1").arg(dstDir)); return false; }
    const QString cleanSrc = QDir::cleanPath(srcInfo.absoluteFilePath());
    QString target = dir.filePath(srcInfo.fileName());
    if (cleanSrc == QDir::cleanPath(target)) return true;
    if (srcInfo.isDir()) {
        const QString cleanTarget = QDir::cleanPath(QFileInfo(target).absoluteFilePath());
        if (cleanTarget == cleanSrc || cleanTarget.startsWith(cleanSrc + QLatin1Char('/'))) {
            setError(error, QObject::tr("Cannot move a folder into itself."));
            return false;
        }
    }
    if (QFileInfo::exists(target)) {
        if (existing == ExistingPolicy::Replace) {
            if (!removeExistingTarget(target, error)) return false;
        } else {
            target = uniqueTargetPath(dir, srcInfo, false);
        }
    }
    if (QFile::rename(srcInfo.absoluteFilePath(), target)) {
        if (progress) progress(totalSizeOfPath(target), totalSizeOfPath(target));
        return true;
    }
    // Cross-device or other failure: copy with progress, then remove the source.
    QString err;
    if (!copyFileOrDir(srcInfo.absoluteFilePath(), dstDir, &err, progress, existing)) {
        setError(error, err);
        return false;
    }
    bool removed = srcInfo.isDir()
        ? QDir(srcInfo.absoluteFilePath()).removeRecursively()
        : QFile::remove(srcInfo.absoluteFilePath());
    if (!removed) { setError(error, QObject::tr("Failed to remove source: %1").arg(src)); return false; }
    return true;
}

bool linkFileOrDir(const QString &src, const QString &dstDir, QString *error)
{
    const QFileInfo srcInfo(src);
    if (!srcInfo.exists()) { setError(error, QObject::tr("Source does not exist: %1").arg(src)); return false; }
    QDir dir(dstDir);
    if (!dir.exists()) { setError(error, QObject::tr("Destination does not exist: %1").arg(dstDir)); return false; }
    QString target = dir.filePath(srcInfo.fileName());
    if (QFileInfo::exists(target)) {
        const QString base = srcInfo.completeBaseName().isEmpty() ? srcInfo.fileName() : srcInfo.completeBaseName();
        const QString ext = srcInfo.suffix().isEmpty() ? QString() : QStringLiteral(".") + srcInfo.suffix();
        for (int i = 1; i < 10000; ++i) {
            const QString cand = dir.filePath(QStringLiteral("%1 (%2)%3").arg(base).arg(i).arg(ext));
            if (!QFileInfo::exists(cand)) { target = cand; break; }
        }
    }
    if (!QFile::link(srcInfo.absoluteFilePath(), target)) {
        setError(error, QObject::tr("Failed to create link for %1").arg(srcInfo.fileName()));
        return false;
    }
    return true;
}

bool copyUrlsToDir(const QList<QUrl> &urls, const QUrl &destDir, Qt::DropAction action,
                   QString *error, ExistingPolicy existing)
{
    // Dropping onto Trash means "move to Trash", not a normal copy into the
    // Trash folder (which would lack the required .trashinfo metadata).
    if (isTrashDirectory(destDir) || isTrashUrl(destDir)) {
        return moveToTrash(urls, error);
    }
    if (!destDir.isLocalFile()) { setError(error, QObject::tr("Destination is not a local folder.")); return false; }
    const QString dst = destDir.toLocalFile();
    for (const QUrl &url : urls) {
        const bool wasTrash = isTrashUrl(url);
        const QString src = wasTrash ? trashedLocalPath(url) : (url.isLocalFile() ? url.toLocalFile() : QString());
        if (src.isEmpty()) continue;
        QString err;
        bool ok = false;
        if (action == Qt::MoveAction) ok = moveFileOrDir(src, dst, &err, {}, existing);
        else if (action == Qt::LinkAction) ok = linkFileOrDir(src, dst, &err);
        else ok = copyFileOrDir(src, dst, &err, {}, existing);
        if (!ok) { setError(error, err); return false; }
        if (action == Qt::MoveAction && wasTrash) {
            removeTrashInfoFor(src);
        }
    }
    return true;
}

namespace {

QString trashRoot()
{
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QString root = base.isEmpty() ? (QDir::homePath() + QStringLiteral("/.local/share")) : base;
    return root + QStringLiteral("/Trash");
}

QString trashInfoPathFor(const QString &trashedFilePath)
{
    return QDir(Fs::trashInfoDirectory()).filePath(
        QFileInfo(trashedFilePath).fileName() + QStringLiteral(".trashinfo"));
}

QString topLevelTrashPathFor(const QString &trashedFilePath)
{
    const QString root = QDir::cleanPath(Fs::trashFilesDirectory());
    const QString prefix = root + QLatin1Char('/');
    QString candidate = QDir::cleanPath(trashedFilePath);
    while (candidate.startsWith(prefix)) {
        if (QFile::exists(trashInfoPathFor(candidate)))
            return candidate;
        candidate = QDir::cleanPath(QFileInfo(candidate).absolutePath());
    }
    return QString();
}

void appendError(QString *error, const QString &message)
{
    if (!error) return;
    if (!error->isEmpty()) error->append(QLatin1Char('\n'));
    error->append(message);
}

// Hapus path secara rekursif sebagai admin (pkexec rm -rf) — dipakai bila
// penghapusan biasa gagal karena sebagian isi milik root / tidak writable
// (mis. sisa mount recovery milik root di Trash). Meminta otentikasi; bila
// pengguna membatalkan dialog pkexec, mengembalikan false.
bool removePathWithAdmin(const QString &path)
{
    if (path.isEmpty() || !QFileInfo::exists(path))
        return true;
    QProcess proc;
    proc.start(QStringLiteral("pkexec"),
               {QStringLiteral("rm"), QStringLiteral("-rf"), QStringLiteral("--"), path});
    if (!proc.waitForStarted(5000))
        return false;
    proc.waitForFinished(-1);
    return proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0
        && !QFileInfo::exists(path);
}

// Hapus file/folder biasa; bila gagal karena izin, coba sekali lagi sebagai
// admin. Mengembalikan true hanya bila path akhirnya benar-benar hilang.
bool removeEntryOrAdmin(const QString &path)
{
    const QFileInfo fi(path);
    if (!fi.exists())
        return true;
    const bool ok = fi.isSymLink() || !fi.isDir()
        ? QFile::remove(path)
        : QDir(path).removeRecursively();
    if (ok && !QFileInfo::exists(path))
        return true;
    return removePathWithAdmin(path);
}

} // namespace

QString trashFilesDirectory()
{
    return trashRoot() + QStringLiteral("/files");
}

QString trashInfoDirectory()
{
    return trashRoot() + QStringLiteral("/info");
}

void ensureTrashDirectories()
{
    QDir().mkpath(trashFilesDirectory());
    QDir().mkpath(trashInfoDirectory());
}

bool isTrashUrl(const QUrl &url)
{
    return url.scheme() == QLatin1String("trash");
}

QString trashedLocalPath(const QUrl &url)
{
    const QString root = QDir::cleanPath(trashFilesDirectory());

    if (isTrashUrl(url)) {
        const QString relative = url.path();
        if (relative.isEmpty() || relative == QLatin1String("/"))
            return root;
        const QString candidate = QDir::cleanPath(QDir(root).absoluteFilePath(relative.mid(1)));
        if (candidate == root || candidate.startsWith(root + QLatin1Char('/')))
            return candidate;
        return QString();
    }

    if (url.isLocalFile()) {
        const QString candidate = QDir::cleanPath(url.toLocalFile());
        if (candidate == root || candidate.startsWith(root + QLatin1Char('/')))
            return candidate;
    }

    return QString();
}

bool isTrashDirectory(const QUrl &url)
{
    const QString path = trashedLocalPath(url);
    return !path.isEmpty() && path == QDir::cleanPath(trashFilesDirectory());
}

bool isInTrash(const QUrl &url)
{
    return !trashedLocalPath(url).isEmpty();
}

QUrl trashRootUrl()
{
    return Fs::normalize(QUrl(QStringLiteral("trash:/")));
}

QUrl trashUrlForLocalPath(const QString &localPath)
{
    const QString root = QDir::cleanPath(trashFilesDirectory());
    QString relative;
    const QString cleaned = QDir::cleanPath(localPath);
    if (cleaned == root)
        relative = QString();
    else if (cleaned.startsWith(root + QLatin1Char('/')))
        relative = cleaned.mid(root.size() + 1);
    else
        relative = QFileInfo(cleaned).fileName();

    QUrl url(QStringLiteral("trash:/"));
    url.setPath(relative.isEmpty() ? QStringLiteral("/") : (QLatin1Char('/') + relative));
    return Fs::normalize(url);
}

QString localPathForUrl(const QUrl &url)
{
    if (url.isLocalFile())
        return QDir::cleanPath(url.toLocalFile());
    if (isTrashUrl(url))
        return trashedLocalPath(url);
    return QString();
}

QList<QUrl> localUrlsFor(const QList<QUrl> &urls)
{
    QList<QUrl> out;
    out.reserve(urls.size());
    for (const QUrl &url : urls) {
        const QString local = localPathForUrl(url);
        if (!local.isEmpty())
            out.append(QUrl::fromLocalFile(local));
        else
            out.append(url);
    }
    return out;
}

QString trashOriginalPath(const QString &trashedFilePath)
{
    const QString topLevel = topLevelTrashPathFor(trashedFilePath);
    if (topLevel.isEmpty())
        return QString();

    QFile infoFile(trashInfoPathFor(topLevel));
    if (!infoFile.open(QIODevice::ReadOnly))
        return QString();
    const QByteArray data = infoFile.readAll();
    for (const QByteArray &line : data.split('\n')) {
        if (!line.startsWith("Path="))
            continue;
        const QString path = QUrl::fromPercentEncoding(line.mid(5).trimmed());
        if (!path.isEmpty())
            return path;
    }
    return QString();
}

void removeTrashInfoFor(const QString &trashedFilePath)
{
    // topLevelTrashPathFor/trashInfoPathFor are in anon namespace below; resolve
    // here by walking up until a .trashinfo exists.
    const QString root = QDir::cleanPath(trashFilesDirectory());
    const QString prefix = root + QLatin1Char('/');
    QString candidate = QDir::cleanPath(trashedFilePath);
    while (candidate.startsWith(prefix)) {
        const QString infoPath = QDir(trashInfoDirectory()).filePath(
            QFileInfo(candidate).fileName() + QStringLiteral(".trashinfo"));
        if (QFile::exists(infoPath)) {
            QFile::remove(infoPath);
            return;
        }
        candidate = QDir::cleanPath(QFileInfo(candidate).absolutePath());
    }
}

bool isTrashEmpty()
{
    ensureTrashDirectories();
    const QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;
    return QDir(trashFilesDirectory()).entryInfoList(filters).isEmpty()
        && QDir(trashInfoDirectory()).entryInfoList(filters).isEmpty();
}

bool emptyTrash(QString *error)
{
    ensureTrashDirectories();
    const QDir::Filters filters = QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System;

    QDir filesDir(trashFilesDirectory());
    for (const QFileInfo &info : filesDir.entryInfoList(filters)) {
        // AppImage ~/Applications yang dikosongkan dari Trash: bersihkan
        // entri integrasi + ikonnya agar tidak ada aplikasi hantu di menu.
        const QString original = trashOriginalPath(info.absoluteFilePath());
        if (!original.isEmpty() && isInApplicationsFolder(QUrl::fromLocalFile(original)))
            cleanupIntegratedAppImage(original);
        // Isi milik root/tidak writable (mis. recovery-suite): beralih ke
        // pkexec rm -rf agar Empty Trash tetap berhasil.
        if (!removeEntryOrAdmin(info.absoluteFilePath()))
            appendError(error, QObject::tr("Failed to delete '%1' from Trash.").arg(info.fileName()));
    }

    QDir infoDir(trashInfoDirectory());
    for (const QFileInfo &info : infoDir.entryInfoList(filters)) {
        if (info.isFile() && !QFile::remove(info.absoluteFilePath()))
            appendError(error, QObject::tr("Failed to delete Trash info '%1'.").arg(info.fileName()));
    }

    return error == nullptr || error->isEmpty();
}

bool restoreFromTrash(const QList<QUrl> &urls, QString *error)
{
    QSet<QString> restoredTopLevels;

    for (const QUrl &url : urls) {
        const QString local = trashedLocalPath(url);
        if (local.isEmpty())
            continue;

        const QString topLevel = topLevelTrashPathFor(local);
        if (topLevel.isEmpty() || !QFileInfo::exists(topLevel)) {
            appendError(error, QObject::tr("No original location found for '%1'.").arg(QFileInfo(local).fileName()));
            return false;
        }
        if (restoredTopLevels.contains(topLevel))
            continue;
        restoredTopLevels.insert(topLevel);

        const QString original = trashOriginalPath(topLevel);
        if (original.isEmpty()) {
            appendError(error, QObject::tr("No original location found for '%1'.").arg(QFileInfo(topLevel).fileName()));
            return false;
        }

        const QFileInfo originalInfo(original);
        QDir().mkpath(originalInfo.absolutePath());
        QString dest = originalInfo.absoluteFilePath();
        if (QFileInfo::exists(dest)) {
            const QString base = originalInfo.completeBaseName().isEmpty()
                ? originalInfo.fileName() : originalInfo.completeBaseName();
            const QString suffix = originalInfo.suffix();
            for (int n = 1; QFileInfo::exists(dest); ++n) {
                const QString tag = n == 1 ? QStringLiteral(" (restored)")
                                           : QStringLiteral(" (restored %1)").arg(n);
                QString name = base + tag;
                if (!suffix.isEmpty())
                    name += QLatin1Char('.') + suffix;
                dest = QDir(originalInfo.absolutePath()).filePath(name);
            }
        }

        if (!QFile::rename(topLevel, dest)) {
            appendError(error, QObject::tr("Failed to restore '%1'.").arg(originalInfo.fileName()));
            return false;
        }
        QFile::remove(trashInfoPathFor(topLevel));
    }
    return true;
}

bool moveToTrash(const QList<QUrl> &urls, QString *error)
{
    for (const QUrl &url : urls) {
        if (!url.isLocalFile()) continue;
        QFileInfo fi(url.toLocalFile());
        if (!fi.exists()) continue;
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
        QString trashErr;
        if (!QFile::moveToTrash(url.toLocalFile(), &trashErr)) {
            setError(error, QObject::tr("Failed to move '%1' to Trash: %2").arg(fi.fileName(), trashErr));
            return false;
        }
#else
        Q_UNUSED(error);
        return false;
#endif
    }
    return true;
}

bool deletePermanently(const QList<QUrl> &urls, QString *error)
{
    const QString root = QDir::cleanPath(trashFilesDirectory());

    for (const QUrl &url : urls) {
        QString path;
        if (url.isLocalFile())
            path = QDir::cleanPath(url.toLocalFile());
        else if (isTrashUrl(url))
            path = trashedLocalPath(url);
        else
            continue;

        if (path.isEmpty() || path == root)
            continue;

        const bool wasTrashed = path.startsWith(root + QLatin1Char('/'));
        if (wasTrashed) {
            const QString topLevel = topLevelTrashPathFor(path);
            if (!topLevel.isEmpty())
                path = topLevel;
        }

        QFileInfo fi(path);
        if (!fi.exists()) continue;
        // AppImage ~/Applications yang dihapus permanen (langsung atau dari
        // Trash): entri integrasi .desktop + ikonnya ikut dibersihkan.
        // Untuk item Trash, path targetnya adalah path asli di .trashinfo.
        QString integrationTarget;
        if (wasTrashed) {
            const QString original = trashOriginalPath(path);
            if (!original.isEmpty() && isInApplicationsFolder(QUrl::fromLocalFile(original)))
                integrationTarget = original;
        } else if (isInApplicationsFolder(QUrl::fromLocalFile(path))) {
            integrationTarget = path;
        }
        bool ok = fi.isDir() ? QDir(fi.absoluteFilePath()).removeRecursively() : QFile::remove(fi.absoluteFilePath());
        if (!ok || QFileInfo::exists(fi.absoluteFilePath()))
            ok = removePathWithAdmin(fi.absoluteFilePath());
        if (!ok) {
            setError(error, QObject::tr("Failed to delete '%1'.").arg(fi.fileName()));
            return false;
        }
        if (!integrationTarget.isEmpty())
            cleanupIntegratedAppImage(integrationTarget);
        if (wasTrashed)
            QFile::remove(trashInfoPathFor(path));
    }
    return true;
}

bool renameEntry(const QUrl &url, const QString &newName, QString *error)
{
    if (!url.isLocalFile() || newName.trimmed().isEmpty()) { setError(error, QObject::tr("Invalid rename.")); return false; }
    QFileInfo fi(url.toLocalFile());
    if (!fi.exists()) { setError(error, QObject::tr("Item does not exist.")); return false; }
    const QString target = QDir(fi.absolutePath()).filePath(newName.trimmed());
    if (QFileInfo::exists(target)) { setError(error, QObject::tr("An item named '%1' already exists.").arg(newName.trimmed())); return false; }
    QDir d(fi.absolutePath());
    if (!d.rename(fi.fileName(), newName.trimmed())) {
        setError(error, QObject::tr("Failed to rename '%1'.").arg(fi.fileName()));
        return false;
    }
    return true;
}

bool createNewFolder(const QUrl &dir, QString *error, QString *createdName)
{
    if (!dir.isLocalFile()) { setError(error, QObject::tr("Destination is not local.")); return false; }
    QDir d(dir.toLocalFile());
    QString name = QObject::tr("New Folder");
    QString path = d.filePath(name);
    for (int i = 2; QFileInfo::exists(path) && i < 10000; ++i) {
        name = QObject::tr("New Folder (%1)").arg(i);
        path = d.filePath(name);
    }
    if (!d.mkdir(name)) { setError(error, QObject::tr("Failed to create folder.")); return false; }
    if (createdName)
        *createdName = name;
    return true;
}

// ---------------------------------------------------------------- BeeRAR

bool isArchiveFile(const QUrl &url)
{
    if (!url.isLocalFile())
        return false;
    static const QStringList suffixes = {
        QStringLiteral("zip"), QStringLiteral("7z"), QStringLiteral("rar"),
        QStringLiteral("tar"), QStringLiteral("gz"), QStringLiteral("tgz"),
        QStringLiteral("bz2"), QStringLiteral("tbz2"), QStringLiteral("xz"),
        QStringLiteral("txz"), QStringLiteral("zst"), QStringLiteral("iso"),
        QStringLiteral("cab"), QStringLiteral("lzh"), QStringLiteral("lha"),
        QStringLiteral("cpio"), QStringLiteral("xar"), QStringLiteral("ar")
    };
    const QFileInfo info(url.toLocalFile());
    return !info.isDir() && suffixes.contains(info.suffix().toLower());
}

QString beeRARExecutable()
{
    const QString found = QStandardPaths::findExecutable(QStringLiteral("BeeRAR"));
    if (!found.isEmpty())
        return found;
    const QStringList fallbacks = {QStringLiteral("/usr/bin/BeeRAR"),
                                   QStringLiteral("/usr/local/bin/BeeRAR")};
    for (const QString &candidate : fallbacks) {
        const QFileInfo info(candidate);
        if (info.exists() && info.isExecutable())
            return candidate;
    }
    return QString();
}

bool runBeeRAR(const QStringList &args, QString *error)
{
    const QString program = beeRARExecutable();
    if (program.isEmpty()) {
        if (error)
            *error = QObject::tr("BeeRAR is not installed.");
        return false;
    }
    if (!QProcess::startDetached(program, args)) {
        if (error)
            *error = QObject::tr("Failed to launch BeeRAR.");
        return false;
    }
    return true;
}

bool openTerminal(const QString &dir, QString *error)
{
    if (dir.isEmpty()) {
        if (error)
            *error = QObject::tr("No directory specified.");
        return false;
    }
    static const struct {
        const char *program;
        const char *dirArg;
    } candidates[] = {
        {"beeshell", "--workdir"},
        {"konsole", "--workdir"},
        {"gnome-terminal", "--working-directory"},
        {"xfce4-terminal", "--working-directory"},
        {"tilix", "--working-directory"},
        {"terminator", "--working-directory"},
        {"kitty", "--directory"},
        {"alacritty", nullptr},
        {"foot", nullptr},
        {"xterm", nullptr},
    };
    for (const auto &c : candidates) {
        const QString program = QString::fromLatin1(c.program);
        if (QStandardPaths::findExecutable(program).isEmpty())
            continue;
        QStringList args;
        if (c.dirArg)
            args << QString::fromLatin1(c.dirArg) << dir;
        if (QProcess::startDetached(program, args, dir))
            return true;
        // Fallback tanpa argumen (cwd diatur lewat workingDirectory).
        if (QProcess::startDetached(program, QStringList(), dir))
            return true;
    }
    if (error)
        *error = QObject::tr("No terminal emulator found.");
    return false;
}

QString defaultDesktopForPath(const QString &path)
{
    QMimeDatabase db;
    const QMimeType mime = db.mimeTypeForFile(path, QMimeDatabase::MatchContent);
    const QString mimeName = mime.name();
    if (mimeName.isEmpty() || mimeName == QLatin1String("application/octet-stream"))
        return QString();

    QProcess p;
    p.start(QStringLiteral("xdg-mime"), {QStringLiteral("query"), QStringLiteral("default"), mimeName});
    if (!p.waitForFinished(3000))
        return QString();
    const QString desktopId = QString::fromUtf8(p.readAll()).trimmed();
    if (desktopId.isEmpty())
        return QString();

    QStringList dirs = {
        QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation),
        QDir(QDir::homePath()).filePath(QStringLiteral(".local/share/applications")),
        QStringLiteral("/usr/local/share/applications"),
        QStringLiteral("/usr/share/applications"),
    };
    dirs.removeDuplicates();
    for (const QString &d : dirs) {
        if (d.isEmpty())
            continue;
        const QString candidate = QDir(d).filePath(desktopId);
        if (QFile::exists(candidate))
            return candidate;
    }
    // Jika desktop ID tidak ditemukan sebagai file langsung, kembalikan ID
    // agar gio launch masih bisa mencoba.
    return desktopId;
}

static QString resolveDesktopFile(const QString &desktopPathOrId)
{
    if (desktopPathOrId.isEmpty())
        return QString();
    if (QFileInfo(desktopPathOrId).isAbsolute() && QFile::exists(desktopPathOrId))
        return desktopPathOrId;
    const QString id = QFileInfo(desktopPathOrId).fileName();
    QStringList dirs = {
        QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation),
        QDir(QDir::homePath()).filePath(QStringLiteral(".local/share/applications")),
        QStringLiteral("/usr/local/share/applications"),
        QStringLiteral("/usr/share/applications"),
    };
    dirs.removeDuplicates();
    for (const QString &d : dirs) {
        if (d.isEmpty())
            continue;
        const QString candidate = QDir(d).filePath(id);
        if (QFile::exists(candidate))
            return candidate;
    }
    return QString();
}

QString appNameForDesktop(const QString &desktopPath)
{
    const QString resolved = resolveDesktopFile(desktopPath);
    QFile f(resolved.isEmpty() ? desktopPath : resolved);
    if (!f.open(QIODevice::ReadOnly))
        return QFileInfo(desktopPath).completeBaseName();
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.startsWith(QLatin1String("Name=")))
            return line.mid(5).trimmed();
    }
    return QFileInfo(desktopPath).completeBaseName();
}

bool openWithDesktop(const QString &desktopPath, const QString &filePath, QString *error)
{
    if (desktopPath.isEmpty() || filePath.isEmpty()) {
        if (error)
            *error = QObject::tr("No application specified.");
        return false;
    }
    const QString resolved = resolveDesktopFile(desktopPath);
    const QString target = resolved.isEmpty() ? desktopPath : resolved;

    // Coba gio launch dulu (mendukung path desktop file). Fallback ke
    // gtk-launch dengan desktop id.
    if (QProcess::startDetached(QStringLiteral("gio"),
                                {QStringLiteral("launch"), target, filePath}))
        return true;

    const QString desktopId = QFileInfo(target).fileName();
    if (!desktopId.isEmpty()
        && QProcess::startDetached(QStringLiteral("gtk-launch"), {desktopId, filePath}))
        return true;

    if (error)
        *error = QObject::tr("Failed to launch application for \"%1\".").arg(filePath);
    return false;
}

bool openFileWith(const QString &path, const QString &program, QString *error)
{
    if (path.isEmpty() || program.isEmpty()) {
        if (error)
            *error = QObject::tr("No program specified.");
        return false;
    }
    if (!QProcess::startDetached(program, {path})) {
        if (error)
            *error = QObject::tr("Failed to launch %1.").arg(program);
        return false;
    }
    return true;
}

} // namespace Fs
