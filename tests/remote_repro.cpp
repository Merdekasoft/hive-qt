#define private public
#define protected public
#include "mainwindow.h"
#undef private
#undef protected

#include <QtTest/QtTest>

#include <QApplication>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QToolButton>

#include "breadcrumbbar.h"
#include "connecttoserverdialog.h"
#include "directorymodel.h"
#include "mainwindow.h"
#include "remote.h"
#include "remotemounts.h"
#include "sidebar.h"
#include "toolbar.h"

// Uji akses file remote Hive terhadap server SFTP lokal.
//
// Server uji: sshd di 127.0.0.1:2222, pengguna "hivetest" / "hive1234",
// berisi /remotedir/readme.txt dan /remotedir/sub/nested.txt. Bila server atau
// rclone tidak tersedia, kasus yang bergantung padanya di-skip.

namespace {

constexpr char kAddress[] = "sftp://hivetest@127.0.0.1:2222";
constexpr char kPassword[] = "hive1234";

bool serverReachable()
{
    QTcpSocket socket;
    socket.connectToHost(QStringLiteral("127.0.0.1"), 2222);
    return socket.waitForConnected(1500);
}

bool hasRclone()
{
    return !QStandardPaths::findExecutable(QStringLiteral("rclone")).isEmpty();
}

bool remoteAvailable()
{
    return hasRclone() && serverReachable();
}

Remote::Target testTarget(const QString &password)
{
    Remote::Target target;
    const bool ok = Remote::parseAddress(QString::fromLatin1(kAddress),
                                         Remote::Protocol::Sftp, &target, nullptr);
    Q_ASSERT(ok);
    target.password = password;
    return target;
}

QStringList entryNames(DirectoryModel *model)
{
    QStringList names;
    for (int row = 0; row < model->rowCount(); ++row)
        names << model->index(row, 0).data(DirectoryModel::NameRole).toString();
    return names;
}

} // namespace

class RemoteRepro : public QObject
{
    Q_OBJECT

private slots:
    void parseAddresses();
    void mountSftpAndBrowse();
    void breadcrumbShowsRemotePathWithEject();
    void mainWindowNavigatesRemoteAndStaysInsideMount();
    void sidebarListsSavedServer();
    void connectDialogReportsAuthFailure();
    void wrongPasswordReportsFriendlyError();
    void closedPortReportsFriendlyError();
    void connectDialogRejectsMissingAddress();
};

void RemoteRepro::parseAddresses()
{
    Remote::Target target;
    QString error;

    QVERIFY(Remote::parseAddress(QStringLiteral("sftp://alice@example.com:2222/var/www"),
                                 Remote::Protocol::Sftp, &target, &error));
    QCOMPARE(target.protocol, Remote::Protocol::Sftp);
    QCOMPARE(target.host, QStringLiteral("example.com"));
    QCOMPARE(target.port, 2222);
    QCOMPARE(target.user, QStringLiteral("alice"));
    QCOMPARE(target.path, QStringLiteral("/var/www"));
    QCOMPARE(target.startUrl().path(), QStringLiteral("/var/www"));

    // ssh:// adalah alias sftp://.
    QVERIFY(Remote::parseAddress(QStringLiteral("ssh://bob@host"),
                                 Remote::Protocol::Smb, &target, nullptr));
    QCOMPARE(target.protocol, Remote::Protocol::Sftp);
    QCOMPARE(target.user, QStringLiteral("bob"));
    QCOMPARE(target.effectivePort(), 22);

    // Akar SMB adalah share pertama saja.
    QVERIFY(Remote::parseAddress(QStringLiteral("smb://nas/media/movies"),
                                 Remote::Protocol::Smb, &target, nullptr));
    QCOMPARE(target.protocol, Remote::Protocol::Smb);
    QCOMPARE(target.rootUrl().path(), QStringLiteral("/media"));
    QCOMPARE(target.startUrl().path(), QStringLiteral("/media/movies"));

    QVERIFY(Remote::parseAddress(QStringLiteral("ftps://secure.example"),
                                 Remote::Protocol::Sftp, &target, nullptr));
    QCOMPARE(target.protocol, Remote::Protocol::Ftps);
    QCOMPARE(target.effectivePort(), 21);

    QVERIFY(Remote::parseAddress(QStringLiteral("davs://dav.example:8443"),
                                 Remote::Protocol::Sftp, &target, nullptr));
    QCOMPARE(target.protocol, Remote::Protocol::Davs);
    QCOMPARE(target.effectivePort(), 8443);

    // Bentuk polos user@host[:port][/path] memakai protokol cadangan.
    QVERIFY(Remote::parseAddress(QStringLiteral("carol@files.example:2222/pub"),
                                 Remote::Protocol::Sftp, &target, nullptr));
    QCOMPARE(target.user, QStringLiteral("carol"));
    QCOMPARE(target.host, QStringLiteral("files.example"));
    QCOMPARE(target.port, 2222);
    QCOMPARE(target.path, QStringLiteral("/pub"));

    QVERIFY(!Remote::parseAddress(QString(), Remote::Protocol::Sftp, &target, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!Remote::parseAddress(QStringLiteral("http://example.com"),
                                  Remote::Protocol::Sftp, &target, &error));

    // Id stabil dan bebas kredensial.
    Remote::Target a = testTarget(QString());
    Remote::Target b = testTarget(QStringLiteral("other"));
    QCOMPARE(a.id(), b.id());
    QVERIFY(!a.id().contains(QStringLiteral("hive1234")));

    QVERIFY(Remote::isRemoteScheme(QStringLiteral("ssh")));
    QVERIFY(Remote::isRemoteScheme(QStringLiteral("webdav+ssl")));
    QVERIFY(!Remote::isRemoteScheme(QStringLiteral("file")));
}

void RemoteRepro::mountSftpAndBrowse()
{
    if (!remoteAvailable())
        QSKIP("rclone or the local SFTP test server is unavailable");

    auto *mounts = RemoteMounts::instance();
    const Remote::Target target = testTarget(QString::fromLatin1(kPassword));

    QSignalSpy failed(mounts, &RemoteMounts::mountFailed);
    mounts->setPassword(target.id(), target.password);
    mounts->mount(target);

    QSignalSpy ready(mounts, &RemoteMounts::mountReady);
    QTRY_VERIFY_WITH_TIMEOUT(ready.count() > 0 || failed.count() > 0, 40000);
    if (failed.count() > 0)
        qInfo() << "mount failed:" << failed.first().at(1).toString();
    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);

    const QString mountPoint = ready.first().at(1).toString();
    QVERIFY(QFileInfo(mountPoint).isDir());
    QVERIFY(mounts->isMounted(target.id()));
    QCOMPARE(mounts->mountPointFor(target.id()), mountPoint);

    // Terjemahan URL remote <-> path mount.
    const QUrl remoteUrl(QStringLiteral("sftp://hivetest@127.0.0.1:2222/remotedir"));
    const QUrl localUrl = mounts->localUrlFor(remoteUrl);
    QVERIFY(localUrl.isLocalFile());
    QCOMPARE(localUrl.toLocalFile(), mountPoint + QStringLiteral("/remotedir"));
    QVERIFY(mounts->isRemoteLocalPath(localUrl.toLocalFile()));
    QVERIFY(!mounts->isRemoteLocalPath(QDir::tempPath()));
    QCOMPARE(mounts->remoteUrlForLocalPath(localUrl.toLocalFile()).path(),
             QStringLiteral("/remotedir"));

    // Daftar isi dibaca asinkron tanpa galat.
    DirectoryModel model;
    QSignalSpy loadErrors(&model, &DirectoryModel::loadError);
    model.setDirectory(localUrl);
    QTRY_VERIFY_WITH_TIMEOUT(model.rowCount() > 0, 15000);
    QCOMPARE(loadErrors.count(), 0);
    const QStringList names = entryNames(&model);
    QVERIFY2(names.contains(QStringLiteral("readme.txt")), qPrintable(names.join(QLatin1Char(','))));
    QVERIFY(names.contains(QStringLiteral("sub")));

    // Muat ulang berkala (pengganti inotify pada FUSE) tidak mengosongkan isi.
    model.refresh();
    QTest::qWait(200);
    QCOMPARE(model.rowCount(), names.size());

    // Sub-folder juga terbaca.
    model.setDirectory(QUrl::fromLocalFile(mountPoint + QStringLiteral("/remotedir/sub")));
    QTRY_VERIFY_WITH_TIMEOUT(entryNames(&model).contains(QStringLiteral("nested.txt")), 15000);

    QSignalSpy gone(mounts, &RemoteMounts::unmounted);
    mounts->unmount(target.id());
    QTRY_VERIFY_WITH_TIMEOUT(gone.count() > 0, 20000);
    QVERIFY(!mounts->isMounted(target.id()));
    QVERIFY(!QFileInfo::exists(mountPoint));
}

void RemoteRepro::breadcrumbShowsRemotePathWithEject()
{
    if (!remoteAvailable())
        QSKIP("rclone or the local SFTP test server is unavailable");

    auto *mounts = RemoteMounts::instance();
    const Remote::Target target = testTarget(QString::fromLatin1(kPassword));
    mounts->setPassword(target.id(), target.password);
    mounts->mount(target);
    QSignalSpy ready(mounts, &RemoteMounts::mountReady);
    QSignalSpy failed(mounts, &RemoteMounts::mountFailed);
    QTRY_VERIFY_WITH_TIMEOUT(ready.count() > 0 || failed.count() > 0, 40000);
    if (failed.count() > 0)
        qInfo() << "mount failed:" << failed.first().at(1).toString();
    QCOMPARE(failed.count(), 0);
    const QString mountPoint = ready.first().at(1).toString();

    BreadcrumbBar bar;
    bar.show();
    QVERIFY(QTest::qWaitForWindowExposed(&bar));

    // Di dalam mount remote: remah "sftp://user@host:port › remotedir" + eject.
    bar.setUrl(QUrl::fromLocalFile(mountPoint + QStringLiteral("/remotedir")));
    QSignalSpy ejectSpy(&bar, &BreadcrumbBar::disconnectRequested);
    auto *eject = bar.findChild<QToolButton *>();
    QVERIFY2(eject, "remote breadcrumb must lead with an eject button");
    QCOMPARE(eject->toolTip(), QStringLiteral("Disconnect"));

    QStringList labels;
    for (QToolButton *widget : bar.findChildren<QToolButton *>())
        labels << widget->text();
    QVERIFY2(labels.contains(QStringLiteral("sftp://hivetest@127.0.0.1:2222")),
             qPrintable(labels.join(QStringLiteral(" | "))));
    QVERIFY(labels.contains(QStringLiteral("remotedir")));

    // Target remah tetap file:// agar navigasi tidak perlu skema remote.
    for (QToolButton *button : bar.findChildren<QToolButton *>()) {
        const QUrl targetUrl = button->property("dropUrl").toUrl();
        if (targetUrl.isValid())
            QVERIFY(targetUrl.isLocalFile());
    }

    eject->click();
    QCOMPARE(ejectSpy.count(), 1);

    QSignalSpy gone(mounts, &RemoteMounts::unmounted);
    QTRY_VERIFY_WITH_TIMEOUT(gone.count() > 0, 20000);

    // Di luar mount remote tidak ada tombol eject.
    bar.setUrl(QUrl::fromLocalFile(QDir::homePath()));
    QVERIFY(bar.findChild<QToolButton *>() == nullptr);
}

void RemoteRepro::mainWindowNavigatesRemoteAndStaysInsideMount()
{
    if (!remoteAvailable())
        QSKIP("rclone or the local SFTP test server is unavailable");

    auto *mounts = RemoteMounts::instance();
    const Remote::Target target = testTarget(QString::fromLatin1(kPassword));
    mounts->setPassword(target.id(), target.password);

    MainWindow window(QUrl::fromLocalFile(QDir::homePath()));
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    auto *model = window.findChild<DirectoryModel *>();
    QVERIFY(model);
    auto *toolbar = window.findChild<Toolbar *>();
    QVERIFY(toolbar);
    auto *breadcrumb = window.findChild<BreadcrumbBar *>();
    QVERIFY(breadcrumb);

    window.navigateTo(QUrl(QStringLiteral("sftp://hivetest@127.0.0.1:2222/remotedir")));

    QTRY_VERIFY_WITH_TIMEOUT(entryNames(model).contains(QStringLiteral("readme.txt")), 40000);
    QCOMPARE(model->directory().scheme(), QStringLiteral("file"));
    QVERIFY(mounts->isRemoteLocalPath(model->directory().toLocalFile()));
    auto *titleLabel = toolbar->findChild<QLabel *>(QStringLiteral("folderTitle"));
    QVERIFY(titleLabel);
    QCOMPARE(titleLabel->text(), QStringLiteral("remotedir"));
    QVERIFY(breadcrumb->findChild<QToolButton *>() != nullptr);

    // Naik dari sub-folder tetap di dalam mount; dari akar mount -> Home.
    window.navigateTo(QUrl::fromLocalFile(
        mounts->mountPointFor(target.id()) + QStringLiteral("/remotedir/sub")));
    QTRY_VERIFY_WITH_TIMEOUT(entryNames(model).contains(QStringLiteral("nested.txt")), 15000);
    window.goUp();
    QTRY_COMPARE_WITH_TIMEOUT(model->directory().path(), QStringLiteral("/remotedir"), 15000);

    window.goUp(); // akar mount: tidak boleh keluar ke runtime dir
    QTRY_COMPARE_WITH_TIMEOUT(model->directory(), QUrl::fromLocalFile(QDir::homePath()), 15000);
    QVERIFY(!model->directory().toLocalFile().contains(QStringLiteral("hive-remote-")));

    // Putuskan lewat tombol eject; pandangan pindah ke Home dan riwayat bersih.
    window.navigateTo(QUrl(QStringLiteral("sftp://hivetest@127.0.0.1:2222/remotedir")));
    QTRY_VERIFY_WITH_TIMEOUT(entryNames(model).contains(QStringLiteral("readme.txt")), 40000);
    auto *eject = breadcrumb->findChild<QToolButton *>();
    QVERIFY(eject);

    QSignalSpy gone(mounts, &RemoteMounts::unmounted);
    eject->click();
    QTRY_VERIFY_WITH_TIMEOUT(gone.count() > 0, 20000);
    QTRY_COMPARE_WITH_TIMEOUT(model->directory(), QUrl::fromLocalFile(QDir::homePath()), 15000);
    QVERIFY(!mounts->isMounted(target.id()));
}

void RemoteRepro::sidebarListsSavedServer()
{
    MainWindow window(QUrl::fromLocalFile(QDir::homePath()));
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    auto *sidebar = window.findChild<Sidebar *>();
    QVERIFY(sidebar);

    const auto hasRow = [sidebar](const QString &text) {
        for (QPushButton *button : sidebar->findChildren<QPushButton *>()) {
            if (button->text() == text)
                return true;
        }
        return false;
    };
    QVERIFY2(hasRow(QStringLiteral("Connect to Server")),
             "Locations must offer a Connect to Server entry");

    const Remote::Target target = testTarget(QString());
    RemoteMounts::instance()->addBookmark(target);
    QVERIFY(RemoteMounts::instance()->hasBookmark(target.id()));

    QPushButton *saved = nullptr;
    for (QPushButton *button : sidebar->findChildren<QPushButton *>()) {
        if (button->toolTip() == target.address())
            saved = button;
    }
    QVERIFY2(saved, "a remembered server must be listed under Locations");
    QCOMPARE(saved->toolTip(), QStringLiteral("sftp://hivetest@127.0.0.1:2222"));

    // Klik baris -> meminta navigasi ke URL remote (belum tentu tersambung).
    QSignalSpy requested(sidebar, &Sidebar::locationRequested);
    saved->click();
    QCOMPARE(requested.count(), 1);
    QCOMPARE(requested.first().at(0).toUrl().scheme(), QStringLiteral("sftp"));

    RemoteMounts::instance()->removeBookmark(target.id());
    QVERIFY(!RemoteMounts::instance()->hasBookmark(target.id()));
}

void RemoteRepro::connectDialogReportsAuthFailure()
{
    if (!remoteAvailable())
        QSKIP("rclone or the local SFTP test server is unavailable");

    ConnectToServerDialog dialog;
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));

    auto *address = dialog.findChild<QLineEdit *>(QStringLiteral("serverAddress"));
    auto *password = dialog.findChild<QLineEdit *>(QStringLiteral("serverPassword"));
    auto *note = dialog.findChild<QLabel *>(QStringLiteral("connectionNote"));
    auto *box = dialog.findChild<QDialogButtonBox *>(QStringLiteral("hiveDialogButtons"));
    QVERIFY(address && password && note && box);

    address->setText(QString::fromLatin1(kAddress));
    password->setText(QStringLiteral("definitely-wrong"));
    QPushButton *connectButton = nullptr;
    for (QPushButton *b : box->findChildren<QPushButton *>()) {
        if (b->text() == tr("Connect"))
            connectButton = b;
    }
    QVERIFY(connectButton);
    connectButton->click();

    // Catatan "Connecting…" tampil seketika; tunggu sampai hasilnya masuk.
    QTRY_VERIFY_WITH_TIMEOUT(note->isVisible() && note->property("error").toBool(),
                             40000);
    QVERIFY2(note->property("error").toBool(), "auth failures must render as an error");
    QVERIFY2(note->text().contains(QStringLiteral("Authentication failed")),
             qPrintable(note->text()));

    // Percobaan yang gagal tidak meninggalkan mount tersangkut.
    QVERIFY(!RemoteMounts::instance()->isMounted(testTarget(QString()).id()));
}

void RemoteRepro::wrongPasswordReportsFriendlyError()
{
    if (!remoteAvailable())
        QSKIP("rclone or the local SFTP test server is unavailable");

    auto *mounts = RemoteMounts::instance();
    const Remote::Target target = testTarget(QStringLiteral("wrong-password"));

    QSignalSpy failed(mounts, &RemoteMounts::mountFailed);
    mounts->setPassword(target.id(), target.password);
    mounts->mount(target);
    QTRY_VERIFY_WITH_TIMEOUT(failed.count() > 0, 40000);

    const QString error = failed.first().at(1).toString();
    QVERIFY2(error.contains(QStringLiteral("Authentication failed")), qPrintable(error));
    QVERIFY(!error.contains(QStringLiteral("Failed to create file system")));
    QVERIFY(!mounts->isMounted(target.id()));
}

void RemoteRepro::closedPortReportsFriendlyError()
{
    if (!hasRclone())
        QSKIP("rclone is unavailable");

    auto *mounts = RemoteMounts::instance();
    Remote::Target target;
    QVERIFY(Remote::parseAddress(QStringLiteral("sftp://hivetest@127.0.0.1:2299"),
                                 Remote::Protocol::Sftp, &target, nullptr));

    QSignalSpy failed(mounts, &RemoteMounts::mountFailed);
    mounts->mount(target);
    QTRY_VERIFY_WITH_TIMEOUT(failed.count() > 0, 40000);

    const QString error = failed.first().at(1).toString();
    QVERIFY2(error.contains(QStringLiteral("Connection refused")), qPrintable(error));
    QVERIFY(error.contains(QStringLiteral("2299")));
    QVERIFY(!mounts->isMounted(target.id()));
}

void RemoteRepro::connectDialogRejectsMissingAddress()
{
    ConnectToServerDialog dialog;
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));

    auto *note = dialog.findChild<QLabel *>(QStringLiteral("connectionNote"));
    auto *box = dialog.findChild<QDialogButtonBox *>(QStringLiteral("hiveDialogButtons"));
    QVERIFY(note && box);

    QPushButton *connectButton = nullptr;
    for (QPushButton *b : box->findChildren<QPushButton *>()) {
        if (b->text() == tr("Connect"))
            connectButton = b;
    }
    QVERIFY(connectButton);
    connectButton->click();
    QVERIFY(note->isVisible());
    QVERIFY(note->property("error").toBool());
    QVERIFY(!note->text().isEmpty());
}

QTEST_MAIN(RemoteRepro)
#include "remote_repro.moc"
