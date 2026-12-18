#pragma once

#include <QObject>
#include <QString>

class QLocalServer;

// Satu instance Hive per pengguna. Instance kedua mengirim payload (argumen
// pembuka) ke instance pertama lalu keluar, sehingga klik ikon berulang tidak
// menumpuk jendela identik.
class SingleInstance : public QObject
{
    Q_OBJECT

public:
    explicit SingleInstance(QObject *parent = nullptr);

    // Mengembalikan true bila proses ini menjadi instance utama. Bila instance
    // lain sudah berjalan, payload dikirim ke sana dan false dikembalikan.
    bool start(const QString &payload);

    // Payload yang tiba sebelum penerima (MainWindow) siap.
    bool hasPending() const { return !m_pending.isEmpty(); }
    QString takePending();

    static QString socketName();

signals:
    void activated(const QString &payload);

private:
    void handleConnection();

    QLocalServer *m_server = nullptr;
    QString m_pending;
};
