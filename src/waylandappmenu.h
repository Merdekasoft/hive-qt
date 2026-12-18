#pragma once

#include <QObject>
#include <QString>

#include <cstdint>

class QWidget;
struct wl_display;
struct wl_event_queue;
struct wl_registry;
struct wl_surface;
struct org_kde_kwin_appmenu;
struct org_kde_kwin_appmenu_manager;

// Menghubungkan jendela Qt Wayland ke antarmuka com.canonical.dbusmenu lewat
// protokol native KWin (org_kde_kwin_appmenu). Protokol ini memakai wl_surface,
// bukan Window ID X11 yang di Wayland hanya berupa angka sintetis.
class WaylandAppMenu : public QObject
{
    Q_OBJECT
public:
    WaylandAppMenu(QWidget *window, const QString &service,
                   const QString &objectPath, bool debug, QObject *parent = nullptr);
    ~WaylandAppMenu() override;

    bool isActive() const { return m_appMenu != nullptr; }

    // Callback C untuk wl_registry; bersifat internal.
    static void registryGlobal(void *data, wl_registry *registry, uint32_t name,
                               const char *interface, uint32_t version);
    static void registryGlobalRemove(void *data, wl_registry *registry, uint32_t name);

private:
    void bindManager(wl_registry *registry, uint32_t name, uint32_t version);

    QWidget *m_window = nullptr;
    QString m_service;
    QString m_objectPath;
    bool m_debug = false;

    wl_display *m_display = nullptr;
    wl_event_queue *m_queue = nullptr;
    wl_registry *m_registry = nullptr;

    org_kde_kwin_appmenu_manager *m_manager = nullptr;
    org_kde_kwin_appmenu *m_appMenu = nullptr;
    wl_surface *m_surface = nullptr;
    uint32_t m_managerName = 0;
    uint32_t m_managerVersion = 0;
};
