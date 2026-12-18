#include "theme.h"

#include <QApplication>
#include <QDir>
#include <QEvent>
#include <QGuiApplication>
#include <QIcon>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QStyleHints>

#include <xcb/xcb.h>

#include <cstdlib>

namespace {

struct Colors {
    QString windowBg;
    QString windowBorder;
    QString toolbarBg;
    QString toolbarBorder;
    QString sidebarBg;
    QString sidebarBorder;
    QString sidebarText;
    QString sidebarHeader;
    QString sidebarSelected;
    QString sidebarHover;
    QString accent;
    QString pillBg;
    QString pillBorder;
    QString pillActive;
    QString pillHover;
    QString textMain;
    QString textSecondary;
    QString textMuted;
    QString popupBg;
    QString previewBg;
    QString scrollHandle;
    QString scrollHandleHover;
    QString titleBgTop;
    QString titleBgBottom;
};

Colors lightColors()
{
    return {
        QStringLiteral("#FFFFFF"),
        QStringLiteral("rgba(0, 0, 0, 0.13)"),
        QStringLiteral("#FFFFFF"),
        QStringLiteral("rgba(0, 0, 0, 0.07)"),
        QStringLiteral("#EEF0F1"),
        QStringLiteral("rgba(0, 0, 0, 0.12)"),
        QStringLiteral("#1D1D1F"),
        QStringLiteral("#8E8E93"),
        QStringLiteral("#D9D9DE"),
        QStringLiteral("rgba(0, 0, 0, 0.06)"),
        QStringLiteral("#1A7EF5"),
        QStringLiteral("#F5F5F5"),
        QStringLiteral("rgba(0, 0, 0, 0.10)"),
        QStringLiteral("#E3E3E3"),
        QStringLiteral("rgba(0, 0, 0, 0.06)"),
        QStringLiteral("#1D1D1F"),
        QStringLiteral("#6E6E73"),
        QStringLiteral("#8E8E93"),
        QStringLiteral("#FFFFFF"),
        QStringLiteral("#F5F5F5"),
        QStringLiteral("rgba(0, 0, 0, 0.22)"),
        QStringLiteral("rgba(0, 0, 0, 0.36)"),
        QStringLiteral("#F7F7F8"),
        QStringLiteral("#DCDCE0"),
    };
}

Colors darkColors()
{
    return {
        QStringLiteral("#1E1E1E"),
        QStringLiteral("rgba(255, 255, 255, 0.12)"),
        QStringLiteral("#1E1E1E"),
        QStringLiteral("rgba(255, 255, 255, 0.08)"),
        QStringLiteral("#EEF0F1"),
        QStringLiteral("rgba(255, 255, 255, 0.08)"),
        QStringLiteral("#F5F5F7"),
        QStringLiteral("#98989D"),
        QStringLiteral("rgba(255, 255, 255, 0.14)"),
        QStringLiteral("rgba(255, 255, 255, 0.06)"),
        QStringLiteral("#0A84FF"),
        QStringLiteral("#3A3A3C"),
        QStringLiteral("rgba(255, 255, 255, 0.10)"),
        QStringLiteral("#4A4A4C"),
        QStringLiteral("rgba(255, 255, 255, 0.08)"),
        QStringLiteral("#F5F5F7"),
        QStringLiteral("#A1A1A6"),
        QStringLiteral("#86868B"),
        QStringLiteral("#2A2A2D"),
        QStringLiteral("#262628"),
        QStringLiteral("rgba(255, 255, 255, 0.22)"),
        QStringLiteral("rgba(255, 255, 255, 0.34)"),
        QStringLiteral("#4A4A4D"),
        QStringLiteral("#333336"),
    };
}

QString buildStyleSheet(const Colors &c)
{
    QString style = QStringLiteral(R"(
* {
    font-family: "Inter", "Segoe UI", Roboto, "Noto Sans", sans-serif;
    font-size: 13px;
    outline: none;
}
QWidget#hiveWindow, QDialog { background: transparent; }

QWidget#hiveDialogFrame {
    background-color: @windowBg;
    border: 1px solid @windowBorder;
    border-radius: 14px;
}
QDialog[hiveMaximized="true"] QWidget#hiveDialogFrame { border-radius: 0px; }
QDialog[hiveMaximized="true"] QWidget#hiveDialogTitle { border-top-left-radius: 0px; border-top-right-radius: 0px; }
QWidget#hiveDialogTitle {
    background: qlineargradient(x1:0, y1:0, x2:0, y2:1,
        stop:0 @titleBgTop, stop:1 @titleBgBottom);
    border-top-left-radius: 13px;
    border-top-right-radius: 13px;
    border-bottom: 1px solid @toolbarBorder;
}
QLabel#hiveDialogTitleText { color: @textMain; font-size: 13px; font-weight: 600; }
QWidget#hiveDialogContent { background: transparent; }
QLabel#hiveDialogMessage { background: transparent; color: @textMain; }
QWidget#hiveDialogButtons { background: transparent; }
QWidget#hiveDialogButtons QPushButton {
    background-color: @pillBg;
    border: 1px solid @pillBorder;
    border-radius: 7px;
    padding: 6px 14px;
    color: @textMain;
    min-width: 76px;
}
QWidget#hiveDialogButtons QPushButton:hover { background-color: @pillHover; }
QWidget#hiveDialogButtons QPushButton:default { border-color: @accent; }

/* File properties dialog */
QTabWidget#propertiesTabs::pane {
    background: transparent;
    border: none;
    border-top: 1px solid @toolbarBorder;
    top: -1px;
}
QTabWidget#propertiesTabs QTabBar {
    background: transparent;
}
QTabWidget#propertiesTabs QTabBar::tab {
    background: transparent;
    color: @textSecondary;
    padding: 8px 10px 7px 10px;
    margin-right: 2px;
    border: none;
    border-bottom: 2px solid transparent;
}
QTabWidget#propertiesTabs QTabBar::tab:hover { color: @textMain; }
QTabWidget#propertiesTabs QTabBar::tab:selected {
    color: @textMain;
    border-bottom-color: @accent;
}
QWidget#propertyPage { background: transparent; }
QLabel#propertyTitle { color: @textMain; font-size: 16px; font-weight: 600; }
QLabel#propertySubtitle { color: @textSecondary; }
QLabel[propertyLabel="true"] { color: @textSecondary; background: transparent; }
QLabel[propertyValue="true"] { color: @textMain; background: transparent; }
QLabel[propertySection="true"] { color: @textMain; font-weight: 600; background: transparent; }
QLabel[propertyColumnHeader="true"] { color: @textSecondary; font-size: 12px; background: transparent; }
QLabel[propertyNote="true"] { color: @textMuted; font-size: 12px; background: transparent; }
QFrame[propertyRule="true"] { background-color: @toolbarBorder; border: none; }
QListWidget#openWithList {
    background: transparent;
    border: 1px solid @toolbarBorder;
    border-radius: 8px;
    padding: 4px;
}
QListWidget#openWithList::item {
    color: @textMain;
    padding: 7px 8px;
    border-radius: 6px;
}
QListWidget#openWithList::item:hover { background: @pillHover; }
QListWidget#openWithList::item:selected { background: @pillActive; color: @textMain; }
QCheckBox[propertyCheck="true"] { color: @textMain; spacing: 7px; background: transparent; }
QCheckBox[propertyCheck="true"]::indicator {
    width: 15px;
    height: 15px;
    border-radius: 4px;
    border: 1px solid @pillBorder;
    background: @pillBg;
}
QCheckBox[propertyCheck="true"]::indicator:checked { background: @accent; border-color: @accent; }
QCheckBox[propertyCheck="true"]:hover::indicator { border-color: @accent; }
QCheckBox[propertyCheck="true"]:disabled { color: @textMuted; }

QWidget#windowFrame {
    background-color: transparent;
    border: none;
    border-radius: 12px;
}
QWidget#windowFrame[hiveMaximized="true"] { border-radius: 0px; border: none; background-color: @windowBg; }

QWidget#toolbar {
    background-color: @toolbarBg;
    border-top-right-radius: 12px;
}
QWidget#toolbar[hiveMaximized="true"] {
    border-top-right-radius: 0px;
}
QLabel#folderTitle { color: @textMain; font-size: 14px; font-weight: 600; }

QWidget#sidebarPanel {
    background-color: @sidebarBg;
    border-right: 1px solid @sidebarBorder;
    border-top-left-radius: 12px;
    border-bottom-left-radius: 12px;
}
QWidget#sidebarPanel[hiveMaximized="true"] {
    border-top-left-radius: 0px;
    border-bottom-left-radius: 0px;
}
QScrollArea#sidebarScroll, QWidget#sidebarContainer { background: transparent; border: none; }
QLabel[sidebarHeader="true"] {
    color: @sidebarHeader;
    font-size: 11px;
    font-weight: 700;
    padding: 12px 8px 4px 8px;
}
QPushButton[sidebarRow="true"] {
    text-align: left;
    padding: 5px 8px;
    border: none;
    border-radius: 7px;
    background: transparent;
    color: @sidebarText;
}
QPushButton[sidebarRow="true"]:hover { background-color: @sidebarHover; }
QPushButton[sidebarRow="true"][active="true"] { background-color: @sidebarSelected; }

QWidget#contentPanel { background-color: @windowBg; border-top-right-radius: 12px; border-bottom-right-radius: 12px; }
QWidget#contentPanel[hiveMaximized="true"] { border-top-right-radius: 0px; border-bottom-right-radius: 0px; }
QStackedWidget#viewStack { background-color: @windowBg; }

/* Tanpa compositor X11, translucency dan sudut membulat menghasilkan artefak
   (sudut hitam / isi jendela bocor). Semua sudut dibuat siku. */
QWidget#hiveWindow[hiveCompositing="false"] QWidget#windowFrame,
QWidget#hiveWindow[hiveCompositing="false"] QWidget#toolbar,
QWidget#hiveWindow[hiveCompositing="false"] QWidget#sidebarPanel,
QWidget#hiveWindow[hiveCompositing="false"] QWidget#contentPanel,
QDialog[hiveCompositing="false"] QWidget#hiveDialogFrame {
    border-radius: 0px;
}

QToolButton {
    border: none;
    border-radius: 6px;
    padding: 4px;
    color: @textMain;
    background: transparent;
}
QToolButton:hover { background-color: @pillHover; }
QToolButton:pressed { background-color: @pillActive; }
QToolButton:checked { background-color: @pillActive; }
QToolButton:disabled { color: @textMuted; }
QToolButton::menu-indicator { image: none; width: 0px; }

QWidget#navPill {
    background-color: @pillBg;
    border: 1px solid @pillBorder;
    border-radius: 7px;
}
QToolButton[navButton="true"] { padding: 3px 6px; }
QFrame#navSeparator { background-color: @pillBorder; border: none; }

QLineEdit#searchField {
    background-color: @pillBg;
    border: 1px solid @pillBorder;
    border-radius: 7px;
    padding: 5px 10px;
    color: @textMain;
    selection-background-color: @sidebarSelected;
    selection-color: @textMain;
}
QLineEdit#searchField:focus { border: 1px solid @accent; }

/* Form dialog Connect to Server */
QLineEdit[hiveField="true"], QSpinBox[hiveField="true"], QComboBox[hiveField="true"] {
    background-color: @pillBg;
    border: 1px solid @pillBorder;
    border-radius: 7px;
    padding: 5px 10px;
    color: @textMain;
    selection-background-color: @sidebarSelected;
    selection-color: @textMain;
}
QLineEdit[hiveField="true"]:focus, QSpinBox[hiveField="true"]:focus,
QComboBox[hiveField="true"]:focus {
    border: 1px solid @accent;
}
QLineEdit[hiveField="true"]:disabled, QSpinBox[hiveField="true"]:disabled,
QComboBox[hiveField="true"]:disabled {
    color: @textMuted;
}
QSpinBox[hiveField="true"] { padding-right: 2px; }
QSpinBox[hiveField="true"]::up-button, QSpinBox[hiveField="true"]::down-button {
    width: 15px;
    border: none;
    background: transparent;
}
QComboBox[hiveField="true"] { padding-right: 4px; }
QComboBox[hiveField="true"]::drop-down { border: none; width: 22px; }
QComboBox[hiveField="true"] QAbstractItemView {
    background-color: @popupBg;
    border: 1px solid @windowBorder;
    border-radius: 8px;
    padding: 4px;
    color: @textMain;
    selection-background-color: @sidebarSelected;
    selection-color: @textMain;
    outline: none;
}
QLabel#hiveFormLabel { color: @textSecondary; background: transparent; }
QLabel[hiveFieldNote="true"] { color: @textSecondary; background: transparent; }
QLabel[hiveFieldNote="true"][error="true"] { color: #E5484D; }
QCheckBox#hiveRemember { color: @textSecondary; spacing: 6px; background: transparent; }
QCheckBox#hiveRemember::indicator {
    width: 15px;
    height: 15px;
    border-radius: 4px;
    border: 1px solid @pillBorder;
    background: @pillBg;
}
QCheckBox#hiveRemember::indicator:checked { background: @accent; border-color: @accent; }
QCheckBox#hiveRemember:hover::indicator { border-color: @accent; }
QPushButton#hivePillButton {
    background-color: @pillBg;
    border: 1px solid @pillBorder;
    border-radius: 7px;
    padding: 5px 12px;
    color: @textMain;
}
QPushButton#hivePillButton:hover { background-color: @pillHover; }
QPushButton#hivePillButton:disabled { color: @textMuted; }

QListView, QTableView, QTreeView {
    background: transparent;
    border: none;
    color: @textMain;
}
QListView::item { border-radius: 7px; padding: 4px; }
QListView::item:hover { background-color: @sidebarHover; }
QListView::item:selected { background-color: @sidebarSelected; color: @textMain; }
QTableView::item { padding: 2px 8px; border: none; }
QTableView::item:hover { background-color: @sidebarHover; }
QTableView::item:selected { background-color: @sidebarSelected; color: @textMain; }
QHeaderView { background: transparent; border: none; }
QHeaderView::section {
    background: transparent;
    border: none;
    border-bottom: 1px solid @toolbarBorder;
    padding: 6px 8px;
    color: @textSecondary;
    font-weight: 600;
}
QTableCornerButton::section { background: transparent; border: none; }
QListView[pane="true"] { border-right: 1px solid @toolbarBorder; }
QSplitter::handle { background-color: @toolbarBorder; margin: 0px; }
QWidget#columnPane { border-top: 1px solid @toolbarBorder; border-bottom: 1px solid @toolbarBorder; }

QWidget#galleryPreview { background-color: @previewBg; border-radius: 8px; }
QLabel#galleryCaption { color: @textSecondary; }
QListView#galleryStrip { background: transparent; border: none; }
QListView#galleryStrip::item { padding: 4px; border: 2px solid transparent; border-radius: 8px; }
QListView#galleryStrip::item:selected {
    background-color: @gallerySelected;
    border: 2px solid @accent;
    color: @textMain;
}

QWidget#breadcrumbBar {
    background-color: @toolbarBg;
    border-top: 1px solid @toolbarBorder;
    border-bottom-right-radius: 12px;
}
QWidget#breadcrumbBar[hiveMaximized="true"] {
    border-bottom-right-radius: 0px;
}
QToolButton[crumb="true"] {
    color: @textSecondary;
    padding: 2px 6px;
    font-size: 12px;
    border-radius: 5px;
}
QToolButton[crumb="true"]:hover { color: @textMain; background-color: @pillHover; }
QToolButton[crumb="true"][current="true"] { color: @textMain; font-weight: 600; }
QLabel#crumbSeparator { color: @textMuted; }
QLabel#itemCount { color: @textMuted; font-size: 11px; padding-right: 4px; }
QStackedWidget#pathStack, QWidget#crumbPage, QWidget#pathEditorPage {
    background: transparent;
    border: none;
}
QLineEdit#pathEditor {
    background: transparent;
    border: 1px solid transparent;
    border-radius: 5px;
    padding: 0 2px;
    color: @textMain;
    font-size: 12px;
    selection-background-color: @sidebarSelected;
    selection-color: @textMain;
}
QLineEdit#pathEditor:focus { border: 1px solid @accent; }
QLineEdit#pathEditor[invalid="true"] { border: 1px solid #E5484D; }
QListView#pathCompleterPopup {
    background-color: @popupBg;
    border: 1px solid @windowBorder;
    border-radius: 8px;
    padding: 4px;
    color: @textMain;
    selection-background-color: @sidebarSelected;
    selection-color: @textMain;
    outline: none;
}
QListView#pathCompleterPopup::item { padding: 5px 8px; border-radius: 6px; }

/* Hidden scrollbars: scrolling still works via wheel/trackpad/keys */
QScrollBar:vertical, QScrollBar:horizontal {
    background: transparent;
    width: 0px;
    height: 0px;
    margin: 0px;
}
QScrollBar::handle:vertical, QScrollBar::handle:horizontal,
QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page {
    background: transparent;
    width: 0px; height: 0px;
    border: none;
}

QScrollArea { background: transparent; border: none; }
QScrollArea > QWidget > QWidget { background: transparent; }

QMenuBar { background-color: @toolbarBg; color: @textMain; border-bottom: 1px solid @toolbarBorder; }
QMenuBar::item { padding: 4px 10px; border-radius: 5px; background: transparent; }
QMenuBar::item:selected { background-color: @pillHover; }

QToolTip {
    background-color: @popupBg;
    color: @textMain;
    border: 1px solid @windowBorder;
    padding: 4px 6px;
}
QSizeGrip { width: 14px; height: 14px; background: transparent; }
)");

    const QList<QPair<QString, QString>> tokens = {
        {QStringLiteral("@windowBg"), c.windowBg},
        {QStringLiteral("@windowBorder"), c.windowBorder},
        {QStringLiteral("@toolbarBg"), c.toolbarBg},
        {QStringLiteral("@toolbarBorder"), c.toolbarBorder},
        {QStringLiteral("@sidebarBg"), c.sidebarBg},
        {QStringLiteral("@sidebarBorder"), c.sidebarBorder},
        {QStringLiteral("@sidebarText"), c.sidebarText},
        {QStringLiteral("@sidebarHeader"), c.sidebarHeader},
        {QStringLiteral("@sidebarSelected"), c.sidebarSelected},
        {QStringLiteral("@gallerySelected"), c.sidebarSelected},
        {QStringLiteral("@sidebarHover"), c.sidebarHover},
        {QStringLiteral("@accent"), c.accent},
        {QStringLiteral("@pillBg"), c.pillBg},
        {QStringLiteral("@pillBorder"), c.pillBorder},
        {QStringLiteral("@pillActive"), c.pillActive},
        {QStringLiteral("@pillHover"), c.pillHover},
        {QStringLiteral("@textMain"), c.textMain},
        {QStringLiteral("@textSecondary"), c.textSecondary},
        {QStringLiteral("@textMuted"), c.textMuted},
        {QStringLiteral("@popupBg"), c.popupBg},
        {QStringLiteral("@previewBg"), c.previewBg},
        {QStringLiteral("@scrollHandle"), c.scrollHandle},
        {QStringLiteral("@scrollHandleHover"), c.scrollHandleHover},
        {QStringLiteral("@titleBgTop"), c.titleBgTop},
        {QStringLiteral("@titleBgBottom"), c.titleBgBottom},
    };

    for (const auto &token : tokens)
        style.replace(token.first, token.second);

    return style;
}

} // namespace

ThemeManager &ThemeManager::instance()
{
    static ThemeManager manager;
    return manager;
}

namespace {

} // namespace

void polishPopupMenu(QMenu *menu)
{
    if (!menu)
        return;
    // HiveStyle menggambar menu (panel + border + item) sendiri.
    menu->setAttribute(Qt::WA_TranslucentBackground, true);
    menu->setAutoFillBackground(false);
}

bool ThemeManager::compositingAvailable()
{
    static const bool available = []() -> bool {
        if (QGuiApplication::platformName() != QStringLiteral("xcb"))
            return true;

        auto *x11 = qApp->nativeInterface<QNativeInterface::QX11Application>();
        if (!x11 || !x11->connection())
            return true;

        xcb_connection_t *connection = x11->connection();
        xcb_screen_iterator_t screen = xcb_setup_roots_iterator(xcb_get_setup(connection));
        for (int number = 0; screen.rem; ++number, xcb_screen_next(&screen)) {
            const QByteArray atomName =
                QByteArrayLiteral("_NET_WM_CM_S") + QByteArray::number(number);
            xcb_intern_atom_cookie_t atomCookie =
                xcb_intern_atom(connection, 0, static_cast<uint16_t>(atomName.size()),
                                atomName.constData());
            xcb_intern_atom_reply_t *atomReply =
                xcb_intern_atom_reply(connection, atomCookie, nullptr);
            if (!atomReply)
                return true;
            const xcb_atom_t atom = atomReply->atom;
            std::free(atomReply);
            if (atom == XCB_ATOM_NONE)
                continue;

            xcb_get_selection_owner_cookie_t ownerCookie =
                xcb_get_selection_owner(connection, atom);
            xcb_get_selection_owner_reply_t *ownerReply =
                xcb_get_selection_owner_reply(connection, ownerCookie, nullptr);
            if (!ownerReply)
                return true;
            const bool owned = ownerReply->owner != XCB_NONE;
            std::free(ownerReply);
            if (owned)
                return true;
        }
        // Tidak ada selection owner compositor di layar mana pun.
        return false;
    }();
    return available;
}

ThemeManager::ThemeManager(QObject *parent)
    : QObject(parent)
{
    m_dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
}

void ThemeManager::applyFromSystem()
{
    const bool dark = QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
    if (dark != m_dark || qApp->styleSheet().isEmpty()) {
        m_dark = dark;
        apply();
    }
}

void ThemeManager::apply()
{
    // Keep icon theme fixed to Breeze as requested.
    const QString wanted = m_dark ? QStringLiteral("breeze-dark")
                                  : QStringLiteral("breeze");
    if (QDir(QStringLiteral("/usr/share/icons/") + wanted).exists())
        QIcon::setThemeName(wanted);
    else
        QIcon::setThemeName(QStringLiteral("breeze"));
    QIcon::setFallbackThemeName(QStringLiteral("hicolor"));

    qApp->setStyleSheet(buildStyleSheet(m_dark ? darkColors() : lightColors()));
    emit changed();
}
