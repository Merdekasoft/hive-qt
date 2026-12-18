#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QPropertyAnimation;
class QToolButton;
class QButtonGroup;
class QAction;

namespace bos {
class WindowControls;
}

class Toolbar : public QWidget
{
    Q_OBJECT

public:
    explicit Toolbar(QWidget *parent = nullptr);

    void setTitle(const QString &title);
    void setWindowControlsVisible(bool visible);
    void setCanGoBack(bool can);
    void setCanGoForward(bool can);
    void setTrashMode(bool enabled);
    void setViewMode(int mode);
    void setSortState(int column, Qt::SortOrder order);
    void setSearchVisible(bool visible);
    bool isSearchVisible() const;
    void focusSearch();
    void clearSearch();

signals:
    void backRequested();
    void forwardRequested();
    void viewModeChanged(int mode);
    void searchTextChanged(const QString &text);
    void searchToggleRequested();
    void searchClosed();
    void sortRequested(int column, Qt::SortOrder order);
    void emptyTrashRequested();

    void titleBarDoubleClicked();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    void buildViewSwitcher();
    void buildSortMenu();
    void animateSearchWidth(int target);

    QToolButton *m_backButton = nullptr;
    QToolButton *m_forwardButton = nullptr;
    QLabel *m_titleLabel = nullptr;
    QLineEdit *m_searchField = nullptr;
    QWidget *m_searchWrap = nullptr;
    QPropertyAnimation *m_searchAnimation = nullptr;
    QToolButton *m_searchButton = nullptr;
    QToolButton *m_sortButton = nullptr;
    QToolButton *m_emptyTrashButton = nullptr;
    bos::WindowControls *m_windowControls = nullptr;
    QButtonGroup *m_viewGroup = nullptr;
    QAction *m_descendingAction = nullptr;
    int m_sortColumn = 0;
    bool m_sortDescending = false;
};
