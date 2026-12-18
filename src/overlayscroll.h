#pragma once
#include <QObject>
#include <QPointer>
class QAbstractScrollArea;
class QTimer;
class OverlayScroll : public QObject {
    Q_OBJECT
public:
    static void install(QAbstractScrollArea *area);
protected:
    bool eventFilter(QObject *obj, QEvent *event) override;
private:
    explicit OverlayScroll(QAbstractScrollArea *area);
    void showBars();
    void hideBars();
    QPointer<QAbstractScrollArea> m_area;
    QTimer *m_timer = nullptr;
};
