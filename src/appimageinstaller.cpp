#include "appimageinstaller.h"
#include "fileoperations.h"
#include "folderdropanimator.h"
#include "hivemessagebox.h"
#include "theme.h"

#include <QApplication>

#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QLinearGradient>
#include <QPixmap>
#include <QRegularExpression>
#include <QTransform>
#include <QParallelAnimationGroup>
#include <QSequentialAnimationGroup>
#include <QPropertyAnimation>
#include <QStyle>
#include <QSvgRenderer>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>

namespace {

QPixmap appImageIcon(const QString &path)
{
    QIcon icon = Fs::appImageIcon(path);
    if (icon.isNull())
        icon = QIcon::fromTheme(QStringLiteral("application-vnd.appimage"));
    if (icon.isNull())
        icon = QApplication::style()->standardIcon(QStyle::SP_FileIcon);
    return icon.pixmap(96, 96);
}

QPixmap scaledPixmap(const QPixmap &pixmap, qreal scale)
{
    if (pixmap.isNull() || qFuzzyCompare(scale, 1.0))
        return pixmap;
    QTransform transform;
    const qreal cx = pixmap.width() / 2.0;
    const qreal cy = pixmap.height() / 2.0;
    transform.translate(cx, cy);
    transform.scale(scale, scale);
    transform.translate(-cx, -cy);
    return pixmap.transformed(transform, Qt::SmoothTransformation);
}

QString prettyAppImageName(const QString &fileName)
{
    const QString base = QFileInfo(fileName).completeBaseName();
    const QStringList tokens = base.split(QRegularExpression(QStringLiteral(R"([-_\s]+)")),
                                          Qt::SkipEmptyParts);
    QStringList kept;
    // Versi umumnya punya titik: 4.7.8, v1.2.3. Hindari nama seperti "0ad".
    static const QRegularExpression versionToken(QStringLiteral(R"(^v?\d+\.\d+)"));
    static const QRegularExpression archToken(
        QStringLiteral(R"(^(x86_64|x86|amd64|aarch64|arm64|armhf|i386|i686|linux|win32|win64|64bit|32bit)$)"),
        QRegularExpression::CaseInsensitiveOption);
    for (const QString &t : tokens) {
        if (versionToken.match(t).hasMatch() || archToken.match(t).hasMatch())
            break;
        kept << t;
    }
    const QString result = kept.join(QLatin1Char(' ')).trimmed();
    return result.isEmpty() ? base : result;
}

} // namespace

// Folder tujuan memakai painter vektor yang sama dengan FolderDropAnimator,
// sehingga buka/tutupnya kontinu (progress 0..1) seperti folder di file view,
// bukan pertukaran dua pixmap.
class AppImageTargetFolder : public QWidget
{
public:
    enum class Status { None, Success, Failure };

    explicit AppImageTargetFolder(QWidget *parent = nullptr)
        : QWidget(parent)
        , m_animation(new QVariantAnimation(this))
        , m_emboss(new QSvgRenderer(QStringLiteral(":/hive/folder-applications.svg"), this))
    {
        setObjectName(QStringLiteral("appImageTargetFolder"));
        setAttribute(Qt::WA_TranslucentBackground);
        setFixedSize(110, 110);

        m_animation->setStartValue(0.0);
        m_animation->setEndValue(0.0);
        m_animation->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            m_progress = value.toReal();
            setProperty("folderProgress", m_progress);
            update();
        });
        setProperty("folderProgress", 0.0);
    }

    qreal progress() const { return m_progress; }

    void setOpen(bool open)
    {
        m_animation->stop();
        const bool expanding = open && m_progress < 1.0;
        m_animation->setDuration(expanding ? 210 : 150);
        m_animation->setStartValue(m_progress);
        m_animation->setEndValue(open ? 1.0 : 0.0);
        m_animation->start();
    }

    // Status instalasi menggantikan folder.
    void setStatus(Status status)
    {
        m_status = status;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        if (m_status != Status::None) {
            paintStatus(&painter);
            return;
        }

        // Sisakan ruang untuk zoom 1.06 agar tepi folder tidak terpotong.
        const qreal side = qMin(width(), height()) - 10.0;
        const QRectF rect((width() - side) / 2.0, (height() - side) / 2.0, side, side);
        FolderArtwork::paint(&painter, rect, m_progress, m_emboss);
    }

private:
    void paintStatus(QPainter *painter) const
    {
        const bool ok = (m_status == Status::Success);
        const qreal diameter = qMin(width(), height()) * 0.72;
        const QRectF circle((width() - diameter) / 2.0,
                            (height() - diameter) / 2.0,
                            diameter, diameter);

        // Shadow.
        painter->save();
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(0, 0, 0, 28));
        painter->drawEllipse(circle.translated(0, 3));
        painter->restore();

        // Circle fill.
        QLinearGradient grad(circle.topLeft(), circle.bottomLeft());
        if (ok) {
            grad.setColorAt(0.0, QColor(96, 214, 132));
            grad.setColorAt(1.0, QColor(40, 168, 84));
        } else {
            grad.setColorAt(0.0, QColor(240, 120, 110));
            grad.setColorAt(1.0, QColor(214, 72, 64));
        }
        painter->setPen(QPen(QColor(255, 255, 255, 70), 1.2));
        painter->setBrush(grad);
        painter->drawEllipse(circle);

        // Inner highlight ring.
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(QColor(255, 255, 255, 55), 1.0));
        painter->drawEllipse(circle.adjusted(3.0, 3.0, -3.0, -3.0));

        // Symbol.
        painter->setPen(QPen(Qt::white, diameter * 0.075, Qt::SolidLine,
                             Qt::RoundCap, Qt::RoundJoin));
        painter->setBrush(Qt::NoBrush);
        if (ok) {
            QPainterPath check;
            const QPointF a(circle.center().x() - diameter * 0.22,
                            circle.center().y() + diameter * 0.02);
            const QPointF b(circle.center().x() - diameter * 0.05,
                            circle.center().y() + diameter * 0.20);
            const QPointF c(circle.center().x() + diameter * 0.26,
                            circle.center().y() - diameter * 0.18);
            check.moveTo(a);
            check.lineTo(b);
            check.lineTo(c);
            painter->drawPath(check);
        } else {
            const qreal r = diameter * 0.18;
            const QPointF mid = circle.center();
            painter->drawLine(QPointF(mid.x() - r, mid.y() - r),
                              QPointF(mid.x() + r, mid.y() + r));
            painter->drawLine(QPointF(mid.x() + r, mid.y() - r),
                              QPointF(mid.x() - r, mid.y() + r));
        }
    }

    QVariantAnimation *m_animation = nullptr;
    QSvgRenderer *m_emboss = nullptr;
    Status m_status = Status::None;
    qreal m_progress = 0.0;
};

AppImageInstallerDialog::AppImageInstallerDialog(const QUrl &appImageUrl, QWidget *parent)
    : HiveDialog(parent)
    , m_url(appImageUrl)
{
    const QString displayName = prettyAppImageName(m_url.toLocalFile());
    const QString fullName = QFileInfo(m_url.toLocalFile()).fileName();

    setTitle(displayName);
    QIcon appIcon = Fs::appImageIcon(m_url.toLocalFile());
    if (appIcon.isNull())
        appIcon = QIcon::fromTheme(QStringLiteral("application-vnd.appimage"));
    if (appIcon.isNull())
        appIcon = QApplication::style()->standardIcon(QStyle::SP_FileIcon);
    if (appIcon.isNull()) {
        QPixmap px(16, 16);
        px.fill(Qt::transparent);
        appIcon = QIcon(px);
    }
    setTitleIcon(appIcon);
    setTitleBarHeight(32);
    setModal(true);
    setFixedSize(560, 330);
    setMaximizable(false);

    const bool dark = ThemeManager::instance().dark();
    const QString contentBg = dark ? QStringLiteral("#2B2B2D")
                                   : QStringLiteral("#F2F2F4");
    const QString statusBg = dark ? QStringLiteral("#1E1E1E")
                                  : QStringLiteral("#FFFFFF");
    const QString statusBorder = dark ? QStringLiteral("rgba(255,255,255,0.10)")
                                      : QStringLiteral("rgba(0,0,0,0.10)");
    const QString statusText = dark ? QStringLiteral("#A1A1A6")
                                     : QStringLiteral("#6E6E73");

    if (auto *content = contentLayout()->parentWidget()) {
        content->setAutoFillBackground(true);
        content->setStyleSheet(QStringLiteral(
            "QWidget#hiveDialogContent { background: %1; border-bottom-left-radius: 13px; border-bottom-right-radius: 13px; }")
            .arg(contentBg));
    }

    QVBoxLayout *contentLayout = this->contentLayout();
    contentLayout->setContentsMargins(0, 14, 0, 0);
    contentLayout->setSpacing(6);

    m_stage = new QWidget(this);
    m_stage->setFixedSize(480, 220);
    m_stage->setStyleSheet(QStringLiteral("background:transparent;"));
    contentLayout->addWidget(m_stage, 0, Qt::AlignCenter);

    m_arrow = new QLabel(m_stage);
    m_arrow->setObjectName(QStringLiteral("appImageArrow"));
    m_arrow->setGeometry(140, 58, 160, 80);
    m_arrow->setAlignment(Qt::AlignCenter);
    m_arrow->setPixmap(QIcon(QStringLiteral(":/hive/arrow.svg")).pixmap(QSize(160, 80)));

    // Gentle back-and-forth motion so the arrow reads as a direction, not a static glyph.
    auto *arrowForward = new QPropertyAnimation(m_arrow, "pos", this);
    arrowForward->setDuration(850);
    arrowForward->setStartValue(QPoint(140, 58));
    arrowForward->setEndValue(QPoint(160, 58));
    arrowForward->setEasingCurve(QEasingCurve::InOutSine);

    auto *arrowBack = new QPropertyAnimation(m_arrow, "pos", this);
    arrowBack->setDuration(850);
    arrowBack->setStartValue(QPoint(160, 58));
    arrowBack->setEndValue(QPoint(140, 58));
    arrowBack->setEasingCurve(QEasingCurve::InOutSine);

    m_arrowLoop = new QSequentialAnimationGroup(this);
    m_arrowLoop->addAnimation(arrowForward);
    m_arrowLoop->addAnimation(arrowBack);
    m_arrowLoop->setLoopCount(-1);
    m_arrowLoop->start(QAbstractAnimation::KeepWhenStopped);


    // The destination is a transparent drop zone: just the folder icon, no card.
    m_targetBox = new QWidget(m_stage);
    m_targetBox->setGeometry(290, 8, 190, 200);
    auto *targetLayout = new QVBoxLayout(m_targetBox);
    targetLayout->setContentsMargins(10, 8, 10, 8);
    targetLayout->setSpacing(4);
    m_targetFolder = new AppImageTargetFolder(m_targetBox);

    auto *folderArea = new QWidget(m_targetBox);
    folderArea->setFixedHeight(120);
    auto *folderAreaLayout = new QVBoxLayout(folderArea);
    folderAreaLayout->setContentsMargins(0, 0, 0, 0);
    folderAreaLayout->setSpacing(0);
    folderAreaLayout->addStretch();
    folderAreaLayout->addWidget(m_targetFolder, 0, Qt::AlignHCenter);
    folderAreaLayout->addStretch();

    auto *appsLabel = new QLabel(QStringLiteral("Applications"), m_targetBox);
    appsLabel->setObjectName(QStringLiteral("appImageTargetLabel"));
    appsLabel->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    appsLabel->setStyleSheet(QStringLiteral(
        "QLabel#appImageTargetLabel { color: %1; font-size: 11px; background: transparent; }")
        .arg(statusText));
    targetLayout->addStretch();
    targetLayout->addWidget(folderArea);
    targetLayout->addWidget(appsLabel);
    targetLayout->addStretch();
    m_targetBox->installEventFilter(this);

    m_dragItem = new QFrame(m_stage);
    m_dragItem->setObjectName(QStringLiteral("dragItem"));
    m_dragItem->setGeometry(20, 23, 140, 170);
    m_dragItem->setCursor(Qt::OpenHandCursor);
    m_dragItem->setStyleSheet(QStringLiteral(
        "QFrame#dragItem{background:transparent;border:none;}"));
    auto *dragLayout = new QVBoxLayout(m_dragItem);
    dragLayout->setContentsMargins(10, 8, 10, 8);
    dragLayout->setSpacing(4);
    m_appIconPixmap = appImageIcon(m_url.toLocalFile());
    m_iconLabel = new QLabel(m_dragItem);
    m_iconLabel->setObjectName(QStringLiteral("appImageDragIcon"));
    m_iconLabel->setAlignment(Qt::AlignCenter);
    m_iconLabel->setPixmap(m_appIconPixmap);
    auto *iconArea = new QWidget(m_dragItem);
    iconArea->setFixedHeight(120);
    auto *iconAreaLayout = new QVBoxLayout(iconArea);
    iconAreaLayout->setContentsMargins(0, 0, 0, 0);
    iconAreaLayout->setSpacing(0);
    iconAreaLayout->addStretch();
    iconAreaLayout->addWidget(m_iconLabel, 0, Qt::AlignHCenter);
    iconAreaLayout->addStretch();

    m_appNameLabel = new QLabel(displayName, m_dragItem);
    m_appNameLabel->setObjectName(QStringLiteral("appImageNameLabel"));
    m_appNameLabel->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_appNameLabel->setWordWrap(true);
    m_appNameLabel->setStyleSheet(QStringLiteral(
        "QLabel#appImageNameLabel { color: %1; font-size: 11px; background: transparent; }")
        .arg(statusText));
    dragLayout->addStretch();
    dragLayout->addWidget(iconArea);
    dragLayout->addWidget(m_appNameLabel);
    dragLayout->addStretch();
    m_dragItem->installEventFilter(this);
    m_itemPos = m_dragItem->pos();

    contentLayout->addStretch();

    auto *statusBar = new QLabel(this);
    statusBar->setObjectName(QStringLiteral("appImageStatusBar"));
    statusBar->setText(fullName);
    statusBar->setToolTip(m_url.toLocalFile());
    statusBar->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statusBar->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    statusBar->setMinimumHeight(24);
    statusBar->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    statusBar->setStyleSheet(QStringLiteral(
        "QLabel#appImageStatusBar { background: %1; color: %2; font-size: 11px;"
        " padding: 4px 12px; border-top: 1px solid %3;"
        " border-bottom-left-radius: 13px; border-bottom-right-radius: 13px; }")
        .arg(statusBg, statusText, statusBorder));
    contentLayout->addWidget(statusBar);
}

bool AppImageInstallerDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_dragItem) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton && !m_installing && !m_installed) {
                m_dragging = true;
                if (m_appNameLabel)
                    m_appNameLabel->hide();
                m_dragItem->setCursor(Qt::ClosedHandCursor);
                m_dragOffset = me->globalPosition() - QPointF(m_dragItem->mapToGlobal(QPoint(0, 0)));
                m_dragItem->raise();
                return true;
            }
        } else if (event->type() == QEvent::MouseMove && m_dragging) {
            auto *me = static_cast<QMouseEvent *>(event);
            const QPointF global = me->globalPosition() - m_dragOffset;
            const QPointF local = m_stage->mapFromGlobal(global.toPoint());
            const qreal x = qBound(10.0, local.x(), 340.0);
            const qreal y = qBound(13.0, local.y(), 33.0);
            m_itemPos = QPointF(x, y);
            m_dragItem->move(m_itemPos.toPoint());
            const bool active = x > 180.0;
            if (active != m_targetActive) {
                m_targetActive = active;
                if (m_targetFolder)
                    m_targetFolder->setOpen(active);
                m_iconLabel->setPixmap(active ? scaledPixmap(m_appIconPixmap, 1.10) : m_appIconPixmap);
            }
            return true;
        } else if (event->type() == QEvent::MouseButtonRelease && m_dragging) {
            m_dragging = false;
            m_dragItem->setCursor(Qt::OpenHandCursor);
            hideArrow();
            if (m_itemPos.x() > 180.0) {
                animateTo(QPointF(315, 23), true);
            } else {
                m_targetActive = false;
                if (m_targetFolder)
                    m_targetFolder->setOpen(false);
                m_iconLabel->setPixmap(m_appIconPixmap);
                if (m_appNameLabel)
                    m_appNameLabel->show();
                restoreArrow();
                animateTo(QPointF(20, 23), false);
            }
            return true;
        }
    }

    return HiveDialog::eventFilter(watched, event);
}

void AppImageInstallerDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        reject();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        if (!m_installing && !m_installed)
            startInstall();
        return;
    }
    HiveDialog::keyPressEvent(event);
}

void AppImageInstallerDialog::animateTo(const QPointF &target, bool installAfter)
{
    auto *anim = new QVariantAnimation(this);
    anim->setDuration(180);
    anim->setStartValue(m_itemPos);
    anim->setEndValue(target);
    anim->setEasingCurve(QEasingCurve::OutCubic);
    connect(anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
        m_itemPos = v.toPointF();
        m_dragItem->move(m_itemPos.toPoint());
    });
    connect(anim, &QVariantAnimation::finished, this, [this, installAfter]() {
        if (!installAfter) {
            if (m_targetFolder)
                m_targetFolder->setOpen(false);
            return;
        }

        const QString src = m_url.toLocalFile();
        const QString targetPath = Fs::appImageInstallDestination(src);
        if (!targetPath.isEmpty() && QFileInfo::exists(targetPath)) {
            const auto choice = HiveMessageBox::confirmReplace(
                this, QStringList{QFileInfo(targetPath).fileName()},
                QFileInfo(targetPath).absolutePath());
            if (choice != HiveMessageBox::ReplaceChoice::Replace) {
                resetDragItem();
                restoreArrow();
                return;
            }
        }
        absorbThenInstall();
    });
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}

void AppImageInstallerDialog::absorbThenInstall()
{
    if (m_installing || m_installed)
        return;
    m_installing = true;
    m_targetActive = true;
    if (m_targetFolder)
        m_targetFolder->setOpen(true);

    // Only the application icon takes part in the animation; the file label
    // disappears so the icon can shrink and spin without dragging text along.

    auto *effect = new QGraphicsOpacityEffect(m_iconLabel);
    m_iconLabel->setGraphicsEffect(effect);
    auto *fade = new QPropertyAnimation(effect, "opacity", this);
    fade->setDuration(700);
    fade->setStartValue(1.0);
    fade->setEndValue(0.0);

    QPixmap current = m_iconLabel->pixmap();
    if (current.isNull())
        current = m_appIconPixmap;
    const QPixmap base = current;

    auto *spin = new QVariantAnimation(this);
    spin->setDuration(700);
    spin->setStartValue(0.0);
    spin->setEndValue(1.0);
    spin->setEasingCurve(QEasingCurve::InOutCubic);
    connect(spin, &QVariantAnimation::valueChanged, this, [this, base](const QVariant &value) {
        const qreal t = value.toReal();
        const qreal cx = base.width() / 2.0;
        const qreal cy = base.height() / 2.0;
        const qreal scale = 1.0 - 0.7 * t;
        QTransform transform;
        transform.translate(cx, cy);
        transform.rotate(360.0 * t);
        transform.scale(scale, scale);
        transform.translate(-cx, -cy);
        m_iconLabel->setPixmap(base.transformed(transform, Qt::SmoothTransformation));
    });

    auto *group = new QParallelAnimationGroup(this);
    group->addAnimation(fade);
    group->addAnimation(spin);
    connect(group, &QParallelAnimationGroup::finished, this, [this]() {
        m_dragItem->hide();
        performInstall();
    });
    group->start(QAbstractAnimation::DeleteWhenStopped);
}

void AppImageInstallerDialog::hideArrow()
{
    if (m_arrowLoop)
        m_arrowLoop->stop();
    if (m_arrow)
        m_arrow->hide();
}

void AppImageInstallerDialog::restoreArrow()
{
    if (!m_arrow)
        return;
    m_arrow->show();
    if (m_arrowLoop)
        m_arrowLoop->start(QAbstractAnimation::KeepWhenStopped);
}

void AppImageInstallerDialog::resetDragItem()
{
    m_iconLabel->setGraphicsEffect(nullptr);
    m_iconLabel->setPixmap(m_appIconPixmap);
    m_dragItem->setGraphicsEffect(nullptr);
    m_dragItem->setGeometry(20, 23, 140, 170);
    m_dragItem->show();
    if (m_appNameLabel)
        m_appNameLabel->show();
    m_itemPos = QPointF(20, 23);
    m_targetActive = false;
    if (m_targetFolder) {
        m_targetFolder->setStatus(AppImageTargetFolder::Status::None);
        m_targetFolder->setOpen(false);
    }
}

void AppImageInstallerDialog::startInstall()
{
    if (m_installing || m_installed)
        return;
    m_targetActive = true;
    if (m_targetFolder)
        m_targetFolder->setOpen(true);

    const QString src = m_url.toLocalFile();
    const QString target = Fs::appImageInstallDestination(src);
    if (!target.isEmpty() && QFileInfo::exists(target)) {
        const auto choice = HiveMessageBox::confirmReplace(
            this, QStringList{QFileInfo(target).fileName()}, QFileInfo(target).absolutePath());
        if (choice != HiveMessageBox::ReplaceChoice::Replace) {
            resetDragItem();
            restoreArrow();
            return;
        }
    }
    m_installing = true;
    performInstall();
}

void AppImageInstallerDialog::performInstall()
{
    const QString src = m_url.toLocalFile();
    QTimer::singleShot(0, this, [this, src]() {
        QString appName;
        QString destPath;
        QString err;
        const bool ok = Fs::installAppImageToApplications(src, &appName, &destPath, &err);
        m_installing = false;
        if (ok) {
            m_installed = true;
            if (m_targetBox)
                m_targetBox->move((m_stage->width() - m_targetBox->width()) / 2,
                                  m_targetBox->y());
            if (m_targetFolder) {
                m_targetFolder->setStatus(AppImageTargetFolder::Status::Success);
                m_targetFolder->setOpen(true);
            }
            emit installed(appName, destPath);
            QTimer::singleShot(700, this, &HiveDialog::accept);
        } else {
            resetDragItem();
            restoreArrow();
            if (m_targetFolder) {
                m_targetFolder->setStatus(AppImageTargetFolder::Status::Failure);
            }
            HiveMessageBox::warning(this, tr("Installation Failed"),
                                 err.isEmpty() ? tr("Failed to install AppImage.") : err);
        }
    });
}
