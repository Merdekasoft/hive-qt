#pragma once

#include "remote.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QUrl>

class QProcess;
class QTimer;

// Pengelola mount jarak jauh Hive.
//
// Target remote (sftp/smb/ftp/webdav) di-mount ke direktori FUSE lokal di
// bawah $XDG_RUNTIME_DIR/hive-remote-<pid>/ sehingga seluruh aplikasi tetap
// bekerja pada URL file:// biasa. Modul ini menangani:
//   - mount asinkron bertingkat (rclone untuk semua protokol, sshfs sebagai
//     cadangan khusus SFTP) lengkap dengan probe kesiapan dan timeout,
//   - unmount/putus sambungan asinkron,
//   - terjemahan URL remote <-> path lokal,
//   - bookmark server (tanpa password) dan kredensial sesi.
//
// Semua sinyal dikirim di thread GUI; tidak ada panggilan blocking pada UI
// kecuali pembersihan sesaat saat aplikasi keluar.
class RemoteMounts : public QObject
{
    Q_OBJECT

public:
    struct Bookmark {
        Remote::Target target;
        QString label;
    };

    // Singleton lazy; aman dipanggil dari kode yang tidak tahu-menahu Fs.
    static RemoteMounts *instance();

    // --- Status mount ---------------------------------------------------
    bool isMounted(const QString &id) const;
    bool isMounting(const QString &id) const;
    QString mountPointFor(const QString &id) const;
    QStringList mountedIds() const;
    // Target sebuah id (record siap maupun percobaan yang sedang berjalan).
    Remote::Target targetForMount(const QString &id) const;

    // Sambungkan secara asinkron. Mengirim mountReady(id, mountPoint) bila
    // siap atau mountFailed(id, error) bila gagal. Idempoten: permintaan
    // berulang untuk id yang sama diabaikan selama percobaan berjalan.
    void mount(const Remote::Target &target);

    // Putus secara asinkron. Mengirim unmounted(id) setelah benar-benar
    // lepas; bila sedang menyambung, percobaan dibatalkan.
    void unmount(const QString &id);

    // --- Terjemahan URL -------------------------------------------------
    // sftp://user@host/path -> file:///run/user/1000/hive-remote-.../path
    // (invalid bila id tersebut belum di-mount).
    QUrl localUrlFor(const QUrl &remoteUrl) const;
    // Kebalikannya; invalid bila path bukan bagian dari mount manapun.
    QUrl remoteUrlForLocalPath(const QString &localPath) const;
    bool isRemoteLocalPath(const QString &localPath) const;

    // --- Kredensial sesi (tidak pernah ditulis ke disk) ------------------
    void setPassword(const QString &id, const QString &password);
    QString password(const QString &id) const;

    // --- Bookmark --------------------------------------------------------
    QList<Bookmark> bookmarks() const;
    bool hasBookmark(const QString &id) const;
    void addBookmark(const Remote::Target &target);
    void removeBookmark(const QString &id);

    // Lepas semua mount; dipanggil saat aplikasi keluar.
    void shutdown();

signals:
    void mountReady(const QString &id, const QString &mountPoint);
    void mountFailed(const QString &id, const QString &error);
    // Sambungan terputus tanpa diminta (proses mount mati).
    void mountLost(const QString &id, const QString &error);
    void unmounted(const QString &id);
    void mountsChanged();
    void bookmarksChanged();

private:
    explicit RemoteMounts(QObject *parent = nullptr);

    // Catatan satu koneksi yang sedang berjalan (fase menyambung).
    struct Job {
        Remote::Target target;
        QString id;
        QString mountPoint;
        QString backend; // "rclone" | "sshfs"
        QString configPath;
        QString askpassPath;
        QProcess *proc = nullptr;
        QProcess *helper = nullptr; // ssh-keyscan / rclone obscure (berurutan)
        QTimer *tick = nullptr;     // deteksi FUSE terpasang (120ms)
        QTimer *limit = nullptr;    // batas waktu menyambung
        QByteArray stderrBuffer;
        QString obscuredPass; // hasil `rclone obscure` untuk password sesi
        bool attached = false;
        bool probing = false;
        bool done = false;
        int probeTries = 0;
    };

    // Catatan mount yang sudah siap dipakai.
    struct MountRecord {
        Remote::Target target;
        QString mountPoint;
        QString rootPath; // "/" atau "/share" (smb)
        QUrl rootUrl;
        QString backend;
        QString configPath;
        QString askpassPath;
        QByteArray stderrBuffer;
        QProcess *proc = nullptr;
        bool removing = false;
    };

    // Alur penyambungan.
    void startJob(const Remote::Target &target);
    void jobStepScanHostKey(Job *job);
    void jobStepObscure(Job *job);
    void jobStepStart(Job *job);
    void jobCheckAttached(Job *job);
    void jobProbe(Job *job);
    void jobReady(Job *job);
    void jobFail(Job *job, const QString &error);
    void destroyJob(const QString &id, bool unmountIfAttached);
    void retireProcess(QProcess *proc);

    // Alur pemutusan.
    void unmountStep(const QString &id, int attempt);
    void unmountFinished(const QString &id);
    // Ambil record, lepas FUSE bila masih terpasang, matikan proses,
    // hapus berkas pendukung dan direktori mount.
    void finalizeRecord(const QString &id);

    // Utilitas.
    QString baseDir() const;
    QString mountPointForTarget(const Remote::Target &target) const;
    void cleanupStale(const QString &runtimeDir);
    void loadBookmarks();
    void saveBookmarks() const;

    QHash<QString, MountRecord> m_records;
    QHash<QString, Job *> m_jobs;
    QHash<QString, Remote::Target> m_pendingMounts; // menunggu unmount selesai
    QSet<QProcess *> m_dying; // proses mount yang sedang dihentikan
    QHash<QString, QString> m_passwords;
    QList<Bookmark> m_bookmarks;
    QString m_baseDir;
};
