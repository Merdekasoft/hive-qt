#include "singleinstance.h"

#include <QDebug>
#include <QLocalServer>
#include <QLocalSocket>

#include <unistd.h>

SingleInstance::SingleInstance(QObject *parent)
    : QObject(parent)
{
}

QString SingleInstance::socketName()
{
    // Per pengguna, agar sesi pengguna berbeda tidak saling menutup server.
    return QStringLiteral("org.bee.hive.qt.instance-%1")
        .arg(static_cast<qulonglong>(::getuid()));
}

QString SingleInstance::takePending()
{
    const QString pending = m_pending;
    m_pending.clear();
    return pending;
}

bool SingleInstance::start(const QString &payload)
{
    const bool debug = qEnvironmentVariableIsSet("HIVE_DEBUG_STARTUP");
    const QString name = socketName();

    // Coba hubungi instance yang sudah ada lebih dulu.
    QLocalSocket probe;
    probe.connectToServer(name);
    if (probe.waitForConnected(300)) {
        if (debug)
            qInfo().noquote() << "hive single-instance: forwarding to existing" << name;
        const QByteArray data = payload.toUtf8();
        if (!data.isEmpty())
            probe.write(data.constData(), data.size());
        probe.flush();
        probe.waitForBytesWritten(500);
        probe.disconnectFromServer();
        return false;
    }
    if (debug)
        qInfo().noquote() << "hive single-instance: no live server at" << name
                          << "(" << probe.errorString() << ")";

    // Tidak ada instance (atau socket basi): bersihkan lalu jadi instance utama.
    QLocalServer::removeServer(name);

    m_server = new QLocalServer(this);
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    if (!m_server->listen(name)) {
        if (debug)
            qInfo().noquote() << "hive single-instance: listen failed, running standalone:"
                              << m_server->errorString();
        // Tetap jalankan aplikasi meski IPC gagal; perilakunya seperti versi
        // tanpa single instance, bukan kegagalan fatal.
        return true;
    }
    if (debug)
        qInfo().noquote() << "hive single-instance: primary server at"
                          << m_server->fullServerName();

    connect(m_server, &QLocalServer::newConnection, this, &SingleInstance::handleConnection);
    return true;
}

void SingleInstance::handleConnection()
{
    while (QLocalSocket *socket = m_server->nextPendingConnection()) {
        auto *buffer = new QByteArray;
        connect(socket, &QLocalSocket::readyRead, socket, [socket, buffer]() {
            buffer->append(socket->readAll());
        });
        connect(socket, &QLocalSocket::disconnected, this, [this, socket, buffer]() {
            buffer->append(socket->readAll());
            const QString payload = QString::fromUtf8(*buffer);
            delete buffer;
            socket->deleteLater();

            // Permintaan terbaru menang; payload lama tidak perlu diantre.
            m_pending = payload;
            emit activated(payload);
        });
    }
}
