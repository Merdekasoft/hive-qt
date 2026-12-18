#pragma once

class QMenu;
class QWidget;

// Exports the Hive menu tree over com.canonical.dbusmenu and registers it with
// com.canonical.AppMenu.Registrar, so shell global-menu panels can display it.
namespace HiveGlobalMenu
{
// Set X11 window properties that must exist before the window is mapped
// (_NET_WM_WINDOW_TYPE, _NET_WM_DESKTOP_FILE). Safe to call on Wayland.
void prepareWindow(QWidget *window);

// Must be called after the window is shown; all registrar calls are async.
void install(QMenu *rootMenu, QWidget *window);
}
