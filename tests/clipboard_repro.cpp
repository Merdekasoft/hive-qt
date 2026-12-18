#include <QtTest/QtTest>
#include <QApplication>
#include <QClipboard>
#include <QMimeData>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QItemSelectionModel>
#include <QAbstractItemView>
#include <QAbstractButton>
#include <QListView>
#include <QImage>
#include <QIcon>
#include <QLabel>
#include <QPixmap>
#include <QColor>
#include <QTableView>
#include <QStandardPaths>

#include "mainwindow.h"
#include "appimageinstaller.h"
#include "hivedialog.h"
#include "directorymodel.h"
#include "iconview.h"
#include "listview.h"
#include "columnsview.h"
#include "galleryview.h"
#include "fileoperations.h"

class ClipboardRepro : public QObject {
    Q_OBJECT
private slots:
    void fsCopySameDirUnique();
    void fsCopyOtherDir();
    void fsCopyReplacePolicy();
    void fsCopyFolderRecursive();
    void fsCutPaste();
    void fsUnicodeSpaceNames();
    void clipboardFormatsKdeGnome();
    void fsByteProgress();
    void thumbnailsFromImages();
    void appImageShowsApplicationIcon();
    void installerDialogUsesHiveTitleBar();
    void trashEmptyAndRestore();
    void trashDirectoryModelListsItems();
    void desktopFileLauncher();
    void specialFolderIcons();
};

static void writeFile(const QString &p, const QByteArray &d="data") { QFile f(p); QVERIFY2(f.open(QIODevice::WriteOnly), qPrintable(p)); f.write(d); f.close(); }

static void writeTrashInfo(const QString &fileName, const QString &originalPath)
{
    const QString content = QStringLiteral("[Trash Info]\nPath=%1\nDeletionDate=2026-01-01T00:00:00\n")
        .arg(QString::fromUtf8(QUrl::toPercentEncoding(originalPath)));
    writeFile(Fs::trashInfoDirectory() + QLatin1Char('/') + fileName + QStringLiteral(".trashinfo"),
              content.toUtf8());
}

static void restoreXdgDataHome(const QByteArray &oldValue)
{
    if (oldValue.isEmpty())
        qunsetenv("XDG_DATA_HOME");
    else
        qputenv("XDG_DATA_HOME", oldValue);
}

void ClipboardRepro::fsCopySameDirUnique() {
    QTemporaryDir td; QVERIFY(td.isValid());
    writeFile(td.path()+"/a.txt", "hello");
    QString err;
    const bool ok = Fs::copyFileOrDir(td.path()+"/a.txt", td.path(), &err);
    QVERIFY2(ok, qPrintable(err));
    bool found = QFileInfo::exists(td.path()+"/a (copy).txt") || QFileInfo::exists(td.path()+"/a (copy 2).txt") || QFileInfo::exists(td.path()+"/a (1).txt");
    QVERIFY2(found, "expected unique copy name");
}

void ClipboardRepro::fsCopyOtherDir() {
    QTemporaryDir td; QDir(td.path()).mkpath("src"); QDir(td.path()).mkpath("dst");
    writeFile(td.path()+"/src/a.txt","hello");
    QString err;
    QVERIFY2(Fs::copyUrlsToDir({QUrl::fromLocalFile(td.path()+"/src/a.txt")}, QUrl::fromLocalFile(td.path()+"/dst"), Qt::CopyAction, &err), qPrintable(err));
    QVERIFY(QFileInfo::exists(td.path()+"/dst/a.txt"));
    QVERIFY(QFileInfo::exists(td.path()+"/src/a.txt"));
}

void ClipboardRepro::fsCopyReplacePolicy() {
    QTemporaryDir td; QVERIFY(td.isValid());
    QDir(td.path()).mkpath(QStringLiteral("src"));
    QDir(td.path()).mkpath(QStringLiteral("dst"));
    writeFile(td.path() + QStringLiteral("/src/replace.txt"), "new");
    writeFile(td.path() + QStringLiteral("/dst/replace.txt"), "old");
    writeFile(td.path() + QStringLiteral("/src/move.txt"), "moved");
    writeFile(td.path() + QStringLiteral("/dst/move.txt"), "stale");

    QString err;
    QVERIFY2(Fs::copyFileOrDir(td.path() + QStringLiteral("/src/replace.txt"),
                               td.path() + QStringLiteral("/dst"), &err, {},
                               Fs::ExistingPolicy::Replace), qPrintable(err));
    QFile replaced(td.path() + QStringLiteral("/dst/replace.txt"));
    QVERIFY(replaced.open(QIODevice::ReadOnly));
    QCOMPARE(replaced.readAll(), QByteArray("new"));
    replaced.close();
    QVERIFY(!QFileInfo::exists(td.path() + QStringLiteral("/dst/replace (copy).txt")));

    QVERIFY2(Fs::moveFileOrDir(td.path() + QStringLiteral("/src/move.txt"),
                               td.path() + QStringLiteral("/dst"), &err, {},
                               Fs::ExistingPolicy::Replace), qPrintable(err));
    QVERIFY(!QFileInfo::exists(td.path() + QStringLiteral("/src/move.txt")));
    QFile moved(td.path() + QStringLiteral("/dst/move.txt"));
    QVERIFY(moved.open(QIODevice::ReadOnly));
    QCOMPARE(moved.readAll(), QByteArray("moved"));
    moved.close();

    // Replacing a path with itself must not truncate the source.
    QVERIFY2(Fs::copyFileOrDir(td.path() + QStringLiteral("/dst/replace.txt"),
                               td.path() + QStringLiteral("/dst"), &err, {},
                               Fs::ExistingPolicy::Replace), qPrintable(err));
    QCOMPARE(QFileInfo(td.path() + QStringLiteral("/dst/replace.txt")).size(), qint64(3));
}

void ClipboardRepro::fsCopyFolderRecursive() {
    QTemporaryDir td; QDir(td.path()).mkpath("src/f"); QDir(td.path()).mkpath("dst");
    writeFile(td.path()+"/src/f/b.txt","b");
    QString err;
    QVERIFY2(Fs::copyUrlsToDir({QUrl::fromLocalFile(td.path()+"/src/f")}, QUrl::fromLocalFile(td.path()+"/dst"), Qt::CopyAction, &err), qPrintable(err));
    QVERIFY(QFileInfo::exists(td.path()+"/dst/f/b.txt"));
}

void ClipboardRepro::fsCutPaste() {
    QTemporaryDir td; QDir(td.path()).mkpath("src"); QDir(td.path()).mkpath("dst");
    writeFile(td.path()+"/src/a.txt","hello");
    QString err;
    QVERIFY2(Fs::copyUrlsToDir({QUrl::fromLocalFile(td.path()+"/src/a.txt")}, QUrl::fromLocalFile(td.path()+"/dst"), Qt::MoveAction, &err), qPrintable(err));
    QVERIFY(QFileInfo::exists(td.path()+"/dst/a.txt"));
    QVERIFY(!QFileInfo::exists(td.path()+"/src/a.txt"));
}

void ClipboardRepro::fsUnicodeSpaceNames() {
    QTemporaryDir td; QDir(td.path()).mkpath("dst");
    const QString name = QString::fromUtf8("файл пример ünicode.txt");
    writeFile(td.path()+"/" + name, "x");
    QString err;
    QVERIFY2(Fs::copyUrlsToDir({QUrl::fromLocalFile(td.path()+"/" + name)}, QUrl::fromLocalFile(td.path()+"/dst"), Qt::CopyAction, &err), qPrintable(err));
    QVERIFY(QFileInfo::exists(td.path()+"/dst/" + name));
}

void ClipboardRepro::clipboardFormatsKdeGnome() {
    QTemporaryDir td; writeFile(td.path()+"/a.txt");
    QList<QUrl> urls = {QUrl::fromLocalFile(td.path()+"/a.txt")};
    auto *mime = new QMimeData;
    mime->setUrls(urls);
    QByteArray g="copy"; for (const QUrl &u:urls) g += "\n" + u.toEncoded();
    mime->setData("x-special/gnome-copied-files", g);
    mime->setData("application/x-kde-cutselection", "0");
    QApplication::clipboard()->setMimeData(mime);
    const QMimeData *cm = QApplication::clipboard()->mimeData();
    QVERIFY(cm);
    QVERIFY(cm->hasUrls());
    QCOMPARE(cm->urls(), urls);
    QVERIFY(cm->hasFormat("x-special/gnome-copied-files"));
    QVERIFY(cm->hasFormat("application/x-kde-cutselection"));
}

void ClipboardRepro::fsByteProgress() {
    QTemporaryDir src, dst; QVERIFY(src.isValid() && dst.isValid());
    QByteArray data(5 * 1024 * 1024, 'x');
    writeFile(src.path()+"/big.bin", data);
    QList<qint64> values;
    QString err;
    QVERIFY(Fs::copyFileOrDir(src.path()+"/big.bin", dst.path(), &err,
        [&](qint64 done, qint64 total) -> bool {
            values << done;
            return total == qint64(data.size());
        }));
    QVERIFY2(values.size() > 2, "progress should be reported per chunk");
    QCOMPARE(values.first(), qint64(0));
    QCOMPARE(values.last(), qint64(data.size()));
    for (int i = 1; i < values.size(); ++i) QVERIFY(values[i] >= values[i-1]);
    QCOMPARE(QFileInfo(dst.path()+"/big.bin").size(), qint64(data.size()));

    // Cancelling mid-copy removes the partial target.
    QString err2;
    QVERIFY(!Fs::copyFileOrDir(src.path()+"/big.bin", dst.path(), &err2,
        [](qint64 done, qint64) -> bool { return done < 1024 * 1024; }));
    QVERIFY(!QFileInfo::exists(dst.path()+"/big (copy).bin"));
}


void ClipboardRepro::thumbnailsFromImages() {
    QTemporaryDir td; QVERIFY(td.isValid());
    QImage source(96, 96, QImage::Format_ARGB32);
    source.fill(QColor(220, 30, 40));
    const QString path = td.path() + "/sample.png";
    QVERIFY2(source.save(path, "PNG"), "could not create test PNG");

    const QIcon direct = Fs::imageThumbnail(path, 128);
    QVERIFY2(!direct.isNull(), "imageThumbnail returned a null icon");
    const QImage rendered = direct.pixmap(96, 96).toImage();
    QCOMPARE(rendered.size(), QSize(96, 96));
    const QColor center = rendered.pixelColor(48, 48);
    QVERIFY2(qAbs(center.red() - 220) < 12 && qAbs(center.green() - 30) < 12 && qAbs(center.blue() - 40) < 12,
             qPrintable(QStringLiteral("thumbnail is not the image itself: %1").arg(center.name())));

    DirectoryModel model;
    model.setDirectory(QUrl::fromLocalFile(td.path()));
    QModelIndex idx;
    for (int i = 0; i < 400; ++i) {
        QCoreApplication::processEvents();
        for (int row = 0; row < model.rowCount(); ++row) {
            const QModelIndex candidate = model.index(row, 0);
            if (candidate.data(DirectoryModel::NameRole).toString() == QLatin1String("sample.png")) {
                idx = candidate;
                break;
            }
        }
        if (idx.isValid()) break;
        QTest::qWait(20);
    }
    QVERIFY(idx.isValid());
    const QIcon fromModel = idx.data(Qt::DecorationRole).value<QIcon>();
    QVERIFY2(!fromModel.isNull(), "DecorationRole has no thumbnail");
    const QImage modelPixels = fromModel.pixmap(96, 96).toImage();
    const QColor modelCenter = modelPixels.pixelColor(48, 48);
    QVERIFY2(qAbs(modelCenter.red() - 220) < 12 && qAbs(modelCenter.green() - 30) < 12 && qAbs(modelCenter.blue() - 40) < 12,
             qPrintable(QStringLiteral("model decoration is not the thumbnail: %1").arg(modelCenter.name())));
}


void ClipboardRepro::appImageShowsApplicationIcon()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    QImage source(64, 64, QImage::Format_ARGB32);
    source.fill(QColor(10, 200, 30));
    QVERIFY(source.save(td.path() + "/icon-source.png", "PNG"));

    // Minimal stand-in for an AppImage runtime: it answers --appimage-extract
    // with a .DirIcon symlink and a real icon under share/icons.
    const QString script = QStringLiteral(
        "#!/bin/sh\n"
        "pattern=\"$2\"\n"
        "root=\"$(pwd)/squashfs-root\"\n"
        "case \"$pattern\" in\n"
        "  .DirIcon) mkdir -p \"$root/share/icons/hicolor/64x64/apps\"; ln -sf share/icons/hicolor/64x64/apps/icon.png \"$root/.DirIcon\" ;;\n"
        "  '*.desktop') printf '[Desktop Entry]\\nName=Fake\\nIcon=fake\\n' > \"$root/fake.desktop\" ;;\n"
        "  'share/icons/*') mkdir -p \"$root/share/icons/hicolor/64x64/apps\"; cp \"$(dirname \"$0\")/icon-source.png\" \"$root/share/icons/hicolor/64x64/apps/icon.png\" ;;\n"
        "esac\n");
    const QString appPath = td.path() + "/fake.AppImage";
    QFile file(appPath);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(script.toUtf8());
    file.close();
    QVERIFY(file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner));

    const QIcon icon = Fs::appImageIcon(appPath);
    QVERIFY2(!icon.isNull(), "AppImage icon must not be null");
    const QColor direct = icon.pixmap(64, 64).toImage().pixelColor(32, 32);
    QVERIFY2(qAbs(direct.red() - 10) < 12 && qAbs(direct.green() - 200) < 12 && qAbs(direct.blue() - 30) < 12,
             qPrintable(QStringLiteral("AppImage icon is generic: %1").arg(direct.name())));

    const QIcon viaEntry = Fs::iconForEntry(false, QStringLiteral("appimage"), QUrl::fromLocalFile(appPath));
    QVERIFY2(!viaEntry.isNull(), "iconForEntry must return the AppImage icon");
    const QColor entryColor = viaEntry.pixmap(64, 64).toImage().pixelColor(32, 32);
    QCOMPARE(entryColor, direct);
}

void ClipboardRepro::installerDialogUsesHiveTitleBar()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    AppImageInstallerDialog dialog(QUrl::fromLocalFile(td.path() + QStringLiteral("/fake.AppImage")));
    QVERIFY(dialog.windowFlags() & Qt::FramelessWindowHint);
    QVERIFY(dialog.findChild<QWidget *>(QStringLiteral("hiveDialogTitle")) != nullptr);
    QVERIFY(dialog.findChild<QWidget *>(QStringLiteral("appImageDialogFrame")) == nullptr);
    auto *titleIcon = dialog.findChild<QLabel *>(QStringLiteral("hiveDialogTitleIcon"));
    QVERIFY(titleIcon);
    QVERIFY(!titleIcon->pixmap().isNull());
    QCOMPARE(dialog.windowTitle(), QStringLiteral("fake"));
    auto *statusBar = dialog.findChild<QLabel *>(QStringLiteral("appImageStatusBar"));
    QVERIFY(statusBar);
    QCOMPARE(statusBar->text(), QStringLiteral("fake.AppImage"));
    QVERIFY(!dialog.isMaximizable());
    auto *zoom = dialog.findChild<QAbstractButton *>(QStringLiteral("zoomButton"));
    QVERIFY2(zoom != nullptr, "Maximize button must remain visible");
    QVERIFY2(!zoom->isEnabled(), "Maximize button must be disabled");

    auto *targetFolder = dialog.findChild<QWidget *>(QStringLiteral("appImageTargetFolder"));
    QVERIFY(targetFolder);
    QVERIFY(!qobject_cast<QLabel *>(targetFolder));
    QCOMPARE(targetFolder->property("folderProgress").toReal(), 0.0);
    QVERIFY(!QIcon(QStringLiteral(":/hive/folder-applications-open.svg")).isNull());

    auto *dragIcon = dialog.findChild<QLabel *>(QStringLiteral("appImageDragIcon"));
    QVERIFY(dragIcon);
    QVERIFY2(!dragIcon->pixmap().isNull(), "AppImage drag icon must be set");
    // Folder target terlihat sekitar 110 px; ikon aplikasi harus sekelas.
    QVERIFY2(dragIcon->pixmap().width() >= 80,
             qPrintable(QStringLiteral("AppImage icon too small: %1px")
                            .arg(dragIcon->pixmap().width())));

    auto *arrow = dialog.findChild<QLabel *>(QStringLiteral("appImageArrow"));
    QVERIFY(arrow);

    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));

    QWidget *stage = arrow->parentWidget();
    const QPoint arrowCenter = arrow->geometry().center();
    const QPoint iconCenter = dragIcon->mapTo(stage, dragIcon->rect().center());
    const QPoint folderCenter = targetFolder->mapTo(stage, targetFolder->rect().center());
    QVERIFY2(arrowCenter.x() > iconCenter.x() && arrowCenter.x() < folderCenter.x(),
             "Arrow must sit between the AppImage icon and the folder");
    QVERIFY2(qAbs(arrowCenter.y() - folderCenter.y()) <= 20,
             "Arrow must be vertically aligned with the folder");
    QVERIFY2(qAbs(iconCenter.y() - folderCenter.y()) <= 12,
             "AppImage icon and folder must be vertically aligned");
    const QImage folderImage = targetFolder->grab().toImage();
    QVERIFY(!folderImage.isNull());
    const QColor folderPixel = folderImage.pixelColor(folderImage.width() / 2,
                                                      folderImage.height() / 2);
    QVERIFY2(folderPixel.red() > 180 && folderPixel.green() > 120 && folderPixel.blue() < 170,
             qPrintable(QStringLiteral("Target folder is not drawn: %1").arg(folderPixel.name())));
    auto *titleBar = dialog.findChild<QWidget *>(QStringLiteral("hiveDialogTitle"));
    QVERIFY(titleBar);
    QCOMPARE(dialog.titleBarHeight(), 32);
    QTest::mouseDClick(titleBar, Qt::LeftButton, Qt::NoModifier, titleBar->rect().center());
    QTest::qWait(50);
    QVERIFY(!dialog.isMaximized());
    QTest::mouseClick(zoom, Qt::LeftButton);
    QTest::qWait(50);
    QVERIFY(!dialog.isMaximized());
}

void ClipboardRepro::trashEmptyAndRestore()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    const QByteArray oldXdgDataHome = qgetenv("XDG_DATA_HOME");
    qputenv("XDG_DATA_HOME", td.path().toUtf8());

    const QString origin = td.path() + QStringLiteral("/origin");
    QVERIFY(QDir().mkpath(origin));
    const QString originalFile = origin + QStringLiteral("/note.txt");
    writeFile(originalFile, "hello");

    Fs::ensureTrashDirectories();
    const QString trashedFile = Fs::trashFilesDirectory() + QStringLiteral("/note.txt");
    writeFile(trashedFile, "hello");
    writeTrashInfo(QStringLiteral("note.txt"), originalFile);

    const QUrl trashUrl(QStringLiteral("trash:/note.txt"));
    QVERIFY(Fs::isTrashUrl(trashUrl));
    QCOMPARE(Fs::trashedLocalPath(trashUrl), trashedFile);

    QString err;
    QVERIFY2(Fs::restoreFromTrash({trashUrl}, &err), qPrintable(err));
    QVERIFY(QFile::exists(originalFile));
    QVERIFY(!QFile::exists(trashedFile));
    QVERIFY(!QFile::exists(Fs::trashInfoDirectory() + QStringLiteral("/note.txt.trashinfo")));

    writeFile(Fs::trashFilesDirectory() + QStringLiteral("/bye.txt"), "bye");
    writeTrashInfo(QStringLiteral("bye.txt"), origin + QStringLiteral("/bye.txt"));
    QVERIFY2(Fs::emptyTrash(&err), qPrintable(err));
    QVERIFY2(QDir(Fs::trashFilesDirectory()).entryList(QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden).isEmpty(),
             "Trash files directory must be empty");
    QVERIFY2(QDir(Fs::trashInfoDirectory()).entryList(QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden).isEmpty(),
             "Trash info directory must be empty");

    restoreXdgDataHome(oldXdgDataHome);
}

void ClipboardRepro::trashDirectoryModelListsItems()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    const QByteArray oldXdgDataHome = qgetenv("XDG_DATA_HOME");
    qputenv("XDG_DATA_HOME", td.path().toUtf8());

    Fs::ensureTrashDirectories();
    writeFile(Fs::trashFilesDirectory() + QStringLiteral("/trashed.txt"), "data");
    writeTrashInfo(QStringLiteral("trashed.txt"), td.path() + QStringLiteral("/trashed.txt"));

    DirectoryModel model;
    model.setDirectory(QUrl(QStringLiteral("trash:/")));
    QCOMPARE(model.rowCount(), 1);
    const QModelIndex idx = model.index(0, 0);
    QCOMPARE(idx.data(DirectoryModel::NameRole).toString(), QStringLiteral("trashed.txt"));
    QCOMPARE(idx.data(DirectoryModel::UrlRole).toUrl(), QUrl(QStringLiteral("trash:/trashed.txt")));

    restoreXdgDataHome(oldXdgDataHome);
}


void ClipboardRepro::desktopFileLauncher()
{
    QTemporaryDir td; QVERIFY(td.isValid());
    const QString marker = td.path() + QStringLiteral("/launched");
    const QString desktop = td.path() + QStringLiteral("/hive-launch-test.desktop");
    const QString content = QStringLiteral(
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=Hive Launch Test\n"
        "TryExec=/bin/sh\n"
        "Exec=/bin/sh -c \"echo ok > %1\" %U\n")
        .arg(marker);
    writeFile(desktop, content.toUtf8());

    Fs::openFile(QUrl::fromLocalFile(desktop));
    QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(marker), 3000);

    const QString missingTryExec = td.path() + QStringLiteral("/not-installed.desktop");
    writeFile(missingTryExec, QStringLiteral(
        "[Desktop Entry]\nType=Application\nName=Missing\n"
        "TryExec=hive-definitely-missing-binary\nExec=/bin/sh -c \"true\"\n").toUtf8());
    QString err;
    QVERIFY(!Fs::launchDesktopFile(missingTryExec, &err));
    QVERIFY(!err.isEmpty());
}


void ClipboardRepro::specialFolderIcons()
{
    const QList<QStandardPaths::StandardLocation> locations = {
        QStandardPaths::DesktopLocation,
        QStandardPaths::DocumentsLocation,
        QStandardPaths::DownloadLocation,
        QStandardPaths::MusicLocation,
        QStandardPaths::PicturesLocation,
        QStandardPaths::PublicShareLocation,
        QStandardPaths::TemplatesLocation,
        QStandardPaths::MoviesLocation,
    };

    QList<QImage> images;
    for (QStandardPaths::StandardLocation loc : locations) {
        const QString path = QStandardPaths::writableLocation(loc);
        if (path.isEmpty())
            continue;
        const QUrl url = QUrl::fromLocalFile(path);
        QVERIFY(!Fs::standardFolderIcon(url).isNull());
        const QIcon icon = Fs::iconForEntry(true, QString(), url);
        QVERIFY(!icon.isNull());
        images.append(icon.pixmap(64, 64).toImage().convertToFormat(QImage::Format_ARGB32));
    }
    QVERIFY(images.size() >= 6);

    for (int i = 0; i < images.size(); ++i) {
        for (int j = i + 1; j < images.size(); ++j)
            QVERIFY(images.at(i) != images.at(j));
    }

    const QUrl generic = QUrl::fromLocalFile(QDir::homePath() + QStringLiteral("/hive-generic-folder-icon-check"));
    QVERIFY(Fs::standardFolderIcon(generic).isNull());
    const QImage genericImage = Fs::iconForEntry(true, QString(), generic)
                                    .pixmap(64, 64).toImage().convertToFormat(QImage::Format_ARGB32);
    const QImage hiveFolderImage = QIcon(QStringLiteral(":/hive/folder-closed.svg"))
                                       .pixmap(64, 64).toImage().convertToFormat(QImage::Format_ARGB32);
    QVERIFY(genericImage == hiveFolderImage);
    QVERIFY(!images.isEmpty());
    QVERIFY(genericImage != images.first());
}

QTEST_MAIN(ClipboardRepro)
#include "clipboard_repro.moc"
