#pragma once

#include "hivedialog.h"

#include <QFileInfo>
#include <QUrl>

class QCheckBox;
class QDateTime;
class QLabel;
class QTabWidget;

// Native-looking file properties dialog with the same tabbed layout used by
// Dolphin: General, Permissions, Open With and Details.
class PropertiesDialog : public HiveDialog
{
    Q_OBJECT

public:
    explicit PropertiesDialog(const QUrl &url, QWidget *parent = nullptr);
    explicit PropertiesDialog(const QString &localPath, QWidget *parent = nullptr);

    // Convenience helpers for the context menu and Alt+Enter shortcut.
    static void showFor(const QUrl &url, QWidget *parent = nullptr);
    static void showForPath(const QString &localPath, QWidget *parent = nullptr);

private:
    void init(const QUrl &url, const QString &localPath);
    void buildUi();
    QWidget *createGeneralTab();
    QWidget *createPermissionsTab();
    QWidget *createOpenWithTab();
    QWidget *createDetailsTab();
    void applyChanges();

    QString displayName() const;
    QString kindText() const;
    QString sizeText() const;
    QString volumeText() const;
    QString formatDate(const QDateTime &value) const;
    QString permissionString() const;

    QUrl m_url;
    QString m_path;
    QFileInfo m_info;
    bool m_local = false;

    QLabel *m_icon = nullptr;
    QLabel *m_name = nullptr;
    QLabel *m_kind = nullptr;
    QCheckBox *m_readOnly = nullptr;
    QCheckBox *m_hidden = nullptr;
    QCheckBox *m_permissionChecks[9] = {};
    bool m_permissionsDirty = false;
};
