#pragma once

#include <QDialog>
#include <QIcon>
#include <QPoint>

class QLabel;
class QVBoxLayout;
class QWidget;

namespace bos {
class WindowControls;
}

// Frameless dialog with Hive's custom, draggable title bar.
class HiveDialog : public QDialog
{
    Q_OBJECT

public:
    explicit HiveDialog(QWidget *parent = nullptr);

    void setTitle(const QString &title);
    void setTitleIcon(const QIcon &icon);
    // Judul dialog bisa dibuat lebih ringkas tanpa mengubah dialog lain.
    void setTitleBarHeight(int height);
    int titleBarHeight() const;
    // Dialog berukuran tetap dapat mematikan maximize dari tombol judul dan
    // klik dua kali title bar.
    void setMaximizable(bool enabled);
    bool isMaximizable() const { return m_maximizable; }
    QVBoxLayout *contentLayout() const { return m_contentLayout; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    QVBoxLayout *m_outerLayout = nullptr;
    QWidget *m_titleBar = nullptr;
    QLabel *m_titleIconLabel = nullptr;
    QLabel *m_titleLabel = nullptr;
    bos::WindowControls *m_controls = nullptr;
    QVBoxLayout *m_contentLayout = nullptr;
    QPoint m_dragOffset;
    bool m_dragging = false;
    bool m_maximizable = true;
};
