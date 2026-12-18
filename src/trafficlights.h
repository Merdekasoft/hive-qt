#pragma once

#include <QWidget>

class QAbstractButton;

class TrafficLights : public QWidget
{
    Q_OBJECT

public:
    explicit TrafficLights(QWidget *parent = nullptr);

    void setMaximized(bool maximized);

signals:
    void closeClicked();
    void minimizeClicked();
    void zoomClicked();

private:
    QAbstractButton *m_zoomButton = nullptr;
    bool m_maximized = false;
};
