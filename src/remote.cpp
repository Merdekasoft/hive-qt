#include "remote.h"

#include <QObject>
#include <QStringList>

namespace Remote {

namespace {

QString normalizeScheme(const QString &scheme)
{
    return schemeAlias(scheme.toLower());
}

// Path akar untuk SMB adalah share pertama ("smb://host/share/sub" -> "/share").
QString rootPathFor(const QString &scheme, const QString &path)
{
    QString clean = path.isEmpty() ? QStringLiteral("/") : path;
    if (!clean.startsWith(QLatin1Char('/')))
        clean.prepend(QLatin1Char('/'));
    while (clean.size() > 1 && clean.endsWith(QLatin1Char('/')))
        clean.chop(1);

    if (scheme != QLatin1String("smb"))
        return QStringLiteral("/");

    const QStringList parts = clean.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return QStringLiteral("/");
    return QLatin1Char('/') + parts.first();
}

QString normalizedPath(const QString &path)
{
    QString clean = path.trimmed();
    if (clean.isEmpty())
        return QStringLiteral("/");
    if (!clean.startsWith(QLatin1Char('/')))
        clean.prepend(QLatin1Char('/'));
    while (clean.size() > 1 && clean.endsWith(QLatin1Char('/')))
        clean.chop(1);
    return clean;
}

} // namespace

QString schemeFor(Protocol protocol)
{
    switch (protocol) {
    case Protocol::Sftp: return QStringLiteral("sftp");
    case Protocol::Smb: return QStringLiteral("smb");
    case Protocol::Ftp: return QStringLiteral("ftp");
    case Protocol::Ftps: return QStringLiteral("ftps");
    case Protocol::Dav: return QStringLiteral("dav");
    case Protocol::Davs: return QStringLiteral("davs");
    }
    return QStringLiteral("sftp");
}

QString schemeAlias(const QString &scheme)
{
    const QString s = scheme.toLower();
    if (s == QLatin1String("ssh")) return QStringLiteral("sftp");
    if (s == QLatin1String("webdav")) return QStringLiteral("dav");
    if (s == QLatin1String("webdav+ssl")) return QStringLiteral("davs");
    return s;
}

Protocol protocolForScheme(const QString &scheme, bool *ok)
{
    const QString s = normalizeScheme(scheme);
    Protocol protocol = Protocol::Sftp;
    bool found = true;
    if (s == QLatin1String("sftp")) protocol = Protocol::Sftp;
    else if (s == QLatin1String("smb")) protocol = Protocol::Smb;
    else if (s == QLatin1String("ftp")) protocol = Protocol::Ftp;
    else if (s == QLatin1String("ftps")) protocol = Protocol::Ftps;
    else if (s == QLatin1String("dav")) protocol = Protocol::Dav;
    else if (s == QLatin1String("davs")) protocol = Protocol::Davs;
    else found = false;
    if (ok)
        *ok = found;
    return protocol;
}

bool isRemoteScheme(const QString &scheme)
{
    bool ok = false;
    protocolForScheme(scheme, &ok);
    return ok;
}

namespace {

// "user@host", "host" atau "host:port" (tanpa path).
bool splitBareHost(const QString &text, QString *user, QString *host, int *port)
{
    QString rest = text.trimmed();
    if (rest.isEmpty())
        return false;

    const int at = rest.lastIndexOf(QLatin1Char('@'));
    if (at >= 0) {
        *user = rest.left(at);
        rest = rest.mid(at + 1);
    }

    // Port hanya bila di belakang titik dua terakhir dan seluruhnya digit
    // (agar "host" biasa dan IPv6 tanpa kurung tidak salah terbaca).
    const int colon = rest.lastIndexOf(QLatin1Char(':'));
    if (colon > 0 && colon < rest.size() - 1) {
        bool numeric = true;
        for (int i = colon + 1; i < rest.size(); ++i) {
            if (!rest.at(i).isDigit()) { numeric = false; break; }
        }
        if (numeric) {
            *port = rest.mid(colon + 1).toInt();
            rest = rest.left(colon);
        }
    }

    *host = rest.trimmed();
    return !host->isEmpty();
}

} // namespace

bool parseAddress(const QString &text, Protocol fallback, Target *out, QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error)
            *error = message;
        return false;
    };

    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return fail(QObject::tr("Enter a server address."));

    Target target;
    target.protocol = fallback;

    if (trimmed.contains(QLatin1String("://"))) {
        const QUrl url(trimmed);
        if (!url.isValid() || url.host().isEmpty())
            return fail(QObject::tr("The server address is not valid."));

        bool ok = false;
        const Protocol protocol = protocolForScheme(url.scheme(), &ok);
        if (!ok)
            return fail(QObject::tr("Unsupported protocol \"%1\".").arg(url.scheme()));

        target = targetFromUrl(url);
        if (out)
            *out = target;
        if (error)
            error->clear();
        return true;
    }

    // Bentuk polos: user@host[:port][/path]
    QString path = QStringLiteral("/");
    QString head = trimmed;
    const int slash = head.indexOf(QLatin1Char('/'));
    if (slash >= 0) {
        path = head.mid(slash);
        head = head.left(slash);
    }

    QString user, host;
    int port = 0;
    if (!splitBareHost(head, &user, &host, &port))
        return fail(QObject::tr("Enter a server address."));

    target.user = user;
    target.host = host;
    target.port = port > 0 ? port : 0;
    target.path = path;
    if (out)
        *out = target;
    if (error)
        error->clear();
    return true;
}

Target targetFromUrl(const QUrl &url)
{
    Target target;
    bool ok = false;
    target.protocol = protocolForScheme(url.scheme(), &ok);
    if (!ok)
        return Target();
    target.host = url.host();
    const int port = url.port(-1);
    target.port = port > 0 ? port : 0;
    target.user = url.userName();
    const QString path = url.path();
    target.path = path.isEmpty() ? QStringLiteral("/") : path;
    return target;
}

int defaultPort(Protocol protocol)
{
    switch (protocol) {
    case Protocol::Sftp: return 22;
    case Protocol::Smb: return 445;
    case Protocol::Ftp:
    case Protocol::Ftps: return 21; // FTPS memakai explicit TLS (AUTH TLS)
    case Protocol::Dav: return 80;
    case Protocol::Davs: return 443;
    }
    return 0;
}

QString protocolLabel(Protocol protocol)
{
    switch (protocol) {
    case Protocol::Sftp: return QStringLiteral("SFTP / SSH");
    case Protocol::Smb: return QStringLiteral("SMB");
    case Protocol::Ftp: return QStringLiteral("FTP");
    case Protocol::Ftps: return QStringLiteral("FTP (TLS)");
    case Protocol::Dav: return QStringLiteral("WebDAV");
    case Protocol::Davs: return QStringLiteral("WebDAV (TLS)");
    }
    return QStringLiteral("SFTP");
}

QString protocolIcon(Protocol protocol)
{
    switch (protocol) {
    case Protocol::Sftp: return QStringLiteral("network-server");
    case Protocol::Smb: return QStringLiteral("folder-network");
    case Protocol::Ftp:
    case Protocol::Ftps: return QStringLiteral("folder-remote");
    case Protocol::Dav:
    case Protocol::Davs: return QStringLiteral("folder-remote");
    }
    return QStringLiteral("folder-remote");
}

QString addressPlaceholder(Protocol protocol)
{
    switch (protocol) {
    case Protocol::Sftp: return QStringLiteral("sftp://user@host:22/path");
    case Protocol::Smb: return QStringLiteral("smb://host/share");
    case Protocol::Ftp: return QStringLiteral("ftp://host:21");
    case Protocol::Ftps: return QStringLiteral("ftps://host");
    case Protocol::Dav: return QStringLiteral("dav://host");
    case Protocol::Davs: return QStringLiteral("davs://host");
    }
    return QStringLiteral("sftp://user@host");
}

QString Target::scheme() const
{
    return schemeFor(protocol);
}

int Target::effectivePort() const
{
    return port > 0 ? port : defaultPort(protocol);
}

QString Target::displayName() const
{
    if (host.isEmpty())
        return QString();
    return user.isEmpty() ? host : user + QLatin1Char('@') + host;
}

QUrl Target::rootUrl() const
{
    QUrl url;
    url.setScheme(scheme());
    if (!user.isEmpty())
        url.setUserName(user);
    if (!host.isEmpty())
        url.setHost(host);
    if (effectivePort() != defaultPort(protocol))
        url.setPort(effectivePort());
    url.setPath(rootPathFor(scheme(), path));
    return url;
}

QUrl Target::startUrl() const
{
    QUrl url = rootUrl();
    QString wanted = normalizedPath(path);
    const QString root = rootPathFor(scheme(), path);
    if (scheme() == QLatin1String("smb")) {
        // Jangan pernah berada di luar share yang di-mount.
        if (wanted == QLatin1String("/"))
            wanted = root;
        else if (wanted != root && !wanted.startsWith(root + QLatin1Char('/')))
            wanted = root;
    }
    url.setPath(wanted);
    return url;
}

QString Target::id() const
{
    return idForRoot(rootUrl());
}

QString Target::address() const
{
    QString text = scheme() + QStringLiteral("://");
    if (!user.isEmpty())
        text += user + QLatin1Char('@');
    text += host;
    if (effectivePort() != defaultPort(protocol))
        text += QLatin1Char(':') + QString::number(effectivePort());
    const QString p = normalizedPath(path);
    if (p != QLatin1String("/"))
        text += p;
    return text;
}

bool Target::isValid() const
{
    return !host.trimmed().isEmpty();
}

QUrl rootUrlFor(const QUrl &url)
{
    QUrl root = url;
    root.setScheme(schemeAlias(url.scheme()));
    root.setQuery(QString());
    root.setFragment(QString());
    root.setPassword(QString());
    const QString path = rootPathFor(root.scheme(), url.path());
    root.setPath(path);
    return root;
}

QString idForRoot(const QUrl &root)
{
    const QString scheme = schemeAlias(root.scheme());
    bool ok = false;
    const Protocol protocol = protocolForScheme(scheme, &ok);
    const int port = root.port(ok ? defaultPort(protocol) : 0);
    QString id = scheme + QStringLiteral("://");
    if (!root.userName().isEmpty())
        id += root.userName() + QLatin1Char('@');
    id += root.host() + QLatin1Char(':') + QString::number(port);
    id += rootPathFor(scheme, root.path());
    return id;
}

bool isUnderRoot(const QUrl &url, const QUrl &root)
{
    QString u = url.toString();
    QString r = root.toString();
    while (r.endsWith(QLatin1Char('/')) && r.size() > 1)
        r.chop(1);
    while (u.endsWith(QLatin1Char('/')) && u.size() > 1)
        u.chop(1);
    return u == r || u.startsWith(r + QLatin1Char('/'));
}

} // namespace Remote
