#include "propertiesdialog.h"

#include "fileoperations.h"
#include "hivemessagebox.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QListWidgetItem>
#include <QLocale>
#include <QMimeDatabase>
#include <QMimeType>
#include <QProcess>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QStyle>
#include <QTabWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace {

QLabel *propertyLabel(const QString &text)
{
    auto *label = new QLabel(text);
    label->setProperty("propertyLabel", true);
    label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    return label;
}

QLabel *propertyValue(const QString &text)
{
    auto *label = new QLabel(text);
    label->setProperty("propertyValue", true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setWordWrap(true);
    label->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    return label;
}

QWidget *propertyRow(const QString &name, const QString &value)
{
    auto *row = new QWidget;
    row->setObjectName(QStringLiteral("propertyRow"));
    row->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    auto *layout = new QGridLayout(row);
    layout->setContentsMargins(0, 8, 0, 8);
    layout->setHorizontalSpacing(18);
    layout->setVerticalSpacing(0);
    layout->setColumnStretch(1, 1);

    auto *label = propertyLabel(name);
    label->setFixedWidth(84);

    auto *valueLabel = propertyValue(value);
    valueLabel->setMinimumWidth(1);

    layout->addWidget(label, 0, 0, Qt::AlignLeft | Qt::AlignTop);
    layout->addWidget(valueLabel, 0, 1);
    return row;
}

QFrame *propertyRule()
{
    auto *rule = new QFrame;
    rule->setProperty("propertyRule", true);
    rule->setFrameShape(QFrame::NoFrame);
    rule->setFixedHeight(1);
    return rule;
}

QWidget *propertyPage()
{
    auto *page = new QWidget;
    page->setObjectName(QStringLiteral("propertyPage"));
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 16, 4, 4);
    layout->setSpacing(0);
    return page;
}

QLabel *sectionLabel(const QString &text)
{
    auto *label = new QLabel(text);
    label->setProperty("propertySection", true);
    return label;
}

QLabel *noteLabel(const QString &text)
{
    auto *label = new QLabel(text);
    label->setProperty("propertyNote", true);
    label->setWordWrap(true);
    return label;
}

} // namespace

PropertiesDialog::PropertiesDialog(const QUrl &url, QWidget *parent)
    : HiveDialog(parent)
{
    init(url, QString());
    buildUi();
}

PropertiesDialog::PropertiesDialog(const QString &localPath, QWidget *parent)
    : HiveDialog(parent)
{
    init(QUrl::fromLocalFile(localPath), localPath);
    buildUi();
}

void PropertiesDialog::showFor(const QUrl &url, QWidget *parent)
{
    auto *dialog = new PropertiesDialog(url, parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(parent ? Qt::WindowModal : Qt::ApplicationModal);
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void PropertiesDialog::showForPath(const QString &localPath, QWidget *parent)
{
    auto *dialog = new PropertiesDialog(localPath, parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowModality(parent ? Qt::WindowModal : Qt::ApplicationModal);
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void PropertiesDialog::init(const QUrl &url, const QString &localPath)
{
    m_url = url;
    m_path = localPath;

    if (m_path.isEmpty() && url.isLocalFile())
        m_path = url.toLocalFile();
    if (m_path.isEmpty())
        m_path = url.toDisplayString();

    m_local = url.isLocalFile() || (!localPath.isEmpty() && QFileInfo::exists(localPath));
    if (m_local)
        m_info.setFile(m_path);
}

QString PropertiesDialog::displayName() const
{
    if (m_local && !m_info.fileName().isEmpty())
        return m_info.fileName();
    if (!m_url.fileName().isEmpty())
        return m_url.fileName();
    return m_path;
}

QString PropertiesDialog::kindText() const
{
    if (!m_local)
        return tr("Remote file");
    return Fs::kindForFile(m_info);
}

QString PropertiesDialog::sizeText() const
{
    if (!m_local || !m_info.exists())
        return QStringLiteral("—");
    if (m_info.isDir())
        return QStringLiteral("—");
    const qint64 bytes = m_info.size();
    return tr("%1 (%2 bytes)").arg(Fs::formatSize(bytes), QLocale().toString(bytes));
}

QString PropertiesDialog::volumeText() const
{
    if (!m_local)
        return tr("Remote");

    const QString home = QDir::homePath();
    if (m_path == home || m_path.startsWith(home + QLatin1Char('/')))
        return tr("Home");

    QStorageInfo storage(m_info.absolutePath());
    storage.refresh();
    QString name = storage.displayName();
    if (name.isEmpty() || name == QLatin1String("/"))
        name = storage.name();
    if (name.isEmpty())
        return tr("File System");
    return name;
}

QString PropertiesDialog::formatDate(const QDateTime &value) const
{
    if (!value.isValid())
        return QStringLiteral("—");
    return QLocale().toString(value, QStringLiteral("dd MMM yyyy, HH:mm"));
}

QString PropertiesDialog::permissionString() const
{
    if (!m_local)
        return QStringLiteral("—");

    const QFileDevice::Permissions permissions = QFile::permissions(m_path);
    QString text;
    const auto append = [&](QFileDevice::Permission read, QFileDevice::Permission write,
                            QFileDevice::Permission execute) {
        text += permissions.testFlag(read) ? QLatin1Char('r') : QLatin1Char('-');
        text += permissions.testFlag(write) ? QLatin1Char('w') : QLatin1Char('-');
        text += permissions.testFlag(execute) ? QLatin1Char('x') : QLatin1Char('-');
    };
    append(QFileDevice::ReadOwner, QFileDevice::WriteOwner, QFileDevice::ExeOwner);
    append(QFileDevice::ReadGroup, QFileDevice::WriteGroup, QFileDevice::ExeGroup);
    append(QFileDevice::ReadOther, QFileDevice::WriteOther, QFileDevice::ExeOther);

    int mode = 0;
    if (permissions.testFlag(QFileDevice::ReadOwner)) mode |= 0400;
    if (permissions.testFlag(QFileDevice::WriteOwner)) mode |= 0200;
    if (permissions.testFlag(QFileDevice::ExeOwner)) mode |= 0100;
    if (permissions.testFlag(QFileDevice::ReadGroup)) mode |= 0040;
    if (permissions.testFlag(QFileDevice::WriteGroup)) mode |= 0020;
    if (permissions.testFlag(QFileDevice::ExeGroup)) mode |= 0010;
    if (permissions.testFlag(QFileDevice::ReadOther)) mode |= 0004;
    if (permissions.testFlag(QFileDevice::WriteOther)) mode |= 0002;
    if (permissions.testFlag(QFileDevice::ExeOther)) mode |= 0001;

    return QStringLiteral("%1 (%2)").arg(text, QString::number(mode, 8));
}

void PropertiesDialog::buildUi()
{
    setTitle(tr("Properties"));
    resize(440, 560);
    setMinimumSize(400, 500);

    auto *layout = contentLayout();
    layout->setContentsMargins(20, 16, 20, 16);
    layout->setSpacing(14);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(16);

    m_icon = new QLabel;
    m_icon->setFixedSize(48, 48);
    m_icon->setAlignment(Qt::AlignCenter);
    QIcon fileIcon;
    if (m_local)
        fileIcon = Fs::iconForEntry(m_info.isDir(), m_info.suffix(), m_url);
    if (fileIcon.isNull())
        fileIcon = QIcon::fromTheme(QStringLiteral("application-pdf"));
    if (fileIcon.isNull())
        fileIcon = QApplication::style()->standardIcon(QStyle::SP_FileIcon);
    m_icon->setPixmap(fileIcon.pixmap(44, 44));
    header->addWidget(m_icon, 0, Qt::AlignVCenter);

    auto *titleColumn = new QVBoxLayout;
    titleColumn->setContentsMargins(0, 0, 0, 0);
    titleColumn->setSpacing(3);
    m_name = new QLabel(displayName());
    m_name->setObjectName(QStringLiteral("propertyTitle"));
    m_name->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_name->setWordWrap(true);
    m_kind = new QLabel(kindText());
    m_kind->setObjectName(QStringLiteral("propertySubtitle"));
    m_kind->setTextInteractionFlags(Qt::TextSelectableByMouse);
    titleColumn->addStretch(1);
    titleColumn->addWidget(m_name);
    titleColumn->addWidget(m_kind);
    titleColumn->addStretch(1);
    header->addLayout(titleColumn, 1);
    layout->addLayout(header);

    auto *tabs = new QTabWidget;
    tabs->setObjectName(QStringLiteral("propertiesTabs"));
    tabs->setDocumentMode(true);
    tabs->setUsesScrollButtons(false);
    tabs->addTab(createGeneralTab(), tr("General"));
    tabs->addTab(createPermissionsTab(), tr("Permissions"));
    tabs->addTab(createOpenWithTab(), tr("Open With"));
    tabs->addTab(createDetailsTab(), tr("Details"));
    tabs->setCurrentIndex(0);
    layout->addWidget(tabs, 1);

    auto *buttons = new QWidget;
    buttons->setObjectName(QStringLiteral("hiveDialogButtons"));
    auto *buttonLayout = new QHBoxLayout(buttons);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    buttonLayout->setSpacing(8);
    buttonLayout->addStretch(1);

    auto *closeButton = new QPushButton(tr("Close"));
    closeButton->setDefault(true);
    closeButton->setAutoDefault(true);

    QObject::connect(closeButton, &QAbstractButton::clicked, this, [this]() {
        applyChanges();
        accept();
    });

    buttonLayout->addWidget(closeButton);
    layout->addWidget(buttons);
}

QWidget *PropertiesDialog::createGeneralTab()
{
    QWidget *page = propertyPage();
    auto *layout = qobject_cast<QVBoxLayout *>(page->layout());

    layout->addWidget(propertyRow(tr("Type"), kindText()));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Size"), sizeText()));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Location"), m_local ? m_info.absolutePath() : m_path));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Volume"), volumeText()));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Created"), formatDate(m_info.birthTime())));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Modified"), formatDate(m_info.lastModified())));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Accessed"), formatDate(m_info.lastRead())));

    layout->addSpacing(16);
    auto *checks = new QHBoxLayout;
    checks->setContentsMargins(0, 0, 0, 0);
    checks->setSpacing(24);

    m_readOnly = new QCheckBox(tr("Read-only"));
    m_readOnly->setProperty("propertyCheck", true);
    m_readOnly->setChecked(m_local && !m_info.isWritable());
    checks->addWidget(m_readOnly);

    m_hidden = new QCheckBox(tr("Hidden"));
    m_hidden->setProperty("propertyCheck", true);
    m_hidden->setChecked(m_local && m_info.isHidden());
    checks->addWidget(m_hidden);
    checks->addStretch(1);

    if (!m_local) {
        m_readOnly->setEnabled(false);
        m_hidden->setEnabled(false);
    }

    layout->addLayout(checks);
    layout->addStretch(1);
    return page;
}

QWidget *PropertiesDialog::createPermissionsTab()
{
    QWidget *page = propertyPage();
    auto *layout = qobject_cast<QVBoxLayout *>(page->layout());

    layout->addWidget(propertyRow(tr("Owner"), m_local ? m_info.owner() : QStringLiteral("—")));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Group"), m_local ? m_info.group() : QStringLiteral("—")));
    layout->addWidget(propertyRule());

    layout->addSpacing(18);
    layout->addWidget(sectionLabel(tr("Access permissions")));
    layout->addSpacing(10);

    auto *grid = new QGridLayout;
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(28);
    grid->setVerticalSpacing(8);

    const QStringList columns = {tr("Read"), tr("Write"), tr("Execute")};
    for (int column = 0; column < columns.size(); ++column) {
        auto *header = new QLabel(columns.at(column));
        header->setProperty("propertyColumnHeader", true);
        header->setAlignment(Qt::AlignCenter);
        grid->addWidget(header, 0, column + 1);
    }

    const QStringList rows = {tr("Owner"), tr("Group"), tr("Others")};
    const QFileDevice::Permission bits[3][3] = {
        {QFileDevice::ReadOwner, QFileDevice::WriteOwner, QFileDevice::ExeOwner},
        {QFileDevice::ReadGroup, QFileDevice::WriteGroup, QFileDevice::ExeGroup},
        {QFileDevice::ReadOther, QFileDevice::WriteOther, QFileDevice::ExeOther},
    };

    const QFileDevice::Permissions current = m_local ? QFile::permissions(m_path)
                                                     : QFileDevice::Permissions();
    for (int row = 0; row < rows.size(); ++row) {
        auto *label = propertyLabel(rows.at(row));
        label->setFixedWidth(84);
        grid->addWidget(label, row + 1, 0);
        for (int column = 0; column < 3; ++column) {
            auto *check = new QCheckBox;
            check->setProperty("propertyCheck", true);
            check->setChecked(m_local && current.testFlag(bits[row][column]));
            check->setEnabled(m_local);
            check->setToolTip(tr("%1: %2").arg(rows.at(row), columns.at(column)));
            m_permissionChecks[row * 3 + column] = check;
            QObject::connect(check, &QCheckBox::toggled, this, [this]() {
                m_permissionsDirty = true;
            });
            grid->addWidget(check, row + 1, column + 1, Qt::AlignCenter);
        }
    }
    layout->addLayout(grid);

    layout->addSpacing(18);
    layout->addWidget(noteLabel(tr("Permission changes are applied when you close this dialog.")));
    layout->addStretch(1);
    return page;
}

QWidget *PropertiesDialog::createOpenWithTab()
{
    QWidget *page = propertyPage();
    auto *layout = qobject_cast<QVBoxLayout *>(page->layout());

    QMimeDatabase mimeDb;
    const QMimeType mime = m_local
        ? mimeDb.mimeTypeForFile(m_info, QMimeDatabase::MatchContent)
        : mimeDb.mimeTypeForFile(displayName(), QMimeDatabase::MatchExtension);
    const QString mimeName = mime.isValid() ? mime.name() : QString();

    layout->addWidget(propertyRow(tr("MIME type"), mime.isValid() ? mime.name() : QStringLiteral("—")));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Description"),
                                  mime.isValid() && !mime.comment().isEmpty()
                                      ? mime.comment()
                                      : QStringLiteral("—")));
    layout->addWidget(propertyRule());

    layout->addSpacing(16);

    auto *listHeader = new QHBoxLayout;
    listHeader->setContentsMargins(0, 0, 0, 0);
    listHeader->setSpacing(8);
    listHeader->addWidget(sectionLabel(tr("Applications that can open this file")));
    listHeader->addStretch(1);

    auto *defaultButton = new QPushButton(tr("Set as Default"));
    defaultButton->setObjectName(QStringLiteral("hivePillButton"));
    defaultButton->setEnabled(false);
    listHeader->addWidget(defaultButton, 0, Qt::AlignVCenter);
    layout->addLayout(listHeader);
    layout->addSpacing(8);

    auto *list = new QListWidget;
    list->setObjectName(QStringLiteral("openWithList"));
    list->setIconSize(QSize(22, 22));
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setUniformItemSizes(true);
    list->setFrameShape(QFrame::NoFrame);
    list->setMinimumHeight(110);

    QString defaultDesktopId;
    if (!mimeName.isEmpty()) {
        QProcess query;
        query.start(QStringLiteral("xdg-mime"),
                    {QStringLiteral("query"), QStringLiteral("default"), mimeName});
        if (query.waitForFinished(1500))
            defaultDesktopId = QString::fromUtf8(query.readAll()).trimmed();
    }

    QStringList matchingMimeNames = mime.parentMimeTypes();
    if (!mimeName.isEmpty())
        matchingMimeNames.prepend(mimeName);

    struct DesktopApp {
        QString path;
        QString name;
        QString desktopId;
        bool isDefault = false;
    };

    QStringList appDirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    for (const QString &dir : {QStringLiteral("/usr/share/applications"),
                               QStringLiteral("/usr/local/share/applications"),
                               QStringLiteral("/var/lib/flatpak/exports/share/applications")}) {
        if (!appDirs.contains(dir))
            appDirs.append(dir);
    }

    QList<DesktopApp> apps;
    QSet<QString> seen;
    for (const QString &dir : appDirs) {
        const QFileInfoList entries = QDir(dir).entryInfoList(
            {QStringLiteral("*.desktop")}, QDir::Files | QDir::Readable);
        for (const QFileInfo &entry : entries) {
            QSettings settings(entry.absoluteFilePath(), QSettings::IniFormat);
            if (settings.value(QStringLiteral("Desktop Entry/Type")).toString()
                != QLatin1String("Application"))
                continue;
            if (settings.value(QStringLiteral("Desktop Entry/Hidden"), false).toBool())
                continue;
            if (settings.value(QStringLiteral("Desktop Entry/NoDisplay"), false).toBool())
                continue;

            const QStringList mimes = settings.value(QStringLiteral("Desktop Entry/MimeType"))
                                          .toStringList();
            bool matches = false;
            for (const QString &candidate : mimes) {
                if (matchingMimeNames.contains(candidate.trimmed())) {
                    matches = true;
                    break;
                }
            }
            if (!matches)
                continue;

            const QString name = settings.value(QStringLiteral("Desktop Entry/Name"))
                                     .toString().trimmed();
            if (name.isEmpty() || seen.contains(name))
                continue;

            DesktopApp app;
            app.path = entry.absoluteFilePath();
            app.name = name;
            app.desktopId = entry.fileName();
            app.isDefault = !defaultDesktopId.isEmpty() && app.desktopId == defaultDesktopId;
            seen.insert(name);
            apps.append(app);
        }
    }

    std::sort(apps.begin(), apps.end(), [](const DesktopApp &left, const DesktopApp &right) {
        if (left.isDefault != right.isDefault)
            return left.isDefault;
        return QString::localeAwareCompare(left.name, right.name) < 0;
    });

    auto refreshItem = [](QListWidgetItem *item, const DesktopApp &app) {
        item->setText(app.isDefault ? tr("%1  (Default)").arg(app.name) : app.name);
        QFont font = item->font();
        font.setBold(app.isDefault);
        item->setFont(font);
    };

    for (const DesktopApp &app : apps) {
        auto *item = new QListWidgetItem(list);
        QIcon icon = Fs::iconForDesktopFile(app.path);
        if (icon.isNull())
            icon = QIcon::fromTheme(QStringLiteral("application-x-executable"));
        if (icon.isNull())
            icon = QApplication::style()->standardIcon(QStyle::SP_FileIcon);
        item->setIcon(icon);
        item->setData(Qt::UserRole, app.path);
        item->setData(Qt::UserRole + 1, app.desktopId);
        item->setData(Qt::UserRole + 2, app.name);
        item->setData(Qt::UserRole + 3, app.isDefault);
        item->setToolTip(app.path);
        refreshItem(item, app);
        if (app.isDefault)
            list->setCurrentItem(item);
    }

    if (apps.isEmpty()) {
        auto *item = new QListWidgetItem(list);
        item->setText(mime.isValid()
                          ? tr("No application is registered for “%1”.").arg(mime.name())
                          : tr("No application is registered for this file."));
        item->setFlags(Qt::NoItemFlags);
    }

    layout->addWidget(list, 1);

    const auto updateDefaultButton = [list, defaultButton, mimeName]() {
        auto *item = list->currentItem();
        const bool usable = !mimeName.isEmpty() && item && (item->flags() & Qt::ItemIsEnabled);
        defaultButton->setEnabled(usable && !item->data(Qt::UserRole + 3).toBool());
    };
    QObject::connect(list, &QListWidget::itemSelectionChanged, this, updateDefaultButton);

    QObject::connect(defaultButton, &QPushButton::clicked, this,
                     [list, defaultButton, mimeName, refreshItem]() {
        auto *selected = list->currentItem();
        if (!selected)
            return;
        const QString desktopId = selected->data(Qt::UserRole + 1).toString();
        if (desktopId.isEmpty())
            return;

        QProcess setter;
        setter.start(QStringLiteral("xdg-mime"),
                     {QStringLiteral("default"), desktopId, mimeName});
        if (!setter.waitForFinished(3000) || setter.exitCode() != 0)
            return;

        for (int row = 0; row < list->count(); ++row) {
            auto *item = list->item(row);
            const bool isDefault = item == selected;
            item->setData(Qt::UserRole + 3, isDefault);
            DesktopApp app;
            app.name = item->data(Qt::UserRole + 2).toString();
            app.isDefault = isDefault;
            refreshItem(item, app);
        }
        defaultButton->setEnabled(false);
    });

    layout->addSpacing(12);
    layout->addWidget(noteLabel(
        tr("The application marked as default is used the next time this type of file is opened.")));
    return page;
}

QWidget *PropertiesDialog::createDetailsTab()
{
    QWidget *page = propertyPage();
    auto *layout = qobject_cast<QVBoxLayout *>(page->layout());

    const QMimeType mime = m_local
        ? QMimeDatabase().mimeTypeForFile(m_info, QMimeDatabase::MatchContent)
        : QMimeType();

    layout->addWidget(propertyRow(tr("Path"), m_local ? m_info.absoluteFilePath() : m_path));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("MIME type"), mime.isValid() ? mime.name() : QStringLiteral("—")));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("File system"), volumeText()));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Owner"), m_local ? m_info.owner() : QStringLiteral("—")));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Group"), m_local ? m_info.group() : QStringLiteral("—")));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Permissions"), permissionString()));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Created"), formatDate(m_info.birthTime())));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Modified"), formatDate(m_info.lastModified())));
    layout->addWidget(propertyRule());
    layout->addWidget(propertyRow(tr("Accessed"), formatDate(m_info.lastRead())));
    layout->addStretch(1);
    return page;
}

void PropertiesDialog::applyChanges()
{
    if (!m_local || m_path.isEmpty())
        return;

    const bool readOnly = !QFileInfo(m_path).isWritable();
    const bool wantReadOnly = m_readOnly && m_readOnly->isChecked();
    if (readOnly != wantReadOnly) {
        QFileDevice::Permissions permissions = QFile::permissions(m_path);
        if (wantReadOnly)
            permissions &= ~(QFileDevice::WriteOwner | QFileDevice::WriteGroup
                             | QFileDevice::WriteOther);
        else
            permissions |= QFileDevice::WriteOwner;
        if (!QFile::setPermissions(m_path, permissions))
            HiveMessageBox::warning(this, tr("Properties"),
                                    tr("Could not change the read-only state of this file."));
    }

    if (m_permissionsDirty) {
        QFileDevice::Permissions permissions = QFile::permissions(m_path);
        const QFileDevice::Permission bits[3][3] = {
            {QFileDevice::ReadOwner, QFileDevice::WriteOwner, QFileDevice::ExeOwner},
            {QFileDevice::ReadGroup, QFileDevice::WriteGroup, QFileDevice::ExeGroup},
            {QFileDevice::ReadOther, QFileDevice::WriteOther, QFileDevice::ExeOther},
        };
        for (int index = 0; index < 9; ++index) {
            auto *check = m_permissionChecks[index];
            if (!check)
                continue;
            if (check->isChecked())
                permissions |= bits[index / 3][index % 3];
            else
                permissions &= ~bits[index / 3][index % 3];
        }
        if (!QFile::setPermissions(m_path, permissions))
            HiveMessageBox::warning(this, tr("Properties"),
                                    tr("Could not change the permissions of this file."));
    }

    const QString fileName = QFileInfo(m_path).fileName();
    const bool hidden = fileName.startsWith(QLatin1Char('.'));
    const bool wantHidden = m_hidden && m_hidden->isChecked();
    if (hidden != wantHidden) {
        QString newName = fileName;
        if (wantHidden)
            newName.prepend(QLatin1Char('.'));
        else
            newName.remove(0, 1);
        const QString newPath = QFileInfo(m_path).absoluteDir().filePath(newName);
        if (!QFile::rename(m_path, newPath))
            HiveMessageBox::warning(this, tr("Properties"),
                                    tr("Could not change the hidden state of this file."));
        else {
            m_path = newPath;
            m_info.setFile(newPath);
        }
    }
}
