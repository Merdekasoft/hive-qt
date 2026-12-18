#pragma once

#include "hivedialog.h"
#include "remote.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QDialogButtonBox;

// Dialog "Connect to Server": alamat/URL, pemilih protokol cepat, port,
// username, password atau kunci SSH, serta opsi menyimpan bookmark.
// Sinyal connected dikirim setelah mount benar-benar siap, lalu dialog
// menutup dirinya; kegagalan ditampilkan sebagai pesan inline.
class ConnectToServerDialog : public HiveDialog
{
    Q_OBJECT

public:
    explicit ConnectToServerDialog(QWidget *parent = nullptr);

    // Isi kolom dari target (mis. saat membuka ulang dari baris tersimpan).
    void setTarget(const Remote::Target &target);
    // Tampilkan galat penyambungan secara inline (tanpa memulai percobaan baru).
    void showError(const QString &message);

signals:
    void connected(const Remote::Target &target);

protected:
    void done(int result) override;

private slots:
    void onProtocolChanged(int index);
    void onAddressEdited(const QString &text);
    void onBrowseKey();
    void onConnect();

private:
    Remote::Target buildTarget(QString *error) const;
    void setConnecting(bool connecting);
    void showNote(const QString &message, bool error);

    QComboBox *m_protocol = nullptr;
    QLineEdit *m_address = nullptr;
    QSpinBox *m_port = nullptr;
    QLineEdit *m_user = nullptr;
    QLineEdit *m_password = nullptr;
    QLineEdit *m_key = nullptr;
    QWidget *m_keyRow = nullptr;
    QCheckBox *m_remember = nullptr;
    QLabel *m_hint = nullptr;
    QLabel *m_note = nullptr;
    QDialogButtonBox *m_buttonBox = nullptr;
    QPushButton *m_connectButton = nullptr;
    Remote::Target m_pending;
    bool m_connecting = false;
};
