#pragma once

#include <QMetaType>
#include <QString>
#include <QUrl>

// Protokol akses file jarak jauh yang didukung Hive, beserta utilitas parsing
// dan pembangunan URL. Modul ini murni data: tidak menyentuh proses mount.
namespace Remote {

enum class Protocol {
    Sftp,  // sftp:// (alias ssh://)
    Smb,   // smb://
    Ftp,   // ftp://
    Ftps,  // ftps://  (FTP over explicit TLS)
    Dav,   // dav://   (alias webdav://)
    Davs   // davs://  (alias webdav+ssl://)
};

struct Target {
    Protocol protocol = Protocol::Sftp;
    QString host;
    int port = 0; // 0 => pakai port bawaan protokol
    QString user;
    QString password; // sesi saja, tidak pernah disimpan ke disk
    QString sshKey;   // path kunci privat untuk SFTP
    QString path = QStringLiteral("/");
    QString label;

    QString scheme() const;
    int effectivePort() const;
    // Akar koneksi yang benar-benar di-mount (untuk SMB = root share).
    QUrl rootUrl() const;
    // Lokasi awal setelah tersambung; selalu berada di bawah rootUrl().
    QUrl startUrl() const;
    QString displayName() const;
    // Kunci stabil tanpa kredensial; dipakai tabel mount dan bookmark.
    QString id() const;
    // sftp://user@host:22/path (tanpa password).
    QString address() const;
    bool isValid() const;
};

bool isRemoteScheme(const QString &scheme);
Protocol protocolForScheme(const QString &scheme, bool *ok = nullptr);
QString schemeFor(Protocol protocol);
// ssh -> sftp, webdav -> dav, webdav+ssl -> davs; lainnya dikembalikan apa adanya.
QString schemeAlias(const QString &scheme);
int defaultPort(Protocol protocol);
QString protocolLabel(Protocol protocol);
QString protocolIcon(Protocol protocol);
QString addressPlaceholder(Protocol protocol);

// "sftp://user@host:22/path" atau bentuk polos "user@host[:port][/path]".
bool parseAddress(const QString &text, Protocol fallback, Target *out, QString *error);

// Bangun Target dari URL remote yang sudah valid (tanpa password/kunci).
Target targetFromUrl(const QUrl &url);

// Reduksi URL apa pun ke akar koneksi-nya (share root untuk SMB).
QUrl rootUrlFor(const QUrl &url);
QString idForRoot(const QUrl &root);
// true bila url berada tepat di (atau di bawah) root yang sama.
bool isUnderRoot(const QUrl &url, const QUrl &root);

} // namespace Remote

Q_DECLARE_METATYPE(Remote::Target)
