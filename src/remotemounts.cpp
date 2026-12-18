#include "remotemounts.h"

#include <algorithm>
#include <utility>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>

namespace {

QString fusermountBin()
{
    static const QString bin = [] {
        QString b = QStandardPaths::findExecutable(QStringLiteral("fusermount3"));
        if (b.isEmpty())
            b = QStandardPaths::findExecutable(QStringLiteral("fusermount"));
        return b;
    }();
    return bin;
}

// Baris /proc/mounts; berkas procfs berukuran nol sehingga atEnd() selalu
// benar sebelum satu baris pun terbaca - baca seluruh isi sekaligus.
QStringList procMountLines()
{
    QFile f(QStringLiteral("/proc/mounts"));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QString all = QString::fromUtf8(f.readAll());
    QStringList lines = all.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (QString &line : lines)
        line = line.trimmed();
    return lines;
}

// true bila path adalah titik mount FUSE yang sedang terpasang.
bool isPathMounted(const QString &path)
{
    for (const QString &line : procMountLines()) {
        const QStringList parts = line.split(QLatin1Char(' '));
        if (parts.size() < 2)
            continue;
        QString mountPoint = parts.at(1);
        // /proc/mounts meng-escape karakter khusus (mis. spasi -> \040).
        mountPoint.replace(QStringLiteral("\\040"), QStringLiteral(" "));
        mountPoint.replace(QStringLiteral("\\011"), QStringLiteral("\t"));
        mountPoint.replace(QStringLiteral("\\134"), QStringLiteral("\\"));
        if (mountPoint == path)
            return true;
    }
    return false;
}

QString knownHostsPath()
{
    return QDir::homePath() + QStringLiteral("/.ssh/known_hosts");
}

// true bila known_hosts memuat entri untuk host:port tersebut.
bool knownHostsHasHost(const QString &host, int port)
{
    QFile f(knownHostsPath());
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QString prefix = (port == 22)
        ? host
        : QStringLiteral("[%1]:%2").arg(host).arg(port);
    while (!f.atEnd()) {
        const QString line = QString::fromUtf8(f.readLine()).trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        const int sp = line.indexOf(QLatin1Char(' '));
        const QString names = sp > 0 ? line.left(sp) : line;
        const QStringList list = names.split(QLatin1Char(','));
        for (const QString &n : list) {
            if (n == prefix)
                return true;
        }
    }
    return false;
}

bool knownHostsHasLine(const QString &line)
{
    QFile f(knownHostsPath());
    if (!f.open(QIODevice::ReadOnly))
        return false;
    while (!f.atEnd()) {
        if (QString::fromUtf8(f.readLine()).trimmed() == line)
            return true;
    }
    return false;
}

bool appendToKnownHosts(const QString &line)
{
    QDir().mkpath(QDir::homePath() + QStringLiteral("/.ssh"));
    QByteArray prefix;
    {
        QFile r(knownHostsPath());
        if (r.open(QIODevice::ReadOnly) && r.size() > 0) {
            r.seek(r.size() - 1);
            if (r.read(1) != QByteArrayLiteral("\n"))
                prefix = QByteArrayLiteral("\n");
        }
    }
    QFile f(knownHostsPath());
    if (!f.open(QIODevice::Append))
        return false;
    const QByteArray data = prefix + line.toUtf8() + '\n';
    return f.write(data) == data.size();
}

// Buang awalan pesan rclone agar pesan default lebih ringkas.
QString stripPrefixes(QString s)
{
    const QString p = QStringLiteral("Failed to create file system for ");
    if (s.startsWith(p)) {
        const int q = s.indexOf(QLatin1String("\": "));
        if (q > 0)
            s = s.mid(q + 3);
    }
    if (s.startsWith(QStringLiteral("NewFs: ")))
        s = s.mid(7);
    if (s.startsWith(QStringLiteral("Couldn't mount: ")))
        s = s.mid(16);
    return s.trimmed();
}

// Terjemahkan keluaran mentah backend ke pesan yang jelas dan ringkas.
QString friendlyError(const QString &raw, const Remote::Target &t)
{
    const QString s = stripPrefixes(raw.simplified());
    if (s.isEmpty())
        return {};
    const QString lower = s.toLower();
    const auto has = [&lower](const char *needle) {
        return lower.contains(QLatin1String(needle));
    };

    if (has("unable to authenticate") || has("authentication failed")
        || has("permission denied") || has("no supported methods")
        || has("login incorrect") || has("unauthorized") || has("http error 401")
        || has("authentication refused"))
        return QObject::tr("Authentication failed. Check the username and password.");

    if (has("host key verification failed") || has("key is unknown")
        || has("knownhosts") || has("host key"))
        return QObject::tr("The server's host key was not recognized.");

    if (has("connection refused"))
        return QObject::tr("Connection refused by %1:%2.")
            .arg(t.host).arg(t.effectivePort());

    if (has("no route to host"))
        return QObject::tr("The host %1 is unreachable.").arg(t.host);

    if (has("name or service not known") || has("no such host")
        || has("temporary failure in name resolution") || has("server not found"))
        return QObject::tr("Host not found: %1.").arg(t.host);

    if (has("connection reset") || has("broken pipe"))
        return QObject::tr("The connection to %1 was reset.").arg(t.host);

    if (has("timed out") || has("timeout") || has("i/o timeout"))
        return QObject::tr("The server %1 did not respond in time.").arg(t.host);

    if (has("http error 404") || has("no such file") || has("directory not found")
        || has("object name not found") || has("network path not found")
        || has("file does not exist"))
        return QObject::tr("The shared folder was not found on the server.");

    if (has("http error 403") || has("access denied") || has("access is denied"))
        return QObject::tr("The server denied access to this location.");

    if (has("certificate") || has("tls") || has("x509"))
        return QObject::tr("Secure connection to %1 failed (TLS error).").arg(t.host);

    QString out = s;
    if (out.size() > 240)
        out = out.left(237) + QStringLiteral("...");
    return out;
}

QString backendMissingMessage(const Remote::Target &t)
{
    const bool hasRclone = !QStandardPaths::findExecutable(QStringLiteral("rclone")).isEmpty();
    const bool hasSshfs = !QStandardPaths::findExecutable(QStringLiteral("sshfs")).isEmpty();
    if (hasRclone || hasSshfs)
        return QObject::tr("Connecting with %1 requires rclone. Install rclone and try again.")
            .arg(Remote::protocolLabel(t.protocol));
    return QObject::tr("No remote filesystem backend was found. "
                       "Install rclone (recommended) or sshfs, then try again.");
}

} // namespace

RemoteMounts *RemoteMounts::instance()
{
    static RemoteMounts *inst = new RemoteMounts(QCoreApplication::instance());
    return inst;
}

RemoteMounts::RemoteMounts(QObject *parent)
    : QObject(parent)
{
    QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty())
        runtime = QDir::tempPath();
    m_baseDir = runtime + QStringLiteral("/hive-remote-")
        + QString::number(QCoreApplication::applicationPid());

    cleanupStale(runtime);
    QDir().mkpath(m_baseDir);
    loadBookmarks();

    if (QCoreApplication::instance())
        connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                this, &RemoteMounts::shutdown);
}

// ---------------------------------------------------------------------------
// Status
// ---------------------------------------------------------------------------

bool RemoteMounts::isMounted(const QString &id) const
{
    return m_records.contains(id);
}

bool RemoteMounts::isMounting(const QString &id) const
{
    return m_jobs.contains(id);
}

QString RemoteMounts::mountPointFor(const QString &id) const
{
    const auto it = m_records.constFind(id);
    return it == m_records.constEnd() ? QString() : it->mountPoint;
}

QStringList RemoteMounts::mountedIds() const
{
    return m_records.keys();
}

Remote::Target RemoteMounts::targetForMount(const QString &id) const
{
    if (const auto it = m_records.constFind(id); it != m_records.constEnd())
        return it->target;
    if (const Job *job = m_jobs.value(id))
        return job->target;
    return {};
}

// ---------------------------------------------------------------------------
// Mount
// ---------------------------------------------------------------------------

void RemoteMounts::mount(const Remote::Target &target)
{
    if (!target.isValid()) {
        emit mountFailed(target.id(), tr("The server address is not valid."));
        return;
    }
    const QString id = target.id();

    if (const auto it = m_records.constFind(id); it != m_records.constEnd()) {
        if (it->removing) {
            // Sedang diputus; tunggu selesai lalu sambungkan kembali.
            m_pendingMounts.insert(id, target);
            return;
        }
        const QString mp = it->mountPoint;
        QTimer::singleShot(0, this, [this, id, mp] { emit mountReady(id, mp); });
        return;
    }
    if (m_jobs.contains(id))
        return; // sudah mencoba

    if (target.protocol == Remote::Protocol::Smb
        && target.rootUrl().path() == QLatin1String("/")) {
        emit mountFailed(id, tr("Enter a share, for example smb://server/share."));
        return;
    }

    const QString rclone = QStandardPaths::findExecutable(QStringLiteral("rclone"));
    const QString sshfs = QStandardPaths::findExecutable(QStringLiteral("sshfs"));
    QString backend;
    if (!rclone.isEmpty())
        backend = QStringLiteral("rclone");
    else if (!sshfs.isEmpty() && target.protocol == Remote::Protocol::Sftp)
        backend = QStringLiteral("sshfs");
    else {
        emit mountFailed(id, backendMissingMessage(target));
        return;
    }

    startJob(target);
}

void RemoteMounts::startJob(const Remote::Target &targetIn)
{
    Remote::Target t = targetIn;
    const QString id = t.id();

    // Lengkapi kredensial dari sesi berjalan / bookmark bila tidak diberikan.
    if (t.password.isEmpty())
        t.password = m_passwords.value(id);
    if (t.sshKey.isEmpty()) {
        for (const Bookmark &b : m_bookmarks) {
            if (b.target.id() == id) {
                t.sshKey = b.target.sshKey;
                break;
            }
        }
    }

    const QString rclone = QStandardPaths::findExecutable(QStringLiteral("rclone"));
    auto *job = new Job;
    job->target = t;
    job->id = id;
    job->backend = !rclone.isEmpty() ? QStringLiteral("rclone") : QStringLiteral("sshfs");
    job->mountPoint = mountPointForTarget(t);
    job->configPath = job->mountPoint + QStringLiteral(".conf");
    job->askpassPath = job->mountPoint + QStringLiteral(".askpass");
    m_jobs.insert(id, job);

    QDir().mkpath(job->mountPoint);

    job->tick = new QTimer(this);
    job->tick->setInterval(120);
    connect(job->tick, &QTimer::timeout, this, [this, id] {
        if (Job *j = m_jobs.value(id))
            jobCheckAttached(j);
    });
    job->tick->start();

    job->limit = new QTimer(this);
    job->limit->setSingleShot(true);
    job->limit->setInterval(30000);
    connect(job->limit, &QTimer::timeout, this, [this, id] {
        Job *j = m_jobs.value(id);
        if (!j)
            return;
        const QString raw = QString::fromUtf8(j->stderrBuffer);
        jobFail(j, raw.trimmed().isEmpty()
            ? tr("Could not connect to %1: the server did not respond in time.")
                  .arg(j->target.host)
            : friendlyError(raw, j->target));
    });
    job->limit->start();

    jobStepScanHostKey(job);
}

void RemoteMounts::jobStepScanHostKey(Job *job)
{
    // TOFU: rclone memeriksa known_hosts secara default dan menolak host yang
    // belum dikenal, jadi pindai kunci host lebih dulu (non-fatal bila gagal).
    if (job->backend != QLatin1String("rclone")
        || job->target.protocol != Remote::Protocol::Sftp
        || knownHostsHasHost(job->target.host, job->target.effectivePort())) {
        jobStepObscure(job);
        return;
    }

    const QString id = job->id;
    auto *p = new QProcess(this);
    job->helper = p;
    const QStringList args {
        QStringLiteral("-T"), QStringLiteral("3"),
        QStringLiteral("-p"), QString::number(job->target.effectivePort()),
        QStringLiteral("-t"), QStringLiteral("ed25519,rsa"),
        job->target.host
    };
    connect(p, &QProcess::errorOccurred, this, [this, id, p](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart)
            return;
        p->deleteLater();
        if (Job *j = m_jobs.value(id)) {
            if (j->helper == p)
                j->helper = nullptr;
            jobStepObscure(j); // lanjut; biarkan rclone yang memberi pesan
        }
    });
    connect(p, &QProcess::finished, this, [this, id, p](int, QProcess::ExitStatus) {
        const QByteArray out = p->readAllStandardOutput();
        p->deleteLater();
        Job *j = m_jobs.value(id);
        if (!j)
            return;
        if (j->helper == p)
            j->helper = nullptr;
        for (const QByteArray &raw : out.split('\n')) {
            const QString line = QString::fromUtf8(raw).trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
                continue;
            if (!knownHostsHasLine(line))
                appendToKnownHosts(line);
        }
        jobStepObscure(j);
    });
    p->start(QStringLiteral("ssh-keyscan"), args);
}

void RemoteMounts::jobStepObscure(Job *job)
{
    // rclone hanya menerima password yang sudah di-"obscure" (garam acak),
    // jadi prosesnya dijalankan sebagai subproses.
    if (job->backend != QLatin1String("rclone") || job->target.password.isEmpty()) {
        jobStepStart(job);
        return;
    }

    const QString id = job->id;
    const QString password = job->target.password;
    auto *p = new QProcess(this);
    job->helper = p;
    connect(p, &QProcess::started, p, [p, password] {
        p->write(password.toUtf8());
        p->closeWriteChannel();
    });
    connect(p, &QProcess::errorOccurred, this, [this, id, p](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart)
            return;
        p->deleteLater();
        if (Job *j = m_jobs.value(id)) {
            if (j->helper == p)
                j->helper = nullptr;
            jobFail(j, tr("Could not prepare the password for the connection."));
        }
    });
    connect(p, &QProcess::finished, this, [this, id, p](int rc, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
        p->deleteLater();
        Job *j = m_jobs.value(id);
        if (!j)
            return;
        if (j->helper == p)
            j->helper = nullptr;
        if (rc != 0 || out.isEmpty()) {
            jobFail(j, tr("Could not prepare the password for the connection."));
            return;
        }
        j->obscuredPass = out;
        jobStepStart(j);
    });
    p->start(QStandardPaths::findExecutable(QStringLiteral("rclone")),
             {QStringLiteral("obscure"), QStringLiteral("-")});
}

void RemoteMounts::jobStepStart(Job *job)
{
    if (job->done || !m_jobs.contains(job->id))
        return;
    const Remote::Target &t = job->target;

    // Tulis berkas pendukung (hanya-pemilik).
    if (job->backend == QLatin1String("rclone")) {
        QFile f(job->configPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            jobFail(job, tr("Could not write the connection configuration."));
            return;
        }
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);

        QString type;
        switch (t.protocol) {
        case Remote::Protocol::Sftp: type = QStringLiteral("sftp"); break;
        case Remote::Protocol::Smb: type = QStringLiteral("smb"); break;
        case Remote::Protocol::Ftp:
        case Remote::Protocol::Ftps: type = QStringLiteral("ftp"); break;
        case Remote::Protocol::Dav:
        case Remote::Protocol::Davs: type = QStringLiteral("webdav"); break;
        }

        QStringList lines;
        lines << QStringLiteral("[hive]") << QStringLiteral("type = ") + type;
        if (t.protocol == Remote::Protocol::Dav || t.protocol == Remote::Protocol::Davs) {
            QUrl url;
            url.setScheme(t.protocol == Remote::Protocol::Davs
                              ? QStringLiteral("https") : QStringLiteral("http"));
            url.setHost(t.host);
            url.setPort(t.effectivePort());
            lines << QStringLiteral("url = ") + url.toString();
            lines << QStringLiteral("vendor = other");
        } else {
            lines << QStringLiteral("host = ") + t.host;
            lines << QStringLiteral("port = ") + QString::number(t.effectivePort());
        }
        if (!t.user.isEmpty())
            lines << QStringLiteral("user = ") + t.user;
        if (!job->obscuredPass.isEmpty())
            lines << QStringLiteral("pass = ") + job->obscuredPass;
        if (t.protocol == Remote::Protocol::Sftp) {
            if (!t.sshKey.isEmpty())
                lines << QStringLiteral("key_file = ") + t.sshKey;
            if (!t.sshKey.isEmpty() && !job->obscuredPass.isEmpty())
                lines << QStringLiteral("key_file_pass = ") + job->obscuredPass;
        }
        if (t.protocol == Remote::Protocol::Ftps)
            lines << QStringLiteral("explicit_tls = true");

        f.write((lines.join(QChar('\n')) + QChar('\n')).toUtf8());
        f.close();
    } else if (!t.password.isEmpty()) {
        // sshfs: skrip SSH_ASKPASS yang mencetak password sesi.
        QString pw = t.password;
        pw.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
        const QString script = QStringLiteral("#!/bin/sh\nprintf '%s\\n' '")
            + pw + QStringLiteral("'\n");
        QFile f(job->askpassPath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            jobFail(job, tr("Could not write the connection configuration."));
            return;
        }
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                         | QFileDevice::ExeOwner);
        f.write(script.toUtf8());
        f.close();
    }

    auto *proc = new QProcess(this);
    job->proc = proc;

    QStringList args;
    if (job->backend == QLatin1String("rclone")) {
        const QString rootPath = t.rootUrl().path();
        QString volname = t.displayName();
        if (volname.isEmpty())
            volname = t.host;
        args << QStringLiteral("--config") << job->configPath
             << QStringLiteral("--low-level-retries") << QStringLiteral("3")
             << QStringLiteral("mount")
             << QStringLiteral("hive:") + rootPath << job->mountPoint
             << QStringLiteral("--dir-cache-time") << QStringLiteral("5s")
             << QStringLiteral("--volname") << volname;
        proc->start(QStandardPaths::findExecutable(QStringLiteral("rclone")), args);
    } else {
        if (!t.sshKey.isEmpty()) {
            args << QStringLiteral("-o") << QStringLiteral("IdentityFile=") + t.sshKey
                 << QStringLiteral("-o") << QStringLiteral("IdentitiesOnly=yes");
        }
        if (!t.password.isEmpty() && t.sshKey.isEmpty()) {
            args << QStringLiteral("-o") << QStringLiteral("PreferredAuthentications=password")
                 << QStringLiteral("-o") << QStringLiteral("PubkeyAuthentication=no");
        }
        args << QStringLiteral("-o") << QStringLiteral("reconnect")
             << QStringLiteral("-o") << QStringLiteral("ConnectTimeout=10")
             << QStringLiteral("-o") << QStringLiteral("ServerAliveInterval=10")
             << QStringLiteral("-o") << QStringLiteral("StrictHostKeyChecking=accept-new")
             << QStringLiteral("-o")
             << QStringLiteral("UserKnownHostsFile=") + QDir::homePath()
                    + QStringLiteral("/.ssh/known_hosts");

        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        if (!t.password.isEmpty()) {
            env.insert(QStringLiteral("SSH_ASKPASS"), job->askpassPath);
            env.insert(QStringLiteral("SSH_ASKPASS_REQUIRE"), QStringLiteral("force"));
            if (env.value(QStringLiteral("DISPLAY")).isEmpty())
                env.insert(QStringLiteral("DISPLAY"), QStringLiteral(":0"));
            proc->setProcessEnvironment(env);
        }
        const QString userHost = t.user.isEmpty()
            ? t.host : t.user + QLatin1Char('@') + t.host;
        args << userHost + QStringLiteral(":/") << job->mountPoint;
        proc->start(QStandardPaths::findExecutable(QStringLiteral("sshfs")), args);
    }

    const QString id = job->id;
    connect(proc, &QProcess::readyReadStandardError, this, [this, id, proc] {
        const QByteArray chunk = proc->readAllStandardError();
        if (Job *j = m_jobs.value(id)) {
            j->stderrBuffer += chunk;
            if (j->stderrBuffer.size() > 16384)
                j->stderrBuffer = j->stderrBuffer.right(16384);
        } else {
            auto it = m_records.find(id);
            if (it != m_records.end()) {
                it->stderrBuffer += chunk;
                if (it->stderrBuffer.size() > 16384)
                    it->stderrBuffer = it->stderrBuffer.right(16384);
            }
        }
    });
    connect(proc, &QProcess::errorOccurred, this, [this, id](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart)
            return;
        if (Job *j = m_jobs.value(id))
            jobFail(j, tr("Could not start the mount helper. Is it installed?"));
    });
    connect(proc, &QProcess::finished, this, [this, id](int, QProcess::ExitStatus) {
        auto *p = qobject_cast<QProcess *>(sender());
        if (Job *j = m_jobs.value(id)) {
            if (!j->done) {
                const QString raw = QString::fromUtf8(j->stderrBuffer);
                jobFail(j, raw.trimmed().isEmpty()
                    ? tr("The connection to %1 closed unexpectedly.").arg(j->target.host)
                    : friendlyError(raw, j->target));
            }
            if (p)
                p->deleteLater(); // proses sudah keluar
            return;
        }
        auto it = m_records.find(id);
        if (it != m_records.end()) {
            if (it->removing)
                return; // tangga unmount yang menyelesaikan
            const QString raw = QString::fromUtf8(it->stderrBuffer);
            QString err = friendlyError(raw, it->target);
            if (err.isEmpty())
                err = tr("The connection to %1 was closed unexpectedly.").arg(it->target.host);
            finalizeRecord(id);
            emit mountLost(id, err);
            emit mountsChanged();
            return;
        }
        if (p)
            p->deleteLater();
    });
}

void RemoteMounts::jobCheckAttached(Job *job)
{
    if (job->done || job->attached)
        return;
    if (!isPathMounted(job->mountPoint)) {
            return;
    }
    job->attached = true;
    jobProbe(job);
}

void RemoteMounts::jobProbe(Job *job)
{
    if (job->done || job->probing)
        return;
    job->probing = true;
    const QString id = job->id;
    const QString mountPoint = job->mountPoint;

    auto *watcher = new QFutureWatcher<bool>(this);
    connect(watcher, &QFutureWatcher<bool>::finished, this, [this, id, watcher] {
        const bool ok = watcher->result();
        watcher->deleteLater();
        Job *j = m_jobs.value(id);
        if (!j)
            return;
        j->probing = false;
        if (ok) {
            jobReady(j);
            return;
        }
        if (++j->probeTries > 40) {
            jobFail(j, tr("The server at %1 did not respond in time.").arg(j->target.host));
            return;
        }
        QTimer::singleShot(500, this, [this, id] {
            Job *j = m_jobs.value(id);
            if (j && j->attached)
                jobProbe(j);
        });
    });
    watcher->setFuture(QtConcurrent::run([mountPoint] {
        const QFileInfo fi(mountPoint);
        if (!fi.exists() || !fi.isDir())
            return false;
        QDir d(mountPoint);
        d.entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
        return true;
    }));
}

void RemoteMounts::jobReady(Job *job)
{
    if (job->done || !m_jobs.contains(job->id))
        return;
    job->done = true;
    const QString id = job->id;

    if (job->tick) {
        job->tick->stop();
        job->tick->deleteLater();
        job->tick = nullptr;
    }
    if (job->limit) {
        job->limit->stop();
        job->limit->deleteLater();
        job->limit = nullptr;
    }

    MountRecord rec;
    rec.target = job->target;
    rec.mountPoint = job->mountPoint;
    rec.rootPath = job->target.rootUrl().path();
    rec.rootUrl = job->target.rootUrl();
    rec.backend = job->backend;
    rec.configPath = job->configPath;
    rec.askpassPath = job->askpassPath;
    rec.stderrBuffer = job->stderrBuffer;
    rec.proc = job->proc;
    job->proc = nullptr;
    job->helper = nullptr; // sudah selesai pada langkah sebelumnya
    m_records.insert(id, rec);
    m_jobs.remove(id);

    // Konfigurasi rclone tidak dibaca lagi setelah start; skrip askpass
    // dipertahankan untuk reconnect sshfs.
    QFile::remove(job->configPath);
    delete job;

    emit mountsChanged();
    emit mountReady(id, rec.mountPoint);
}

void RemoteMounts::jobFail(Job *job, const QString &error)
{
    const QString id = job->id;
    destroyJob(id, true);
    emit mountFailed(id, error);
}

// Lepaskan proses mount: hentikan bila masih hidup dan tunggu pembersihannya
// di latar belakang, agar objek QProcess tidak dibuang saat masih berjalan.
void RemoteMounts::retireProcess(QProcess *proc)
{
    if (!proc)
        return;
    if (proc->state() == QProcess::NotRunning) {
        proc->deleteLater();
        return;
    }
    m_dying.insert(proc);
    connect(proc, &QProcess::finished, this, [this, proc](int, QProcess::ExitStatus) {
        if (m_dying.remove(proc))
            proc->deleteLater();
    });
    proc->terminate();
}

void RemoteMounts::destroyJob(const QString &id, bool unmountIfAttached)
{
    Job *job = m_jobs.take(id);
    if (!job)
        return;
    job->done = true;

    if (job->tick) {
        job->tick->stop();
        job->tick->deleteLater();
    }
    if (job->limit) {
        job->limit->stop();
        job->limit->deleteLater();
    }
    if (job->helper) {
        // Lambda finished/errorOccurred pada helper melakukan deleteLater-nya
        // sendiri; cukup paksa mati bila masih berjalan.
        if (job->helper->state() != QProcess::NotRunning)
            job->helper->kill();
        job->helper = nullptr;
    }
    if (job->proc) {
        if (unmountIfAttached && job->attached && isPathMounted(job->mountPoint)
            && !fusermountBin().isEmpty())
            QProcess::execute(fusermountBin(), {QStringLiteral("-u"), job->mountPoint});
        retireProcess(job->proc);
        job->proc = nullptr;
    }

    QFile::remove(job->configPath);
    QFile::remove(job->askpassPath);
    QDir().rmdir(job->mountPoint);
    delete job;
}

// ---------------------------------------------------------------------------
// Unmount
// ---------------------------------------------------------------------------

void RemoteMounts::unmount(const QString &id)
{
    if (m_jobs.contains(id)) {
        destroyJob(id, true);
        emit unmounted(id);
        emit mountsChanged();
        return;
    }
    auto it = m_records.find(id);
    if (it == m_records.end() || it->removing)
        return;
    it->removing = true;
    unmountStep(id, 0);
}

void RemoteMounts::unmountStep(const QString &id, int attempt)
{
    auto it = m_records.find(id);
    if (it == m_records.end() || !it->removing)
        return;
    const QString mountPoint = it->mountPoint;
    const QString bin = fusermountBin();
    if (bin.isEmpty()) {
        unmountFinished(id);
        return;
    }

    QStringList args;
    if (attempt >= 3)
        args << QStringLiteral("-uz"); // lazy setelah percobaan normal gagal
    else
        args << QStringLiteral("-u");
    if (attempt >= 4 && it->proc && it->proc->state() != QProcess::NotRunning)
        it->proc->terminate();
    if (attempt >= 5 && it->proc && it->proc->state() != QProcess::NotRunning)
        it->proc->kill();

    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, id, attempt, p](int, QProcess::ExitStatus) {
        p->deleteLater();
        auto it = m_records.find(id);
        if (it == m_records.end() || !it->removing)
            return;
        if (!isPathMounted(it->mountPoint)) {
            unmountFinished(id);
            return;
        }
        if (attempt >= 6) {
            unmountFinished(id); // menyerah; proses mount sudah dimatikan
            return;
        }
        const int next = attempt + 1;
        QTimer::singleShot(next >= 4 ? 400 : 250, this, [this, id, next] {
            unmountStep(id, next);
        });
    });
    connect(p, &QProcess::errorOccurred, this, [this, id, p](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart)
            return;
        p->deleteLater();
        if (m_records.contains(id))
            unmountFinished(id);
    });
    p->start(bin, args);
}

void RemoteMounts::unmountFinished(const QString &id)
{
    finalizeRecord(id);
    emit unmounted(id);
    emit mountsChanged();
    if (m_pendingMounts.contains(id)) {
        const Remote::Target t = m_pendingMounts.take(id);
        QTimer::singleShot(0, this, [this, t] { mount(t); });
    }
}

void RemoteMounts::finalizeRecord(const QString &id)
{
    const MountRecord rec = m_records.take(id);
    if (rec.mountPoint.isEmpty())
        return;
    if (isPathMounted(rec.mountPoint) && !fusermountBin().isEmpty())
        QProcess::execute(fusermountBin(), {QStringLiteral("-u"), rec.mountPoint});
    retireProcess(rec.proc);
    QFile::remove(rec.configPath);
    QFile::remove(rec.askpassPath);
    QDir().rmdir(rec.mountPoint);
}

// ---------------------------------------------------------------------------
// Terjemahan URL
// ---------------------------------------------------------------------------

QUrl RemoteMounts::localUrlFor(const QUrl &remoteUrl) const
{
    const QString id = Remote::idForRoot(Remote::rootUrlFor(remoteUrl));
    const auto it = m_records.constFind(id);
    if (it == m_records.constEnd() || it->removing)
        return {};

    QString p = remoteUrl.path();
    if (p.isEmpty())
        p = QStringLiteral("/");
    while (p.size() > 1 && p.endsWith(QLatin1Char('/')))
        p.chop(1);

    const QString root = it->rootPath;
    QString rel;
    if (root == QLatin1String("/"))
        rel = p;
    else if (p == root)
        rel = QStringLiteral("/");
    else if (p.startsWith(root + QLatin1Char('/')))
        rel = p.mid(root.size());
    else
        return {};

    if (rel == QLatin1String("/"))
        return QUrl::fromLocalFile(it->mountPoint);
    return QUrl::fromLocalFile(it->mountPoint + rel);
}

QUrl RemoteMounts::remoteUrlForLocalPath(const QString &localPath) const
{
    if (localPath.isEmpty())
        return {};
    const QString p = QDir::cleanPath(localPath);
    for (auto it = m_records.constBegin(); it != m_records.constEnd(); ++it) {
        const QString &mp = it->mountPoint;
        if (p != mp && !p.startsWith(mp + QLatin1Char('/')))
            continue;
        const QString rel = (p == mp) ? QString() : p.mid(mp.size());
        QUrl url = it->rootUrl;
        const QString base = it->rootPath;
        if (base == QLatin1String("/"))
            url.setPath(rel.isEmpty() ? QStringLiteral("/") : rel);
        else
            url.setPath(rel.isEmpty() ? base : base + rel);
        return url;
    }
    return {};
}

bool RemoteMounts::isRemoteLocalPath(const QString &localPath) const
{
    if (localPath.isEmpty())
        return false;
    const QString p = QDir::cleanPath(localPath);
    for (auto it = m_records.constBegin(); it != m_records.constEnd(); ++it) {
        const QString &mp = it->mountPoint;
        if (p == mp || p.startsWith(mp + QLatin1Char('/')))
            return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Kredensial sesi
// ---------------------------------------------------------------------------

void RemoteMounts::setPassword(const QString &id, const QString &password)
{
    if (password.isEmpty())
        m_passwords.remove(id);
    else
        m_passwords.insert(id, password);
}

QString RemoteMounts::password(const QString &id) const
{
    return m_passwords.value(id);
}

// ---------------------------------------------------------------------------
// Bookmark
// ---------------------------------------------------------------------------

QList<RemoteMounts::Bookmark> RemoteMounts::bookmarks() const
{
    return m_bookmarks;
}

bool RemoteMounts::hasBookmark(const QString &id) const
{
    for (const Bookmark &b : m_bookmarks) {
        if (b.target.id() == id)
            return true;
    }
    return false;
}

void RemoteMounts::addBookmark(const Remote::Target &target)
{
    if (!target.isValid())
        return;
    const QString id = target.id();
    Remote::Target stored = target;
    stored.password.clear(); // password tidak pernah disimpan
    const Bookmark bm { stored,
        stored.label.isEmpty() ? stored.displayName() : stored.label };
    for (int i = 0; i < m_bookmarks.size(); ++i) {
        if (m_bookmarks.at(i).target.id() == id) {
            m_bookmarks[i] = bm;
            saveBookmarks();
            emit bookmarksChanged();
            return;
        }
    }
    m_bookmarks.append(bm);
    saveBookmarks();
    emit bookmarksChanged();
}

void RemoteMounts::removeBookmark(const QString &id)
{
    const int before = m_bookmarks.size();
    m_bookmarks.erase(std::remove_if(m_bookmarks.begin(), m_bookmarks.end(),
        [&id](const Bookmark &b) { return b.target.id() == id; }),
        m_bookmarks.end());
    if (m_bookmarks.size() == before)
        return;
    saveBookmarks();
    emit bookmarksChanged();
}

void RemoteMounts::loadBookmarks()
{
    QSettings s(QStringLiteral("BEE"), QStringLiteral("Hive"));
    const int n = s.beginReadArray(QStringLiteral("remoteServers"));
    for (int i = 0; i < n; ++i) {
        s.setArrayIndex(i);
        const QString address = s.value(QStringLiteral("address")).toString();
        Remote::Target t;
        QString error;
        if (!Remote::parseAddress(address, Remote::Protocol::Sftp, &t, &error))
            continue;
        t.sshKey = s.value(QStringLiteral("key")).toString();
        t.label = s.value(QStringLiteral("label")).toString();
        Bookmark bm;
        bm.target = t;
        bm.label = t.label.isEmpty() ? t.displayName() : t.label;
        m_bookmarks.append(bm);
    }
    s.endArray();
}

void RemoteMounts::saveBookmarks() const
{
    QSettings s(QStringLiteral("BEE"), QStringLiteral("Hive"));
    s.beginWriteArray(QStringLiteral("remoteServers"), m_bookmarks.size());
    for (int i = 0; i < m_bookmarks.size(); ++i) {
        const Bookmark &bm = m_bookmarks.at(i);
        s.setArrayIndex(i);
        s.setValue(QStringLiteral("address"), bm.target.address());
        s.setValue(QStringLiteral("key"), bm.target.sshKey);
        s.setValue(QStringLiteral("label"), bm.label);
    }
    s.endArray();
}

// ---------------------------------------------------------------------------
// Utilitas & shutdown
// ---------------------------------------------------------------------------

QString RemoteMounts::baseDir() const
{
    return m_baseDir;
}

QString RemoteMounts::mountPointForTarget(const Remote::Target &target) const
{
    const QString id = target.id();
    QString s;
    s.reserve(id.size() + 12);
    for (const QChar c : id) {
        if (c.isLetterOrNumber() || c == QLatin1Char('-')
            || c == QLatin1Char('_') || c == QLatin1Char('.'))
            s += c;
        else
            s += QLatin1Char('_');
    }
    if (s.size() > 80)
        s.truncate(80);
    const QString hash = QString::fromLatin1(
        QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha1)
            .toHex().left(8));
    return baseDir() + QLatin1Char('/') + s + QLatin1Char('_') + hash;
}

void RemoteMounts::cleanupStale(const QString &runtimeDir)
{
    QDir dir(runtimeDir);
    const QStringList entries = dir.entryList({QStringLiteral("hive-remote-*")},
                                              QDir::Dirs | QDir::NoDotAndDotDot);
    const qint64 myPid = QCoreApplication::applicationPid();
    const QString bin = fusermountBin();
    for (const QString &entry : entries) {
        bool ok = false;
        const qint64 pid = entry.mid(QStringLiteral("hive-remote-").size())
                               .toLongLong(&ok);
        if (!ok || pid == myPid)
            continue;
        if (QFile::exists(QStringLiteral("/proc/%1").arg(pid)))
            continue; // instance lain masih berjalan
        const QString path = runtimeDir + QLatin1Char('/') + entry;
        for (const QString &line : procMountLines()) {
            const QStringList parts = line.split(QLatin1Char(' '));
            if (parts.size() >= 2
                && (parts.at(1) == path
                    || parts.at(1).startsWith(path + QLatin1Char('/')))) {
                if (!bin.isEmpty())
                    QProcess::execute(bin, {QStringLiteral("-u"), parts.at(1)});
            }
        }
        QDir(path).removeRecursively();
    }
}

void RemoteMounts::shutdown()
{
    // Proses yang sedang berjalan dimatikan lebih dulu agar tidak ada
    // peringatan QProcess saat objek dibuang.
    for (Job *job : std::as_const(m_jobs)) {
        if (job->proc) {
            job->proc->disconnect(this);
            if (job->proc->state() != QProcess::NotRunning) {
                job->proc->terminate();
                job->proc->waitForFinished(400);
            }
        }
        if (job->helper) {
            job->helper->disconnect(this);
            if (job->helper->state() != QProcess::NotRunning) {
                job->helper->kill();
                job->helper->waitForFinished(200);
            }
        }
    }
    const QStringList jobIds = m_jobs.keys();
    for (const QString &id : jobIds)
        destroyJob(id, true);

    const QList<QProcess *> dying = m_dying.values();
    for (QProcess *proc : dying) {
        proc->disconnect(this);
        if (proc->state() != QProcess::NotRunning) {
            proc->terminate();
            if (!proc->waitForFinished(500)) {
                proc->kill();
                proc->waitForFinished(500);
            }
        }
        m_dying.remove(proc);
        proc->deleteLater();
    }

    const QStringList recordIds = m_records.keys();
    for (const QString &id : recordIds) {
        const MountRecord rec = m_records.take(id);
        if (!rec.mountPoint.isEmpty() && isPathMounted(rec.mountPoint)
            && !fusermountBin().isEmpty())
            QProcess::execute(fusermountBin(), {QStringLiteral("-u"), rec.mountPoint});
        if (rec.proc) {
            rec.proc->disconnect(this);
            if (rec.proc->state() != QProcess::NotRunning) {
                rec.proc->terminate();
                rec.proc->waitForFinished(400);
            }
            rec.proc->deleteLater();
        }

        QFile::remove(rec.configPath);
        QFile::remove(rec.askpassPath);
        QDir().rmdir(rec.mountPoint);
    }
    m_records.clear();
    m_pendingMounts.clear();
    m_passwords.clear();
}
