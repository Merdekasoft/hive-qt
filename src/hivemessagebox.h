#pragma once

#include <QMessageBox>
#include <QStringList>

class QWidget;

// Message dialogs using HiveDialog instead of QMessageBox' native title bar.
class HiveMessageBox
{
public:
    using StandardButton = QMessageBox::StandardButton;
    using StandardButtons = QMessageBox::StandardButtons;

    static constexpr StandardButton Yes = QMessageBox::Yes;
    static constexpr StandardButton No = QMessageBox::No;
    static constexpr StandardButton Ok = QMessageBox::Ok;
    static constexpr StandardButton Cancel = QMessageBox::Cancel;
    static constexpr StandardButton Close = QMessageBox::Close;

    enum class ReplaceChoice { Replace, Skip, Cancel };

    // Framed by HiveDialog: warns before an operation overwrites existing files.
    static ReplaceChoice confirmReplace(QWidget *parent, const QStringList &fileNames,
                                        const QString &destination);

    static StandardButton information(QWidget *parent, const QString &title, const QString &text,
                                      StandardButtons buttons = QMessageBox::Ok,
                                      StandardButton defaultButton = QMessageBox::NoButton);
    static StandardButton warning(QWidget *parent, const QString &title, const QString &text,
                                  StandardButtons buttons = QMessageBox::Ok,
                                  StandardButton defaultButton = QMessageBox::NoButton);
    static StandardButton critical(QWidget *parent, const QString &title, const QString &text,
                                   StandardButtons buttons = QMessageBox::Ok,
                                   StandardButton defaultButton = QMessageBox::NoButton);
    static StandardButton question(QWidget *parent, const QString &title, const QString &text,
                                   StandardButtons buttons = QMessageBox::Yes | QMessageBox::No,
                                   StandardButton defaultButton = QMessageBox::NoButton);

private:
    static StandardButton show(QWidget *parent, const QString &title, const QString &text,
                               QMessageBox::Icon icon, StandardButtons buttons,
                               StandardButton defaultButton);
};
