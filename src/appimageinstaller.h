#pragma once

#include "hivedialog.h"

#include <QPixmap>
#include <QUrl>

class QSequentialAnimationGroup;
class QLabel;
class QTimer;
class AppImageTargetFolder;

class AppImageInstallerDialog : public HiveDialog
{
    Q_OBJECT

public:
    explicit AppImageInstallerDialog(const QUrl &appImageUrl, QWidget *parent = nullptr);

signals:
    void installed(const QString &appName, const QString &destPath);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void startInstall();
    void animateTo(const QPointF &target, bool installAfter);
    void absorbThenInstall();
    void performInstall();
    void resetDragItem();
    void hideArrow();
    void restoreArrow();

    QUrl m_url;
    QWidget *m_stage = nullptr;
    QWidget *m_dragItem = nullptr;
    QWidget *m_targetBox = nullptr;
    QLabel *m_arrow = nullptr;
    QSequentialAnimationGroup *m_arrowLoop = nullptr;
    QLabel *m_iconLabel = nullptr;
    QLabel *m_appNameLabel = nullptr;
    AppImageTargetFolder *m_targetFolder = nullptr;
    QPixmap m_appIconPixmap;
    bool m_targetActive = false;

    QPointF m_dragOffset;
    QPointF m_itemPos;
    bool m_dragging = false;
    bool m_installing = false;
    bool m_installed = false;
};