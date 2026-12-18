#include "breadcrumbbar.h"
#include "fileoperations.h"
#include "dragdrop.h"
#include "remote.h"
#include "remotemounts.h"

#include <utility>

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QAbstractProxyModel>
#include <QApplication>
#include <QCompleter>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPair>
#include <QSizeGrip>
#include <QStackedWidget>
#include <QStyle>
#include <QToolButton>

namespace {

// Remah jalur untuk path di dalam mount remote: "sftp://server › var › www".
// URL target tetap file:// (path mount) agar navigasi tidak perlu skema remote.
bool remoteCrumbsFor(const QUrl &localUrl, QList<QPair<QString, QUrl>> *crumbs)
{
    auto *mounts = RemoteMounts::instance();
    const QString localPath = localUrl.toLocalFile();
    if (!mounts->isRemoteLocalPath(localPath))
        return false;

    const QUrl remote = mounts->remoteUrlForLocalPath(localPath);
    if (remote.isEmpty())
        return false;

    const QUrl root = Remote::rootUrlFor(remote);
    const QString mountPoint = mounts->mountPointFor(Remote::idForRoot(root));
    if (mountPoint.isEmpty())
        return false;

    QString label = root.scheme() + QStringLiteral("://");
    if (!root.userName().isEmpty())
        label += root.userName() + QLatin1Char('@');
    label += root.host();
    const int port = root.port(-1);
    if (port > 0)
        label += QLatin1Char(':') + QString::number(port);
    const QString rootPath = root.path().isEmpty() ? QStringLiteral("/") : root.path();
    if (rootPath != QLatin1String("/"))
        label += rootPath;
    crumbs->append({label, QUrl::fromLocalFile(mountPoint)});

    // Sisa path setelah akar mount (root SMB berupa "/share").
    QString relative = remote.path();
    if (rootPath != QLatin1String("/")) {
        if (relative == rootPath)
            relative = QStringLiteral("/");
        else if (relative.startsWith(rootPath + QLatin1Char('/')))
            relative = relative.mid(rootPath.size());
    }
    QString current = mountPoint;
    for (const QString &part : relative.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        current += QLatin1Char('/') + part;
        crumbs->append({part, QUrl::fromLocalFile(current)});
    }
    return true;
}

QString commonPrefix(const QString &a, const QString &b)
{
    int length = 0;
    const int limit = qMin(a.size(), b.size());
    while (length < limit && a.at(length) == b.at(length))
        ++length;
    return a.left(length);
}

// Input ber-skema (file://, trash:/, sftp://, ...) bukan path filesystem yang
// bisa dipecah QFileSystemModel. Deteksi ini juga mencegah loop saat
// membersihkan path ber-skema dengan QDir::cleanPath.
bool hasUrlScheme(const QString &text)
{
    const int colon = text.indexOf(QLatin1Char(':'));
    if (colon <= 0 || !text.at(0).isLetter())
        return false;
    for (int i = 1; i < colon; ++i) {
        const QChar c = text.at(i);
        if (!c.isLetterOrNumber() && c != QLatin1Char('+')
            && c != QLatin1Char('-') && c != QLatin1Char('.')) {
            return false;
        }
    }
    return true;
}

} // namespace

BreadcrumbBar::BreadcrumbBar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("breadcrumbBar"));
    setFixedHeight(32);

    m_layout = new QHBoxLayout(this);
    m_layout->setContentsMargins(10, 0, 6, 0);
    m_layout->setSpacing(2);

    m_countLabel = new QLabel(this);
    m_countLabel->setObjectName(QStringLiteral("itemCount"));

    auto *grip = new QSizeGrip(this);

    // Halaman 0 = breadcrumb, halaman 1 = editor path. QStackedWidget menjaga
    // tinggi dan posisi count label tetap sama saat mode berganti.
    m_pathStack = new QStackedWidget(this);
    m_pathStack->setObjectName(QStringLiteral("pathStack"));
    m_pathStack->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    m_crumbPage = new QWidget(m_pathStack);
    m_crumbPage->setObjectName(QStringLiteral("crumbPage"));
    m_crumbPage->installEventFilter(this);
    m_crumbLayout = new QHBoxLayout(m_crumbPage);
    m_crumbLayout->setContentsMargins(0, 0, 0, 0);
    m_crumbLayout->setSpacing(2);
    m_crumbLayout->addStretch(1);
    m_pathStack->addWidget(m_crumbPage);

    auto *editorPage = new QWidget(m_pathStack);
    editorPage->setObjectName(QStringLiteral("pathEditorPage"));
    auto *editorLayout = new QHBoxLayout(editorPage);
    editorLayout->setContentsMargins(0, 3, 0, 3);
    editorLayout->setSpacing(0);

    m_editor = new QLineEdit(editorPage);
    m_editor->setObjectName(QStringLiteral("pathEditor"));
    m_editor->setFrame(false);
    m_editor->setClearButtonEnabled(false);
    m_editor->setTextMargins(6, 0, 6, 0);
    m_editor->installEventFilter(this);
    editorLayout->addWidget(m_editor);
    m_pathStack->addWidget(editorPage);

    m_fsModel = new QFileSystemModel(this);
    // Hanya direktori yang disarankan, seperti location bar file manager.
    m_fsModel->setFilter(QDir::AllDirs | QDir::NoDotAndDotDot | QDir::Drives);
    m_fsModel->setRootPath(QDir::rootPath());

    // Completer dimiliki editor agar popup dan model ikut hancur bersama
    // QLineEdit, tanpa menyisakan pointer widget yang sudah mati.
    m_completer = new QCompleter(m_editor);
    m_completer->setModel(m_fsModel);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_completer->setCompletionMode(QCompleter::PopupCompletion);
    m_completer->setFilterMode(Qt::MatchStartsWith);
    m_completer->setMaxVisibleItems(8);
    m_completer->setWrapAround(false);
    if (QAbstractItemView *popup = m_completer->popup()) {
        popup->setObjectName(QStringLiteral("pathCompleterPopup"));
        popup->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        popup->setTextElideMode(Qt::ElideMiddle);
        popup->installEventFilter(this);
    }
    m_editor->setCompleter(m_completer);

    // QFileSystemModel memuat direktori secara lazy/asinkron. Setelah folder
    // selesai dimuat, saran untuk prefix yang sedang diketik perlu dihitung ulang.
    connect(m_fsModel, &QFileSystemModel::directoryLoaded, this,
            [this](const QString &) {
                if (m_editing)
                    updateCompletions();
            });

    m_layout->addWidget(m_pathStack, 1);
    m_layout->addWidget(m_countLabel);
    m_layout->addWidget(grip, 0, Qt::AlignBottom | Qt::AlignRight);

    m_pathStack->setCurrentIndex(0);

    connect(m_editor, &QLineEdit::textChanged, this, [this](const QString &) {
        if (!m_editing)
            return;
        clearLocationError();
        updateCompletions();
    });

    // Klik saran di popup completer tidak boleh menutup mode edit: fokus
    // dikembalikan ke editor setelah QLineEdit memasang teks hasil completion.
    connect(m_completer, qOverload<const QModelIndex &>(&QCompleter::activated),
            this, [this](const QModelIndex &) {
        if (!m_editing)
            return;
        m_editor->setFocus(Qt::OtherFocusReason);
        m_editor->setCursorPosition(m_editor->text().size());
    });
}

BreadcrumbBar::~BreadcrumbBar()
{
    // FocusOut saat tear-down tidak boleh masuk ke finishEditing() yang
    // mengakses stack/editor yang sedang dihancurkan.
    m_editing = false;
    if (m_crumbPage)
        m_crumbPage->removeEventFilter(this);
    if (m_editor)
        m_editor->removeEventFilter(this);
    if (m_completer && m_completer->popup())
        m_completer->popup()->removeEventFilter(this);
    m_editor = nullptr;
    m_completer = nullptr;
    m_fsModel = nullptr;
}

void BreadcrumbBar::setUrl(const QUrl &url)
{
    m_url = url;
    if (m_editing)
        finishEditing(true);

    clearCrumbs();

    int index = 0;
    QList<QPair<QString, QUrl>> crumbs;
    const bool remote = url.isLocalFile() && remoteCrumbsFor(url, &crumbs);
    if (!remote)
        crumbs = Fs::breadcrumb(url);

    if (remote) {
        auto *eject = new QToolButton(this);
        eject->setIcon(Fs::themedIcon(QStringLiteral("media-eject"),
                                      QStringLiteral("media-eject-symbolic"),
                                      QStyle::SP_DialogCancelButton));
        eject->setIconSize(QSize(14, 14));
        eject->setAutoRaise(true);
        eject->setCursor(Qt::PointingHandCursor);
        eject->setFocusPolicy(Qt::NoFocus);
        eject->setToolTip(tr("Disconnect"));
        eject->setAccessibleName(tr("Disconnect"));
        connect(eject, &QToolButton::clicked, this,
                &BreadcrumbBar::disconnectRequested);
        m_crumbLayout->insertWidget(index++, eject);
        m_crumbs.append(eject);
    }

    for (int i = 0; i < crumbs.size(); ++i) {
        if (i > 0) {
            auto *separator = new QLabel(QStringLiteral("\u203A"), this);
            separator->setObjectName(QStringLiteral("crumbSeparator"));
            m_crumbLayout->insertWidget(index++, separator);
            m_crumbs.append(separator);
        }

        auto *button = new QToolButton(this);
        button->setText(crumbs.at(i).first);
        button->setProperty("crumb", true);
        button->setProperty("current", i == crumbs.size() - 1);
        button->setAutoRaise(true);
        button->setCursor(Qt::PointingHandCursor);
        button->setAcceptDrops(true);
        button->installEventFilter(this);
        const QUrl target = crumbs.at(i).second;
        button->setProperty("dropUrl", target);
        connect(button, &QToolButton::clicked, this, [this, target]() {
            emit pathRequested(target);
        });

        m_crumbLayout->insertWidget(index++, button);
        m_crumbs.append(button);
    }
}

void BreadcrumbBar::beginEditing()
{
    if (m_editing) {
        m_editor->setFocus(Qt::ShortcutFocusReason);
        m_editor->selectAll();
        return;
    }

    m_previousFocus = QApplication::focusWidget();
    m_editing = false;
    m_editor->setText(editablePath());
    setInvalid(false);
    m_pathStack->setCurrentIndex(1);
    m_editing = true;
    emit editModeChanged(true);
    m_editor->setFocus(Qt::ShortcutFocusReason);
    m_editor->selectAll();
}

QString BreadcrumbBar::editablePath() const
{
    if (m_url.isLocalFile())
        return QDir::cleanPath(m_url.toLocalFile());
    return m_url.toString();
}

void BreadcrumbBar::submitLocation()
{
    const QString text = m_editor->text();
    if (text.trimmed().isEmpty()) {
        setInvalid(true);
        return;
    }
    if (m_completer && m_completer->popup())
        m_completer->popup()->hide();
    emit locationRequested(text);
}

void BreadcrumbBar::finishEditing(bool restoreFocus)
{
    if (!m_editing)
        return;

    m_editing = false;
    setInvalid(false);
    if (m_completer && m_completer->popup())
        m_completer->popup()->hide();
    m_pathStack->setCurrentIndex(0);
    emit editModeChanged(false);

    QPointer<QWidget> previous = m_previousFocus;
    m_previousFocus.clear();
    if (restoreFocus && previous && previous != m_editor && previous->isVisible())
        previous->setFocus(Qt::OtherFocusReason);
}

void BreadcrumbBar::setInvalid(bool invalid)
{
    const bool current = m_editor->property("invalid").toBool();
    if (current == invalid)
        return;
    m_editor->setProperty("invalid", invalid);
    // Umpan balik warna saja tidak cukup untuk pembaca layar.
    m_editor->setAccessibleDescription(invalid ? tr("Location not found") : QString());
    m_editor->style()->unpolish(m_editor);
    m_editor->style()->polish(m_editor);
    m_editor->update();
}

void BreadcrumbBar::showLocationError()
{
    if (!m_editing)
        return;
    setInvalid(true);
    m_editor->setFocus(Qt::OtherFocusReason);
}

void BreadcrumbBar::clearLocationError()
{
    setInvalid(false);
}

void BreadcrumbBar::updateCompletions()
{
    if (!m_editing)
        return;

    const QString text = m_editor->text();
    if (text.trimmed().isEmpty() || hasUrlScheme(text.trimmed())) {
        if (m_completer->popup())
            m_completer->popup()->hide();
        return;
    }

    m_completer->setCompletionPrefix(text);
    // QFileSystemModel memuat isi folder secara lazy. Sentuh folder induk
    // (dan leluhurnya) agar baris untuk prefix path lengkap sudah tersedia
    // ketika QCompleter memecah path per level.
    QString directory = text;
    if (!directory.endsWith(QLatin1Char('/'))) {
        const int slash = directory.lastIndexOf(QLatin1Char('/'));
        directory = slash < 0 ? QString() : directory.left(slash);
    }
    if (!directory.isEmpty()) {
        QString path = QDir::cleanPath(directory);
        while (!path.isEmpty()) {
            m_fsModel->index(path);
            const QString parent = QFileInfo(path).path();
            if (parent == path)
                break;
            path = parent;
        }
    }
    if (m_completer->completionCount() > 0)
        m_completer->complete();
    else if (m_completer->popup())
        m_completer->popup()->hide();
}

void BreadcrumbBar::completeCommonPrefix()
{
    const QString current = m_editor->text();
    if (current.trimmed().isEmpty() || hasUrlScheme(current.trimmed()))
        return;

    updateCompletions();
    const int count = m_completer->completionCount();
    if (count <= 0)
        return;

    QString common;
    const QAbstractItemModel *completionModel = m_completer->completionModel();
    const auto *proxy = qobject_cast<const QAbstractProxyModel *>(completionModel);
    for (int row = 0; row < count; ++row) {
        const QModelIndex index = completionModel->index(row, 0);
        const QModelIndex source = proxy ? proxy->mapToSource(index) : index;
        QString candidate = m_completer->pathFromIndex(source);
        if (candidate.isEmpty())
            candidate = index.data(Qt::EditRole).toString();
        if (candidate.isEmpty())
            continue;
        common = common.isEmpty() ? candidate : commonPrefix(common, candidate);
    }

    if (common.isEmpty())
        return;

    // Jangan mengganti input yang tidak berhubungan (mis. awalan "~").
    if (common.left(current.size()).compare(current, Qt::CaseInsensitive) != 0)
        return;

    QString next = common;
    if (QFileInfo(next).isDir() && !next.endsWith(QLatin1Char('/')))
        next += QLatin1Char('/');
    if (next == current)
        return;

    m_editor->setText(next);
    m_editor->setCursorPosition(next.size());
    updateCompletions();
}

bool BreadcrumbBar::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_crumbPage && event->type() == QEvent::MouseButtonPress) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() != Qt::LeftButton)
            return false;
        beginEditing();
        return true;
    }

    QWidget *popup = m_completer ? m_completer->popup() : nullptr;
    if (watched == m_editor || (popup && watched == popup)) {
        if (event->type() == QEvent::KeyPress) {
            auto *keyEvent = static_cast<QKeyEvent *>(event);
            if (keyEvent->key() == Qt::Key_Escape) {
                finishEditing(true);
                return true;
            }
            if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) {
                submitLocation();
                return true;
            }
            if (keyEvent->key() == Qt::Key_Tab
                && !(keyEvent->modifiers()
                     & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier))) {
                completeCommonPrefix();
                return true;
            }
        } else if (watched == m_editor && event->type() == QEvent::FocusOut) {
            // Klik pada popup completer memindahkan fokus sesaat; itu bukan
            // alasan untuk membatalkan mode edit.
            const auto *focusEvent = static_cast<QFocusEvent *>(event);
            if (focusEvent->reason() == Qt::PopupFocusReason
                || (popup && (popup->isVisible()
                              || QApplication::activePopupWidget() == popup))) {
                return false;
            }
            if (m_editing)
                finishEditing(false);
        }
    }

    if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
        auto *dragEvent = static_cast<QDragMoveEvent *>(event);
        if (dragEvent->mimeData() && dragEvent->mimeData()->hasUrls()) {
            dragEvent->acceptProposedAction();
            return true;
        }
    } else if (event->type() == QEvent::Drop) {
        auto *dropEvent = static_cast<QDropEvent *>(event);
        const QMimeData *mime = dropEvent->mimeData();
        auto *button = qobject_cast<QToolButton *>(watched);
        if (!mime || !mime->hasUrls() || !button) return QWidget::eventFilter(watched, event);
        const QUrl dest = button->property("dropUrl").toUrl();
        if (!dest.isLocalFile() && !Fs::isTrashUrl(dest)) return QWidget::eventFilter(watched, event);

        DragDrop::DropInfo info;
        info.urls = mime->urls();
        info.dest = dest;
        info.action = DragDrop::actionFor(dropEvent);
        info.globalPos = button->mapToGlobal(dropEvent->position().toPoint());
        info.source = this;
        info.showMenu = DragDrop::dropShowsActionMenu(dropEvent);

        if (info.showMenu)
            dropEvent->setDropAction(Qt::IgnoreAction);
        else
            dropEvent->setDropAction(info.action);
        dropEvent->accept();
        emit filesDropped(info);
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

void BreadcrumbBar::setItemCount(int count)
{
    m_countLabel->setText(tr("%n item(s)", nullptr, count));
}

void BreadcrumbBar::clearCrumbs()
{
    for (QWidget *widget : std::as_const(m_crumbs)) {
        m_crumbLayout->removeWidget(widget);
        delete widget;
    }
    m_crumbs.clear();
}
