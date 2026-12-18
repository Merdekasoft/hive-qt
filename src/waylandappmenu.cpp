#include "waylandappmenu.h"

#include "wayland/appmenu-client-protocol.h"

#include <QDebug>
#include <QGuiApplication>
#include <QWindow>
#include <QWidget>

#include <qpa/qplatformnativeinterface.h>

#include <wayland-client.h>

#include <algorithm>
#include <cstring>

namespace {

const wl_registry_listener kRegistryListener = {
    WaylandAppMenu::registryGlobal,
    WaylandAppMenu::registryGlobalRemove,
};

} // namespace

WaylandAppMenu::WaylandAppMenu(QWidget *window, const QString &service,
                               const QString &objectPath, bool debug, QObject *parent)
    : QObject(parent)
    , m_window(window)
    , m_service(service)
    , m_objectPath(objectPath)
    , m_debug(debug)
{
    if (!m_window || QGuiApplication::platformName() != QLatin1String("wayland"))
        return;

    auto *platform = QGuiApplication::platformNativeInterface();
    if (!platform)
        return;

    m_display = static_cast<wl_display *>(
        platform->nativeResourceForIntegration("display"));
    if (!m_display)
        return;

    // Paksa native window sudah ada agar wl_surface bisa diperoleh. Window ID
    // hasil winId() tidak dipakai di jalur Wayland.
    m_window->winId();
    QWindow *handle = m_window->windowHandle();
    if (!handle)
        return;

    m_surface = static_cast<wl_surface *>(
        platform->nativeResourceForWindow("surface", handle));
    if (!m_surface) {
        if (m_debug)
            qInfo().noquote() << "hive global menu: no wl_surface available";
        return;
    }

    m_queue = wl_display_create_queue(m_display);
    m_registry = wl_display_get_registry(m_display);
    if (!m_queue || !m_registry)
        return;

    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_registry), m_queue);
    wl_registry_add_listener(m_registry, &kRegistryListener, this);

    // Registry baru belum tentu sudah menerima daftar global. Roundtrip pada
    // event queue sendiri tidak men-dispatch event queue milik Qt, jadi aman
    // dilakukan singkat setelah jendela tampil.
    wl_display_flush(m_display);
    if (wl_display_roundtrip_queue(m_display, m_queue) < 0) {
        if (m_debug)
            qInfo().noquote() << "hive global menu: wayland roundtrip failed";
        return;
    }

    if (m_debug) {
        if (m_manager) {
            qInfo().noquote() << "hive global menu: wayland appmenu manager version"
                              << m_managerVersion << "surface"
                              << static_cast<const void *>(m_surface);
        } else {
            qInfo().noquote() << "hive global menu: "
                                 "org_kde_kwin_appmenu_manager not available";
        }
    }
}

WaylandAppMenu::~WaylandAppMenu()
{
    if (m_appMenu) {
        org_kde_kwin_appmenu_release(m_appMenu);
        m_appMenu = nullptr;
    }
    if (m_manager) {
        if (m_managerVersion >= 2)
            org_kde_kwin_appmenu_manager_release(m_manager);
        else
            wl_proxy_destroy(reinterpret_cast<wl_proxy *>(m_manager));
        m_manager = nullptr;
    }
    if (m_display)
        wl_display_flush(m_display);
    if (m_registry) {
        wl_registry_destroy(m_registry);
        m_registry = nullptr;
    }
    if (m_queue) {
        wl_event_queue_destroy(m_queue);
        m_queue = nullptr;
    }
}

void WaylandAppMenu::registryGlobal(void *data, wl_registry *registry, uint32_t name,
                                    const char *interface, uint32_t version)
{
    auto *self = static_cast<WaylandAppMenu *>(data);
    if (!self || !interface)
        return;
    if (std::strcmp(interface, org_kde_kwin_appmenu_manager_interface.name) == 0)
        self->bindManager(registry, name, version);
}

void WaylandAppMenu::registryGlobalRemove(void *data, wl_registry *, uint32_t)
{
    Q_UNUSED(data);
}

void WaylandAppMenu::bindManager(wl_registry *registry, uint32_t name, uint32_t version)
{
    if (m_manager)
        return;

    m_managerName = name;
    m_managerVersion = std::min<uint32_t>(version, 2);
    m_manager = static_cast<org_kde_kwin_appmenu_manager *>(wl_registry_bind(
        registry, name, &org_kde_kwin_appmenu_manager_interface, m_managerVersion));
    if (!m_manager)
        return;
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_manager), m_queue);

    if (!m_surface)
        return;

    m_appMenu = org_kde_kwin_appmenu_manager_create(m_manager, m_surface);
    if (!m_appMenu)
        return;
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_appMenu), m_queue);

    // String protokol harus Latin-1 sesuai spesifikasi DBus.
    const QByteArray service = m_service.toLatin1();
    const QByteArray path = m_objectPath.toLatin1();
    org_kde_kwin_appmenu_set_address(m_appMenu, service.constData(), path.constData());
    wl_display_flush(m_display);

    if (m_debug) {
        qInfo().noquote() << "hive global menu: wayland address" << m_service
                          << m_objectPath;
    }
}
