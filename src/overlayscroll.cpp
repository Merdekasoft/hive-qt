#include "overlayscroll.h"
#include <QAbstractScrollArea>
#include <QCursor>
#include <QStyle>
#include <QEvent>
#include <QScrollBar>
#include <QTimer>

void OverlayScroll::install(QAbstractScrollArea *area) {
    if (!area) return;
    new OverlayScroll(area);
}

OverlayScroll::OverlayScroll(QAbstractScrollArea *area) : QObject(area), m_area(area) {
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(900);
    connect(m_timer, &QTimer::timeout, this, &OverlayScroll::hideBars);
    area->installEventFilter(this);
    if (area->viewport()) area->viewport()->installEventFilter(this);
    hideBars();
}

static void setActive(QAbstractScrollArea *area, bool active) {
    if (!area) return;
    if (area->property("scrollActive").toBool() == active) return;
    area->setProperty("scrollActive", active);
    for (QScrollBar *b : {area->verticalScrollBar(), area->horizontalScrollBar()}) {
        if (!b) continue;
        b->setProperty("scrollActive", active);
        b->style()->unpolish(b);
        b->style()->polish(b);
        b->update();
    }
}

void OverlayScroll::showBars() {
    if (!m_area) return;
    setActive(m_area, true);
    m_timer->start();
}

void OverlayScroll::hideBars() {
    if (!m_area) return;
    const QPoint g = QCursor::pos();
    for (QScrollBar *b : {m_area->verticalScrollBar(), m_area->horizontalScrollBar()}) {
        if (!b || !b->isVisible()) continue;
        QWidget *pw = b->parentWidget();
        if (pw && b->geometry().contains(pw->mapFromGlobal(g))) {
            m_timer->start();
            return;
        }
    }
    setActive(m_area, false);
}

bool OverlayScroll::eventFilter(QObject *obj, QEvent *event) {
    if (!m_area) return QObject::eventFilter(obj, event);
    switch (event->type()) {
    case QEvent::Wheel:
    case QEvent::Enter:
    case QEvent::HoverEnter:
        showBars(); break;
    case QEvent::Leave:
    case QEvent::HoverLeave:
        if (m_timer) m_timer->start();
        break;
    default: break;
    }
    return QObject::eventFilter(obj, event);
}
