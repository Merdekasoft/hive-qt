#pragma once

#include <QObject>
#include <QString>

class QMenu;

void polishPopupMenu(QMenu *menu);

class ThemeManager : public QObject
{
    Q_OBJECT

public:
    static ThemeManager &instance();

    bool dark() const { return m_dark; }

    // True di X11 hanya bila ada compositor (_NET_WM_CM_Sn). Di Wayland selalu
    // true. Dipakai untuk mematikan translucency/sudut membulat saat compositing
    // mati agar tidak muncul artefak hitam.
    static bool compositingAvailable();

    void applyFromSystem();
    void apply();

signals:
    void changed();

private:
    explicit ThemeManager(QObject *parent = nullptr);

    bool m_dark = false;
};
