#include "hivemessagebox.h"
#include "hivedialog.h"

#include <QAbstractButton>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QObject>
#include <QPushButton>
#include <QPixmap>
#include <QStyle>
#include <QVBoxLayout>

namespace {
QStyle::StandardPixmap styleIcon(QMessageBox::Icon icon)
{
    switch (icon) {
    case QMessageBox::Information:
        return QStyle::SP_MessageBoxInformation;
    case QMessageBox::Warning:
        return QStyle::SP_MessageBoxWarning;
    case QMessageBox::Critical:
        return QStyle::SP_MessageBoxCritical;
    case QMessageBox::Question:
        return QStyle::SP_MessageBoxQuestion;
    default:
        return QStyle::SP_FileIcon;
    }
}
} // namespace

HiveMessageBox::ReplaceChoice HiveMessageBox::confirmReplace(QWidget *parent,
                                                              const QStringList &fileNames,
                                                              const QString &destination)
{
    enum Result { ReplaceResult = QDialog::Accepted, SkipResult = 2, CancelResult = QDialog::Rejected };

    HiveDialog dialog(parent);
    dialog.setTitle(fileNames.size() == 1 ? QObject::tr("Replace File?")
                                           : QObject::tr("Replace Files?"));
    dialog.setWindowModality(parent ? Qt::WindowModal : Qt::ApplicationModal);

    auto *row = new QHBoxLayout();
    row->setSpacing(14);

    auto *iconLabel = new QLabel();
    const QPixmap pixmap = QApplication::style()
        ->standardIcon(QStyle::SP_MessageBoxWarning).pixmap(64, 64);
    if (!pixmap.isNull()) {
        iconLabel->setPixmap(pixmap);
        iconLabel->setFixedSize(pixmap.size());
    }
    row->addWidget(iconLabel, 0, Qt::AlignTop);

    const QString text = fileNames.size() == 1
        ? QObject::tr("A file named \"%1\" already exists in \"%2\". Do you want to replace it?")
              .arg(fileNames.first(), destination)
        : QObject::tr("%n item(s) already exist in \"%1\". Do you want to replace them?",
                      nullptr, fileNames.size()).arg(destination);
    auto *message = new QLabel(text);
    message->setObjectName(QStringLiteral("hiveDialogMessage"));
    message->setWordWrap(true);
    message->setMinimumWidth(280);
    message->setTextInteractionFlags(Qt::TextSelectableByMouse);
    row->addWidget(message, 1);

    auto *buttonBox = new QDialogButtonBox();
    buttonBox->setObjectName(QStringLiteral("hiveDialogButtons"));
    auto *replaceButton =
        buttonBox->addButton(QObject::tr("Replace"), QDialogButtonBox::AcceptRole);
    replaceButton->setObjectName(QStringLiteral("replaceButton"));
    auto *skipButton =
        buttonBox->addButton(QObject::tr("Skip"), QDialogButtonBox::DestructiveRole);
    skipButton->setObjectName(QStringLiteral("skipButton"));
    auto *cancelButton = buttonBox->addButton(QDialogButtonBox::Cancel);
    cancelButton->setObjectName(QStringLiteral("cancelButton"));
    cancelButton->setText(QObject::tr("Cancel"));
    QObject::connect(replaceButton, &QAbstractButton::clicked, &dialog,
                     [&dialog]() { dialog.done(ReplaceResult); });
    QObject::connect(skipButton, &QAbstractButton::clicked, &dialog,
                     [&dialog]() { dialog.done(SkipResult); });
    QObject::connect(cancelButton, &QAbstractButton::clicked, &dialog,
                     [&dialog]() { dialog.done(CancelResult); });
    cancelButton->setDefault(true);
    cancelButton->setFocus();

    QVBoxLayout *layout = dialog.contentLayout();
    layout->setContentsMargins(20, 18, 20, 18);
    layout->addLayout(row);
    layout->addWidget(buttonBox);

    switch (dialog.exec()) {
    case ReplaceResult:
        return ReplaceChoice::Replace;
    case SkipResult:
        return ReplaceChoice::Skip;
    default:
        return ReplaceChoice::Cancel;
    }
}

QMessageBox::StandardButton HiveMessageBox::information(QWidget *parent, const QString &title,
                                                        const QString &text, StandardButtons buttons,
                                                        StandardButton defaultButton)
{
    return show(parent, title, text, QMessageBox::Information, buttons, defaultButton);
}

QMessageBox::StandardButton HiveMessageBox::warning(QWidget *parent, const QString &title,
                                                    const QString &text, StandardButtons buttons,
                                                    StandardButton defaultButton)
{
    return show(parent, title, text, QMessageBox::Warning, buttons, defaultButton);
}

QMessageBox::StandardButton HiveMessageBox::critical(QWidget *parent, const QString &title,
                                                     const QString &text, StandardButtons buttons,
                                                     StandardButton defaultButton)
{
    return show(parent, title, text, QMessageBox::Critical, buttons, defaultButton);
}

QMessageBox::StandardButton HiveMessageBox::question(QWidget *parent, const QString &title,
                                                     const QString &text, StandardButtons buttons,
                                                     StandardButton defaultButton)
{
    return show(parent, title, text, QMessageBox::Question, buttons, defaultButton);
}

QMessageBox::StandardButton HiveMessageBox::show(QWidget *parent, const QString &title,
                                                 const QString &text, QMessageBox::Icon icon,
                                                 StandardButtons buttons,
                                                 StandardButton defaultButton)
{
    HiveDialog dialog(parent);
    dialog.setTitle(title);
    dialog.setWindowModality(parent ? Qt::WindowModal : Qt::ApplicationModal);

    auto *row = new QHBoxLayout();
    row->setSpacing(14);

    auto *iconLabel = new QLabel();
    const QPixmap pixmap = QApplication::style()->standardIcon(styleIcon(icon)).pixmap(64, 64);
    if (!pixmap.isNull()) {
        iconLabel->setPixmap(pixmap);
        iconLabel->setFixedSize(pixmap.size());
    }
    row->addWidget(iconLabel, 0, Qt::AlignTop);

    auto *message = new QLabel(text);
    message->setObjectName(QStringLiteral("hiveDialogMessage"));
    message->setWordWrap(true);
    message->setMinimumWidth(280);
    message->setTextInteractionFlags(Qt::TextSelectableByMouse);
    row->addWidget(message, 1);

    const auto boxButtons =
        static_cast<QDialogButtonBox::StandardButtons>(static_cast<int>(buttons));
    auto *buttonBox = new QDialogButtonBox(boxButtons);
    buttonBox->setObjectName(QStringLiteral("hiveDialogButtons"));
    for (QAbstractButton *button : buttonBox->buttons()) {
        const StandardButton standard =
            static_cast<StandardButton>(static_cast<int>(buttonBox->standardButton(button)));
        QObject::connect(button, &QAbstractButton::clicked, &dialog, [&dialog, standard]() {
            dialog.done(standard);
        });
    }
    const auto defaultBoxButton =
        static_cast<QDialogButtonBox::StandardButton>(static_cast<int>(defaultButton));
    if (defaultButton != QMessageBox::NoButton && buttonBox->button(defaultBoxButton)) {
        buttonBox->button(defaultBoxButton)->setDefault(true);
        buttonBox->button(defaultBoxButton)->setFocus();
    }

    QVBoxLayout *layout = dialog.contentLayout();
    layout->setContentsMargins(20, 18, 20, 18);
    layout->addLayout(row);
    layout->addWidget(buttonBox);

    const int result = dialog.exec();
    if (result != QDialog::Rejected)
        return static_cast<StandardButton>(result);

    for (StandardButton candidate : {QMessageBox::Cancel, QMessageBox::No, QMessageBox::Close,
                                     QMessageBox::Ok}) {
        if (static_cast<int>(buttons) & static_cast<int>(candidate))
            return candidate;
    }
    return defaultButton != QMessageBox::NoButton ? defaultButton : QMessageBox::Cancel;
}
