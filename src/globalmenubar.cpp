#include "globalmenubar.h"
#include "waylandappmenu.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QGuiApplication>
#include <QMenu>
#include <QPointer>
#include <QWidget>

#include <xcb/xcb.h>

#include <cstdlib>
#include <cstring>

#include <dbusmenuexporter.h>

namespace {

constexpr char kMenuPath[] = "/org/bee/hive/MenuBar";
constexpr char kRegistrarService[] = "com.canonical.AppMenu.Registrar";
constexpr char kRegistrarPath[] = "/com/canonical/AppMenu/Registrar";
constexpr char kRegistrarInterface[] = "com.canonical.AppMenu.Registrar";

bool xcbConnection(xcb_connection_t **connection)
{
    if (QGuiApplication::platformName() != QStringLiteral("xcb"))
        return false;
    auto *x11 = qApp->nativeInterface<QNativeInterface::QX11Application>();
    if (!x11 || !x11->connection())
        return false;
    *connection = x11->connection();
    return true;
}

xcb_atom_t internAtom(xcb_connection_t *connection, const char *name)
{
    xcb_intern_atom_cookie_t cookie = xcb_intern_atom(
        connection, 0, static_cast<uint16_t>(std::strlen(name)), name);
    xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(connection, cookie, nullptr);
    const xcb_atom_t atom = reply ? reply->atom : static_cast<xcb_atom_t>(XCB_ATOM_NONE);
    free(reply);
    return atom;
}

void setNormalWindowType(QWidget *window)
{
    xcb_connection_t *connection = nullptr;
    if (!xcbConnection(&connection))
        return;
    const xcb_window_t wid = static_cast<xcb_window_t>(window->winId());

    // KDE's platform theme marks frameless windows as override-redirect, which
    // makes global-menu panels skip them. Keep Qt::FramelessWindowHint but
    // advertise a normal application window to the window manager.
    const xcb_atom_t typeAtom = internAtom(connection, "_NET_WM_WINDOW_TYPE");
    const xcb_atom_t normalAtom = internAtom(connection, "_NET_WM_WINDOW_TYPE_NORMAL");
    if (typeAtom == XCB_ATOM_NONE || normalAtom == XCB_ATOM_NONE)
        return;
    xcb_change_property(connection, XCB_PROP_MODE_REPLACE, wid, typeAtom, XCB_ATOM_ATOM,
                        32, 1, &normalAtom);
    xcb_flush(connection);
}

void setDesktopFileProperty(QWidget *window)
{
    const QByteArray desktopFile = QGuiApplication::desktopFileName().toUtf8();
    if (desktopFile.isEmpty())
        return;

    xcb_connection_t *connection = nullptr;
    if (!xcbConnection(&connection))
        return;
    const xcb_window_t wid = static_cast<xcb_window_t>(window->winId());

    const xcb_atom_t atom = internAtom(connection, "_NET_WM_DESKTOP_FILE");
    if (atom == XCB_ATOM_NONE)
        return;
    xcb_change_property(connection, XCB_PROP_MODE_REPLACE, wid, atom, XCB_ATOM_STRING,
                        8, desktopFile.size(), desktopFile.constData());
    xcb_flush(connection);
}

void setAppMenuProperties(QWidget *window, const QString &service, const QDBusObjectPath &path)
{
    xcb_connection_t *connection = nullptr;
    if (!xcbConnection(&connection))
        return;
    const xcb_window_t wid = static_cast<xcb_window_t>(window->winId());

    const QByteArray serviceName = service.toUtf8();
    const QByteArray objectPath = path.path().toUtf8();
    const xcb_atom_t serviceAtom = internAtom(connection, "_KDE_NET_WM_APPMENU_SERVICE_NAME");
    const xcb_atom_t pathAtom = internAtom(connection, "_KDE_NET_WM_APPMENU_OBJECT_PATH");
    if (serviceAtom != XCB_ATOM_NONE)
        xcb_change_property(connection, XCB_PROP_MODE_REPLACE, wid, serviceAtom, XCB_ATOM_STRING,
                            8, serviceName.size(), serviceName.constData());
    if (pathAtom != XCB_ATOM_NONE)
        xcb_change_property(connection, XCB_PROP_MODE_REPLACE, wid, pathAtom, XCB_ATOM_STRING,
                            8, objectPath.size(), objectPath.constData());
    xcb_flush(connection);
}

} // namespace

namespace HiveGlobalMenu
{

void prepareWindow(QWidget *window)
{
    if (!window)
        return;
    // Menurut EWMH properti ini harus diset sebelum window di-map. Memaksa
    // native window lebih awal di sini disengaja: nilainya jauh lebih penting
    // daripada penundaan pembuatan window.
    setDesktopFileProperty(window);
    setNormalWindowType(window);
}

void install(QMenu *rootMenu, QWidget *window)
{
    if (!rootMenu || !window)
        return;

    static QPointer<DBusMenuExporter> exporter;
    if (!exporter.isNull())
        delete exporter.data();

    // DBusMenuExporter hanya membuat objek DBus lokal; ia tidak memanggil
    // registrar, jadi aman dibuat setelah jendela tampil.
    exporter = new DBusMenuExporter(QString::fromLatin1(kMenuPath), rootMenu);
    exporter->setParent(window);

    // Panel KDE memakai properti X11 ini; service adalah nama unik koneksi
    // kita sendiri, sehingga tidak perlu GetMenuForWindow yang sinkron.
    auto bus = QDBusConnection::sessionBus();
    const bool debug = qEnvironmentVariableIsSet("HIVE_DEBUG_STARTUP");

    // Di Wayland, Window ID Qt bukan XID asli (sering hanya 1), sehingga
    // registrar X11 tidak dapat mengidentifikasi jendela. KWin memakai
    // protokol org_kde_kwin_appmenu yang mengaitkan wl_surface dengan DBus.
    if (QGuiApplication::platformName() == QLatin1String("wayland")) {
        static QPointer<WaylandAppMenu> waylandMenu;
        if (!waylandMenu.isNull())
            delete waylandMenu.data();
        waylandMenu = new WaylandAppMenu(window, bus.baseService(),
                                         QString::fromLatin1(kMenuPath), debug, window);
        if (debug) {
            qInfo().noquote() << "hive global menu: wayland export"
                              << (waylandMenu->isActive() ? "active" : "unavailable");
        }
        return;
    }

    setAppMenuProperties(window, bus.baseService(),
                         QDBusObjectPath(QString::fromLatin1(kMenuPath)));
    if (debug) {
        qInfo().noquote() << "hive global menu: service" << bus.baseService()
                          << "window" << window->winId()
                          << "path" << QString::fromLatin1(kMenuPath);
    }

    // Registrasi ke registrar (dipakai panel non-KDE) harus asinkron dan
    // opsional: aplikasi tetap berjalan normal bila registrar tidak ada.
    auto *iface = bus.interface();
    if (!iface || !iface->isServiceRegistered(QString::fromLatin1(kRegistrarService))) {
        if (debug)
            qInfo().noquote() << "hive global menu: registrar not available, skipped";
        return;
    }

    auto query = QDBusMessage::createMethodCall(
        QString::fromLatin1(kRegistrarService),
        QString::fromLatin1(kRegistrarPath),
        QString::fromLatin1(kRegistrarInterface),
        QStringLiteral("RegisterWindow"));
    // Signature registrar: RegisterWindow(uint windowId, objectpath menuObjectPath).
    query << static_cast<quint32>(window->winId())
          << QDBusObjectPath(QString::fromLatin1(kMenuPath));

    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(query), window);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher,
                     [watcher, debug]() {
        if (debug) {
            const QDBusMessage reply = watcher->reply();
            if (reply.type() == QDBusMessage::ErrorMessage) {
                qInfo().noquote() << "hive global menu: registrar error:"
                                  << reply.errorMessage();
            } else {
                qInfo().noquote() << "hive global menu: registrar accepted";
            }
        }
        watcher->deleteLater();
    });
}

} // namespace HiveGlobalMenu
