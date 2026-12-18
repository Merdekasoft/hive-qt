#include "hivedialog.h"
#include "bos_window_controls.h"
#include "theme.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
// Ruang transparan di keliling frame untuk bayangan; nol saat di-maximize
// atau saat compositor tidak tersedia.
int shadowMargin()
{
    return ThemeManager::compositingAvailable() ? 12 : 0;
}
}  // namespace

HiveDialog::HiveDialog(QWidget *parent)
    : QDialog(parent)
{
    const bool composited = ThemeManager::compositingAvailable();
    setProperty("hiveCompositing", composited);
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, composited);

    // Induk transparan memberi ruang bayangan; dilepas saat dialog di-maximize
    // atau bila X11 berjalan tanpa compositor.
    const int margin = shadowMargin();
    m_outerLayout = new QVBoxLayout(this);
    m_outerLayout->setContentsMargins(margin, margin, margin, margin);
    m_outerLayout->setSpacing(0);

    auto *frame = new QWidget(this);
    frame->setObjectName(QStringLiteral("hiveDialogFrame"));
    m_outerLayout->addWidget(frame);

    auto *frameLayout = new QVBoxLayout(frame);
    frameLayout->setContentsMargins(0, 0, 0, 0);
    frameLayout->setSpacing(0);

    m_titleBar = new QWidget(frame);
    m_titleBar->setObjectName(QStringLiteral("hiveDialogTitle"));
    m_titleBar->setFixedHeight(44);
    m_titleBar->installEventFilter(this);
    // Sama seperti dialog bMusic: judul di kiri, tiga tombol jendela di kanan.
    auto *titleLayout = new QHBoxLayout(m_titleBar);
    titleLayout->setContentsMargins(16, 0, 10, 0);
    titleLayout->setSpacing(10);

    m_titleIconLabel = new QLabel(m_titleBar);
    m_titleIconLabel->setObjectName(QStringLiteral("hiveDialogTitleIcon"));
    m_titleIconLabel->setFixedSize(16, 16);
    m_titleIconLabel->setScaledContents(true);
    m_titleIconLabel->setVisible(false);
    m_titleIconLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    titleLayout->addWidget(m_titleIconLabel);

    m_titleLabel = new QLabel(m_titleBar);
    m_titleLabel->setObjectName(QStringLiteral("hiveDialogTitleText"));
    m_titleLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_titleLabel->setTextInteractionFlags(Qt::NoTextInteraction);
    m_titleLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    titleLayout->addWidget(m_titleLabel);
    titleLayout->addStretch(1);

    m_controls = new bos::WindowControls(m_titleBar);
    titleLayout->addWidget(m_controls);

    frameLayout->addWidget(m_titleBar);

    auto *content = new QWidget(frame);
    content->setObjectName(QStringLiteral("hiveDialogContent"));
    m_contentLayout = new QVBoxLayout(content);
    m_contentLayout->setContentsMargins(0, 0, 0, 0);
    m_contentLayout->setSpacing(12);
    frameLayout->addWidget(content, 1);
}

void HiveDialog::setTitle(const QString &title)
{
    m_titleLabel->setText(title);
    m_titleLabel->setToolTip(title);
    setWindowTitle(title);
}

void HiveDialog::setTitleIcon(const QIcon &icon)
{
    if (!m_titleIconLabel)
        return;
    if (icon.isNull()) {
        m_titleIconLabel->clear();
        m_titleIconLabel->setVisible(false);
        return;
    }
    m_titleIconLabel->setPixmap(icon.pixmap(m_titleIconLabel->size()));
    m_titleIconLabel->setVisible(true);
}

void HiveDialog::setTitleBarHeight(int height)
{
    if (!m_titleBar)
        return;
    m_titleBar->setFixedHeight(qMax(24, height));
}

int HiveDialog::titleBarHeight() const
{
    return m_titleBar ? m_titleBar->height() : 0;
}

void HiveDialog::setMaximizable(bool enabled)
{
    if (m_maximizable == enabled)
        return;
    m_maximizable = enabled;
    if (m_controls)
        m_controls->setMaximizable(enabled);
    if (!enabled && isMaximized())
        showNormal();
}

bool HiveDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_titleBar) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::LeftButton && !isMaximized()) {
                m_dragOffset = mouse->globalPosition().toPoint() - frameGeometry().topLeft();
                m_dragging = true;
                return true;
            }
        } else if (event->type() == QEvent::MouseMove && m_dragging) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->buttons() & Qt::LeftButton)
                move(mouse->globalPosition().toPoint() - m_dragOffset);
            return true;
        } else if (event->type() == QEvent::MouseButtonRelease && m_dragging) {
            m_dragging = false;
            return true;
        } else if (event->type() == QEvent::MouseButtonDblClick) {
            if (!m_maximizable)
                return true;
            if (isMaximized())
                showNormal();
            else
                showMaximized();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void HiveDialog::changeEvent(QEvent *event)
{
    QDialog::changeEvent(event);
    if (event->type() != QEvent::WindowStateChange)
        return;

    const bool maximized = isMaximized();
    setProperty("hiveMaximized", maximized);
    style()->unpolish(this);
    style()->polish(this);
    update();
    if (m_outerLayout) {
        const int margin = maximized ? 0 : shadowMargin();
        m_outerLayout->setContentsMargins(margin, margin, margin, margin);
    }
    if (m_controls)
        m_controls->setVisible(!maximized);
}

void HiveDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        reject();
        return;
    }
    QDialog::keyPressEvent(event);
}
