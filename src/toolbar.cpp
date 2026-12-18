#include "toolbar.h"
#include "fileoperations.h"
#include "bos_window_controls.h"

#include <QAction>
#include <QActionGroup>
#include <QButtonGroup>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPropertyAnimation>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStyle>
#include <QToolButton>
#include <QWindow>

Toolbar::Toolbar(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("toolbar"));
    setFixedHeight(52);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(14, 0, 14, 0);
    layout->setSpacing(10);

    auto *navPill = new QWidget(this);
    navPill->setObjectName(QStringLiteral("navPill"));
    auto *navLayout = new QHBoxLayout(navPill);
    navLayout->setContentsMargins(2, 2, 2, 2);
    navLayout->setSpacing(0);

    m_backButton = new QToolButton(navPill);
    m_backButton->setProperty("navButton", true);
    m_backButton->setAutoRaise(true);
    m_backButton->setIcon(Fs::themedIcon(QStringLiteral("go-previous"),
                                         QStringLiteral("go-previous-symbolic"),
                                         QStyle::SP_ArrowBack));
    m_backButton->setToolTip(tr("Back (Alt+Left)"));
    m_backButton->setEnabled(false);
    connect(m_backButton, &QToolButton::clicked, this, &Toolbar::backRequested);

    auto *separator = new QFrame(navPill);
    separator->setObjectName(QStringLiteral("navSeparator"));
    separator->setFixedWidth(1);
    separator->setFixedHeight(16);

    m_forwardButton = new QToolButton(navPill);
    m_forwardButton->setProperty("navButton", true);
    m_forwardButton->setAutoRaise(true);
    m_forwardButton->setIcon(Fs::themedIcon(QStringLiteral("go-next"),
                                           QStringLiteral("go-next-symbolic"),
                                           QStyle::SP_ArrowForward));
    m_forwardButton->setToolTip(tr("Forward (Alt+Right)"));
    m_forwardButton->setEnabled(false);
    connect(m_forwardButton, &QToolButton::clicked, this, &Toolbar::forwardRequested);

    navLayout->addWidget(m_backButton);
    navLayout->addWidget(separator);
    navLayout->addWidget(m_forwardButton);
    layout->addWidget(navPill, 0, Qt::AlignVCenter);

    m_titleLabel = new QLabel(tr("Home"), this);
    m_titleLabel->setObjectName(QStringLiteral("folderTitle"));
    m_titleLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_titleLabel->setMaximumWidth(360);
    layout->addWidget(m_titleLabel, 0, Qt::AlignVCenter);

    layout->addStretch(1);

    m_searchWrap = new QWidget(this);
    auto *searchLayout = new QHBoxLayout(m_searchWrap);
    searchLayout->setContentsMargins(0, 0, 0, 0);
    searchLayout->setSpacing(0);

    m_searchField = new QLineEdit(m_searchWrap);
    m_searchField->setObjectName(QStringLiteral("searchField"));
    m_searchField->setPlaceholderText(tr("Search"));
    m_searchField->setClearButtonEnabled(true);
    m_searchField->setFixedWidth(190);
    searchLayout->addWidget(m_searchField);
    m_searchWrap->setMaximumWidth(0);
    layout->addWidget(m_searchWrap, 0, Qt::AlignVCenter);

    connect(m_searchField, &QLineEdit::textChanged, this, &Toolbar::searchTextChanged);
    auto *escapeShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), m_searchField);
    escapeShortcut->setContext(Qt::WidgetShortcut);
    connect(escapeShortcut, &QShortcut::activated, this, &Toolbar::searchClosed);

    m_searchAnimation = new QPropertyAnimation(m_searchWrap, "maximumWidth", this);
    m_searchAnimation->setDuration(160);
    m_searchAnimation->setEasingCurve(QEasingCurve::OutCubic);

    auto *viewBox = new QWidget(this);
    auto *viewLayout = new QHBoxLayout(viewBox);
    viewLayout->setContentsMargins(0, 0, 0, 0);
    viewLayout->setSpacing(2);

    m_viewGroup = new QButtonGroup(this);
    m_viewGroup->setExclusive(true);

    struct ViewButton {
        int mode;
        QString name;
        QString icon;
        QString fallbackIcon;
        QStyle::StandardPixmap standard;
        QString tooltip;
    };

    const QVector<ViewButton> viewButtons = {
        {0, tr("Icon View"), QStringLiteral("view-grid"),
         QStringLiteral("view-grid-symbolic"), QStyle::SP_FileDialogListView,
         tr("Icon View (Ctrl+1)")},
        {1, tr("List View"), QStringLiteral("view-list-details"),
         QStringLiteral("view-list-details-symbolic"), QStyle::SP_FileDialogDetailedView,
         tr("List View (Ctrl+2)")},
        {2, tr("Split View"), QStringLiteral("view-split-left-right"),
         QStringLiteral("view-split-left-right-symbolic"), QStyle::SP_FileDialogListView,
         tr("Split View (Ctrl+3)")},
        {3, tr("Gallery View"), QStringLiteral("view-preview"),
         QStringLiteral("view-preview-symbolic"), QStyle::SP_FileDialogContentsView,
         tr("Gallery View (Ctrl+4)")},
    };

    for (const ViewButton &spec : viewButtons) {
        auto *button = new QToolButton(viewBox);
        button->setCheckable(true);
        button->setAutoRaise(true);
        button->setIcon(Fs::themedIcon(spec.icon, spec.fallbackIcon, spec.standard));
        button->setToolTip(spec.tooltip);
        m_viewGroup->addButton(button, spec.mode);
        viewLayout->addWidget(button);
    }

    m_viewGroup->button(0)->setChecked(true);
    connect(m_viewGroup, &QButtonGroup::idClicked, this, &Toolbar::viewModeChanged);
    layout->addWidget(viewBox, 0, Qt::AlignVCenter);

    m_searchButton = new QToolButton(this);
    m_searchButton->setAutoRaise(true);
    m_searchButton->setIcon(Fs::themedIcon(QStringLiteral("edit-find"),
                                          QStringLiteral("edit-find-symbolic"),
                                          QStyle::SP_FileDialogContentsView));
    m_searchButton->setToolTip(tr("Search (Ctrl+F)"));
    connect(m_searchButton, &QToolButton::clicked, this, &Toolbar::searchToggleRequested);
    layout->addWidget(m_searchButton, 0, Qt::AlignVCenter);

    m_sortButton = new QToolButton(this);
    m_sortButton->setAutoRaise(true);
    m_sortButton->setPopupMode(QToolButton::InstantPopup);
    m_sortButton->setIcon(Fs::themedIcon(QStringLiteral("view-sort-ascending"),
                                        QStringLiteral("view-sort-ascending-symbolic"),
                                        QStyle::SP_ArrowDown));
    m_sortButton->setToolTip(tr("Sort"));
    buildSortMenu();
    layout->addWidget(m_sortButton, 0, Qt::AlignVCenter);

    m_emptyTrashButton = new QToolButton(this);
    m_emptyTrashButton->setAutoRaise(true);
    m_emptyTrashButton->setIcon(Fs::themedIcon(QStringLiteral("trash-empty"),
                                               QStringLiteral("edit-clear"),
                                               QStyle::SP_TrashIcon));
    m_emptyTrashButton->setToolTip(tr("Empty Trash"));
    m_emptyTrashButton->setText(tr("Empty Trash"));
    m_emptyTrashButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_emptyTrashButton->setVisible(false);
    connect(m_emptyTrashButton, &QToolButton::clicked, this, &Toolbar::emptyTrashRequested);
    layout->addWidget(m_emptyTrashButton, 0, Qt::AlignVCenter);

    layout->addSpacing(12);
    // Tombol BOS: digambar dari SVG dekorasi KWin yang sama, ikut berubah saat tema diganti.
    m_windowControls = new bos::WindowControls(this);
    layout->addWidget(m_windowControls, 0, Qt::AlignVCenter);
}

void Toolbar::setWindowControlsVisible(bool visible)
{
    if (m_windowControls)
        m_windowControls->setVisible(visible);
}

void Toolbar::buildSortMenu()
{
    auto *menu = new QMenu(this);
    auto *group = new QActionGroup(menu);
    group->setExclusive(true);

    struct SortItem {
        int column;
        QString label;
    };

    const QVector<SortItem> items = {
        {0, tr("Name")},
        {1, tr("Size")},
        {2, tr("Date Modified")},
        {3, tr("Kind")},
    };

    for (const SortItem &item : items) {
        auto *action = new QAction(item.label, menu);
        action->setCheckable(true);
        action->setChecked(item.column == m_sortColumn);
        group->addAction(action);
        connect(action, &QAction::triggered, this, [this, column = item.column]() {
            m_sortColumn = column;
            emit sortRequested(m_sortColumn, m_sortDescending ? Qt::DescendingOrder
                                                              : Qt::AscendingOrder);
        });
        menu->addAction(action);
    }

    menu->addSeparator();

    m_descendingAction = new QAction(tr("Descending"), menu);
    m_descendingAction->setCheckable(true);
    m_descendingAction->setChecked(m_sortDescending);
    connect(m_descendingAction, &QAction::toggled, this, [this](bool checked) {
        m_sortDescending = checked;
        emit sortRequested(m_sortColumn, m_sortDescending ? Qt::DescendingOrder
                                                          : Qt::AscendingOrder);
    });
    menu->addAction(m_descendingAction);

    m_sortButton->setMenu(menu);
}

void Toolbar::setTitle(const QString &title)
{
    m_titleLabel->setText(title);
}

void Toolbar::setCanGoBack(bool can)
{
    m_backButton->setEnabled(can);
}

void Toolbar::setCanGoForward(bool can)
{
    m_forwardButton->setEnabled(can);
}

void Toolbar::setTrashMode(bool enabled)
{
    m_emptyTrashButton->setVisible(enabled);
}

void Toolbar::setViewMode(int mode)
{
    if (auto *button = m_viewGroup->button(mode))
        button->setChecked(true);
}

void Toolbar::setSortState(int column, Qt::SortOrder order)
{
    m_sortColumn = column;
    m_sortDescending = order == Qt::DescendingOrder;

    const QList<QAction *> actions = m_sortButton->menu()->actions();
    if (column >= 0 && column < actions.size() && actions.at(column)->isCheckable()) {
        QSignalBlocker blocker(actions.at(column));
        actions.at(column)->setChecked(true);
    }
    if (m_descendingAction) {
        QSignalBlocker blocker(m_descendingAction);
        m_descendingAction->setChecked(m_sortDescending);
    }
}

bool Toolbar::isSearchVisible() const
{
    return m_searchWrap->maximumWidth() > 0;
}

void Toolbar::focusSearch()
{
    m_searchField->setFocus(Qt::ShortcutFocusReason);
    m_searchField->selectAll();
}

void Toolbar::clearSearch()
{
    m_searchField->clear();
}

void Toolbar::setSearchVisible(bool visible)
{
    animateSearchWidth(visible ? 200 : 0);
    if (visible)
        focusSearch();
}

void Toolbar::animateSearchWidth(int target)
{
    m_searchAnimation->stop();
    m_searchAnimation->setStartValue(m_searchWrap->maximumWidth());
    m_searchAnimation->setEndValue(target);
    m_searchAnimation->start();
}

void Toolbar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        if (QWindow *handle = window()->windowHandle()) {
            handle->startSystemMove();
            return;
        }
    }
    QWidget::mousePressEvent(event);
}

void Toolbar::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        emit titleBarDoubleClicked();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}
