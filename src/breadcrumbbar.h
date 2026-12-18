#pragma once

#include <QList>
#include <QPointer>
#include <QUrl>
#include <QEvent>
#include <QWidget>

namespace DragDrop { struct DropInfo; }

class QCompleter;
class QFileSystemModel;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QStackedWidget;

class BreadcrumbBar : public QWidget
{
    Q_OBJECT

public:
    explicit BreadcrumbBar(QWidget *parent = nullptr);
    ~BreadcrumbBar() override;

    void setUrl(const QUrl &url);
    void setItemCount(int count);

    // Mode edit path (Ctrl+L / klik area kosong path bar).
    void beginEditing();
    bool isEditing() const { return m_editing; }
    // Umpan balik halus saat path tidak ditemukan; tetap di mode edit.
    void showLocationError();
    void clearLocationError();

signals:
    void pathRequested(const QUrl &url);
    void locationRequested(const QString &text);
    // Mode edit aktif/berhenti; MainWindow menonaktifkan shortcut file manager
    // agar Esc, Tab, Backspace, dan Ctrl+C sampai ke QLineEdit.
    void editModeChanged(bool editing);
    void filesDropped(const DragDrop::DropInfo &info);
    // Tombol eject di depan remah jalur remote ditekan.
    void disconnectRequested();

private:
    void clearCrumbs();
    void finishEditing(bool restoreFocus);
    void submitLocation();
    void updateCompletions();
    void completeCommonPrefix();
    void setInvalid(bool invalid);
    QString editablePath() const;
    bool eventFilter(QObject *watched, QEvent *event) override;

    QUrl m_url;
    QHBoxLayout *m_layout = nullptr;
    QStackedWidget *m_pathStack = nullptr;
    QWidget *m_crumbPage = nullptr;
    QHBoxLayout *m_crumbLayout = nullptr;
    QLineEdit *m_editor = nullptr;
    QCompleter *m_completer = nullptr;
    QFileSystemModel *m_fsModel = nullptr;
    QLabel *m_countLabel = nullptr;
    QList<QWidget *> m_crumbs;
    QPointer<QWidget> m_previousFocus;
    bool m_editing = false;
};
