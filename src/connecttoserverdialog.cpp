#include "connecttoserverdialog.h"
#include "remotemounts.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStyle>
#include <QVBoxLayout>

namespace {

int indexFromProtocol(Remote::Protocol p)
{
    switch (p) {
    case Remote::Protocol::Sftp: return 0;
    case Remote::Protocol::Smb: return 1;
    case Remote::Protocol::Ftp: return 2;
    case Remote::Protocol::Ftps: return 3;
    case Remote::Protocol::Dav: return 4;
    case Remote::Protocol::Davs: return 5;
    }
    return 0;
}

Remote::Protocol protocolFromIndex(int index)
{
    switch (index) {
    case 1: return Remote::Protocol::Smb;
    case 2: return Remote::Protocol::Ftp;
    case 3: return Remote::Protocol::Ftps;
    case 4: return Remote::Protocol::Dav;
    case 5: return Remote::Protocol::Davs;
    default: return Remote::Protocol::Sftp;
    }
}

void repolish(QWidget *w)
{
    w->style()->unpolish(w);
    w->style()->polish(w);
}

// Field input form: nama objek untuk aksesibilitas/pengujian, properti
// hiveField sebagai kunci gaya di theme.cpp.
void styleField(QWidget *w, const QString &objectName)
{
    w->setObjectName(objectName);
    w->setProperty("hiveField", true);
}

} // namespace

ConnectToServerDialog::ConnectToServerDialog(QWidget *parent)
    : HiveDialog(parent)
{
    setTitle(tr("Connect to Server"));

    QVBoxLayout *content = contentLayout();
    content->setContentsMargins(24, 16, 24, 16);
    content->setSpacing(10);

    auto *form = new QVBoxLayout;
    form->setSpacing(8);

    const auto addRow = [this, &form](const QString &label, QWidget *field) {
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        auto *lbl = new QLabel(label, this);
        lbl->setObjectName(QStringLiteral("hiveFormLabel"));
        lbl->setFixedWidth(96);
        lbl->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        row->addWidget(lbl);
        row->addWidget(field, 1);
        form->addLayout(row);
        return row;
    };

    // Alamat server: cukup nama host (atau user@host / URL lengkap).
    m_address = new QLineEdit(this);
    styleField(m_address, QStringLiteral("serverAddress"));
    m_address->setPlaceholderText(tr("hostname or user@hostname"));
    addRow(tr("Server"), m_address);

    m_hint = new QLabel(this);
    m_hint->setObjectName(QStringLiteral("hiveFormHint"));
    m_hint->setProperty("hiveFieldNote", true);
    m_hint->setWordWrap(true);
    {
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        row->addSpacing(104);
        row->addWidget(m_hint, 1);
        form->addLayout(row);
    }

    // Protokol + port dalam satu baris.
    m_protocol = new QComboBox(this);
    styleField(m_protocol, QStringLiteral("serverProtocol"));
    for (Remote::Protocol p : { Remote::Protocol::Sftp, Remote::Protocol::Smb,
                                Remote::Protocol::Ftp, Remote::Protocol::Ftps,
                                Remote::Protocol::Dav, Remote::Protocol::Davs }) {
        m_protocol->addItem(Remote::protocolLabel(p),
                            QIcon::fromTheme(Remote::protocolIcon(p)));
    }
    m_port = new QSpinBox(this);
    styleField(m_port, QStringLiteral("serverPort"));
    m_port->setRange(1, 65535);
    m_port->setValue(Remote::defaultPort(Remote::Protocol::Sftp));
    m_port->setFixedWidth(84);
    {
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        auto *lbl = new QLabel(tr("Protocol"), this);
        lbl->setObjectName(QStringLiteral("hiveFormLabel"));
        lbl->setFixedWidth(96);
        lbl->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        row->addWidget(lbl);
        row->addWidget(m_protocol, 1);
        auto *portLabel = new QLabel(tr("Port"), this);
        portLabel->setObjectName(QStringLiteral("hiveFormLabel"));
        row->addWidget(portLabel);
        row->addWidget(m_port);
        form->addLayout(row);
    }

    m_user = new QLineEdit(this);
    styleField(m_user, QStringLiteral("serverUser"));
    m_user->setPlaceholderText(tr("Default username"));
    addRow(tr("Username"), m_user);

    m_password = new QLineEdit(this);
    styleField(m_password, QStringLiteral("serverPassword"));
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(tr("Password (kept for this session only)"));
    addRow(tr("Password"), m_password);

    // Baris kunci SSH: hanya untuk SFTP.
    {
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        auto *lbl = new QLabel(tr("SSH Key"), this);
        lbl->setObjectName(QStringLiteral("hiveFormLabel"));
        lbl->setFixedWidth(96);
        lbl->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        row->addWidget(lbl);
        m_key = new QLineEdit(this);
        styleField(m_key, QStringLiteral("serverKey"));
        m_key->setPlaceholderText(tr("~/.ssh/id_ed25519 (optional)"));
        row->addWidget(m_key, 1);
        auto *browse = new QPushButton(tr("Browse…"), this);
        browse->setObjectName(QStringLiteral("hivePillButton"));
        row->addWidget(browse);
        m_keyRow = new QWidget(this);
        m_keyRow->setLayout(row);
        form->addWidget(m_keyRow);
        connect(browse, &QPushButton::clicked, this,
                &ConnectToServerDialog::onBrowseKey);
    }

    m_remember = new QCheckBox(tr("Remember this server in Locations"), this);
    m_remember->setObjectName(QStringLiteral("hiveRemember"));
    m_remember->setChecked(true);
    {
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        row->addSpacing(104);
        row->addWidget(m_remember);
        row->addStretch(1);
        form->addLayout(row);
    }

    m_note = new QLabel(this);
    m_note->setObjectName(QStringLiteral("connectionNote"));
    m_note->setProperty("hiveFieldNote", true);
    m_note->setWordWrap(true);
    m_note->setVisible(false);
    form->addWidget(m_note);

    form->addStretch(1);
    content->addLayout(form);

    m_buttonBox = new QDialogButtonBox(this);
    m_buttonBox->setObjectName(QStringLiteral("hiveDialogButtons"));
    m_connectButton = m_buttonBox->addButton(tr("Connect"),
                                              QDialogButtonBox::AcceptRole);
    m_buttonBox->addButton(QDialogButtonBox::Cancel);
    m_connectButton->setDefault(true);
    m_connectButton->setFocus();
    auto *buttonsRow = new QHBoxLayout;
    buttonsRow->addStretch(1);
    buttonsRow->addWidget(m_buttonBox);
    content->addLayout(buttonsRow);

    connect(m_buttonBox, &QDialogButtonBox::accepted,
            this, &ConnectToServerDialog::onConnect);
    connect(m_buttonBox, &QDialogButtonBox::rejected,
            this, &QDialog::reject);
    connect(m_protocol, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &ConnectToServerDialog::onProtocolChanged);
    connect(m_address, &QLineEdit::textEdited,
            this, &ConnectToServerDialog::onAddressEdited);

    onProtocolChanged(m_protocol->currentIndex());

    m_address->setFocus();
    m_address->selectAll();

    // Pantau hasil penyambungan dari RemoteMounts.
    auto *mounts = RemoteMounts::instance();
    connect(mounts, &RemoteMounts::mountReady, this,
            [this](const QString &id, const QString &) {
                if (!m_connecting || m_pending.id() != id)
                    return;
                m_connecting = false;
                if (m_remember->isChecked())
                    RemoteMounts::instance()->addBookmark(m_pending);
                const Remote::Target ready = m_pending;
                accept();
                emit connected(ready);
            });
    connect(mounts, &RemoteMounts::mountFailed, this,
            [this](const QString &id, const QString &error) {
                if (!m_connecting || m_pending.id() != id)
                    return;
                m_connecting = false;
                setConnecting(false);
                showNote(error, true);
            });
}

void ConnectToServerDialog::setTarget(const Remote::Target &target)
{
    m_protocol->setCurrentIndex(indexFromProtocol(target.protocol));
    m_address->setText(target.address());
    m_port->setValue(target.effectivePort());
    m_user->setText(target.user);
    m_key->setText(target.sshKey);
    QString password = target.password;
    if (password.isEmpty())
        password = RemoteMounts::instance()->password(target.id());
    m_password->setText(password);
    m_remember->setChecked(true);
    showNote(QString(), false);
}

void ConnectToServerDialog::showError(const QString &message)
{
    showNote(message, true);
}

void ConnectToServerDialog::done(int result)
{
    if (m_connecting) {
        m_connecting = false;
        // Batalkan percobaan yang sedang berjalan.
        RemoteMounts::instance()->unmount(m_pending.id());
    }
    HiveDialog::done(result);
}

void ConnectToServerDialog::onProtocolChanged(int index)
{
    const Remote::Protocol p = protocolFromIndex(index);
    if (p == Remote::Protocol::Sftp) {
        m_address->setPlaceholderText(tr("hostname or user@hostname"));
        m_hint->setText(tr("Connect via SSH. Enter a host name; add username/password or an SSH key if needed."));
    } else if (p == Remote::Protocol::Smb) {
        m_address->setPlaceholderText(Remote::addressPlaceholder(p));
        m_hint->setText(tr("Enter the server and share name, for example: smb://server/share"));
    } else {
        m_address->setPlaceholderText(Remote::addressPlaceholder(p));
        m_hint->setText(QString());
    }
    m_hint->setVisible(!m_hint->text().isEmpty());
    m_keyRow->setVisible(p == Remote::Protocol::Sftp);

    const QString text = m_address->text().trimmed();
    Remote::Target t;
    if (text.isEmpty() || !Remote::parseAddress(text, p, &t, nullptr)) {
        m_port->setValue(Remote::defaultPort(p));
        return;
    }
    // Pertahankan host/user/path; port eksplisit ikut, selain itu default baru.
    const int explicitPort = t.port;
    t.protocol = p;
    if (explicitPort <= 0)
        t.port = Remote::defaultPort(p);
    if (m_address->text() != t.address())
        m_address->setText(t.address());
    m_port->setValue(t.port > 0 ? t.port : Remote::defaultPort(p));
    if (!t.user.isEmpty() && m_user->text().isEmpty())
        m_user->setText(t.user);
}

void ConnectToServerDialog::onAddressEdited(const QString &text)
{
    const Remote::Protocol fallback = protocolFromIndex(m_protocol->currentIndex());
    Remote::Target t;
    if (!Remote::parseAddress(text, fallback, &t, nullptr))
        return;
    const int idx = indexFromProtocol(t.protocol);
    if (idx != m_protocol->currentIndex()) {
        // onProtocolChanged akan menyelaraskan alamat dan port.
        m_protocol->setCurrentIndex(idx);
        return;
    }
    if (t.port > 0 && m_port->value() != t.port)
        m_port->setValue(t.port);
    if (!t.user.isEmpty() && m_user->text().isEmpty())
        m_user->setText(t.user);
}

void ConnectToServerDialog::onBrowseKey()
{
    const QString start = m_key->text().isEmpty()
        ? QDir::homePath() + QStringLiteral("/.ssh")
        : m_key->text();
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Select SSH Key"), start,
        tr("Key files (*.pem *.key);;All files (*)"));
    if (!path.isEmpty())
        m_key->setText(path);
}

Remote::Target ConnectToServerDialog::buildTarget(QString *error) const
{
    const Remote::Protocol fallback = protocolFromIndex(m_protocol->currentIndex());
    Remote::Target t;
    if (!Remote::parseAddress(m_address->text(), fallback, &t, error))
        return {};

    if (!m_user->text().trimmed().isEmpty())
        t.user = m_user->text().trimmed();
    if (m_port->value() > 0)
        t.port = m_port->value();
    t.password = m_password->text();
    if (t.protocol == Remote::Protocol::Sftp)
        t.sshKey = m_key->text().trimmed();
    return t;
}

void ConnectToServerDialog::onConnect()
{
    if (m_connecting)
        return;
    QString error;
    const Remote::Target t = buildTarget(&error);
    if (!t.isValid()) {
        showNote(error.isEmpty() ? tr("The server address is not valid.") : error, true);
        return;
    }
    if (t.protocol == Remote::Protocol::Smb
        && t.rootUrl().path() == QLatin1String("/")) {
        showNote(tr("Enter a share, for example smb://server/share."), true);
        return;
    }

    m_pending = t;
    m_connecting = true;
    setConnecting(true);
    showNote(tr("Connecting to %1…").arg(t.displayName()), false);

    RemoteMounts::instance()->setPassword(t.id(), t.password);
    RemoteMounts::instance()->mount(t);
}

void ConnectToServerDialog::setConnecting(bool connecting)
{
    m_address->setEnabled(!connecting);
    m_protocol->setEnabled(!connecting);
    m_port->setEnabled(!connecting);
    m_user->setEnabled(!connecting);
    m_password->setEnabled(!connecting);
    m_key->setEnabled(!connecting);
    m_remember->setEnabled(!connecting);
    m_connectButton->setEnabled(!connecting);
}

void ConnectToServerDialog::showNote(const QString &message, bool error)
{
    m_note->setProperty("error", error);
    m_note->setText(message);
    repolish(m_note);
    m_note->setVisible(!message.isEmpty());
}
