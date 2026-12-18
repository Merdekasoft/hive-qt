cmake_minimum_required(VERSION 3.21)

project(hive VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Concurrent Network Svg DBus)

find_package(dbusmenu-lxqt REQUIRED)
find_package(X11 REQUIRED)
find_package(KF6KIO REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)

# Protokol native KDE untuk menu global Wayland. Berkas protokol digenerate
# dengan wayland-scanner dan disimpan agar build tidak bergantung pada paket
# plasma-wayland-protocols.
add_library(hive-wayland-appmenu STATIC
    src/waylandappmenu.cpp src/waylandappmenu.h
    src/wayland/appmenu-protocol.c src/wayland/appmenu-client-protocol.h
)
target_include_directories(hive-wayland-appmenu PUBLIC src)
target_link_libraries(hive-wayland-appmenu PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    PkgConfig::WAYLAND_CLIENT
)
target_link_libraries(hive-wayland-appmenu PRIVATE Qt6::GuiPrivate)

qt_standard_project_setup()

# Tombol jendela mengikuti tema dekorasi KWin (BOS/BOSWin) lewat pustaka kecil tanpa titlebar bawaan.
set(BOS_BUILD_EXAMPLE OFF CACHE BOOL "Bangun aplikasi contoh bos-window-controls" FORCE)
add_subdirectory(qt-integration)

qt_add_executable(hive
    src/main.cpp
    assets/resources.qrc
    src/mainwindow.cpp      src/mainwindow.h
    src/appimageinstaller.cpp src/appimageinstaller.h
    src/hivedialog.cpp       src/hivedialog.h
    src/hivemessagebox.cpp   src/hivemessagebox.h
    src/propertiesdialog.cpp src/propertiesdialog.h
    src/toolbar.cpp         src/toolbar.h
    src/trafficlights.cpp   src/trafficlights.h
    src/sidebar.cpp         src/sidebar.h
    src/breadcrumbbar.cpp   src/breadcrumbbar.h
    src/directorymodel.cpp  src/directorymodel.h
    src/iconview.cpp        src/iconview.h
    src/folderdropanimator.cpp src/folderdropanimator.h
    src/hivestyle.cpp       src/hivestyle.h
    src/listview.cpp        src/listview.h
    src/columnsview.cpp     src/columnsview.h
    src/galleryview.cpp     src/galleryview.h
    src/theme.cpp
    src/overlayscroll.cpp           src/theme.h
    src/overlayscroll.h
    src/fileoperations.cpp  src/fileoperations.h
    src/remote.cpp          src/remote.h
    src/remotemounts.cpp    src/remotemounts.h
    src/connecttoserverdialog.cpp src/connecttoserverdialog.h
    src/globalmenubar.cpp   src/globalmenubar.h
    src/singleinstance.cpp  src/singleinstance.h
)

target_link_libraries(hive PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Concurrent
    Qt6::Network
    Qt6::Svg
    Qt6::DBus
    dbusmenu-lxqt
    X11::xcb
    bos-window-controls
    KF6::KIOCore
    hive-wayland-appmenu
)

set_target_properties(hive PROPERTIES OUTPUT_NAME hive-qt)
install(TARGETS hive RUNTIME DESTINATION bin)
install(FILES assets/hive.svg
        DESTINATION share/icons/hicolor/scalable/apps
        RENAME hive-qt.svg)
install(FILES org.bee.hive.qt.desktop DESTINATION share/applications)

install(FILES packaging/copyright DESTINATION share/doc/hive-qt)
find_program(HIVE_GZIP gzip REQUIRED)
set(HIVE_PACKAGING_DOCS
  "${CMAKE_CURRENT_BINARY_DIR}/packaging/changelog.Debian.gz"
  "${CMAKE_CURRENT_BINARY_DIR}/packaging/hive-qt.1.gz"
)
add_custom_command(
  OUTPUT ${HIVE_PACKAGING_DOCS}
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/packaging"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_CURRENT_SOURCE_DIR}/packaging/changelog"
          "${CMAKE_CURRENT_BINARY_DIR}/packaging/changelog"
  COMMAND ${HIVE_GZIP} -9 -n -f "${CMAKE_CURRENT_BINARY_DIR}/packaging/changelog"
  COMMAND ${CMAKE_COMMAND} -E rename
          "${CMAKE_CURRENT_BINARY_DIR}/packaging/changelog.gz"
          "${CMAKE_CURRENT_BINARY_DIR}/packaging/changelog.Debian.gz"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_CURRENT_SOURCE_DIR}/packaging/hive-qt.1"
          "${CMAKE_CURRENT_BINARY_DIR}/packaging/hive-qt.1"
  COMMAND ${HIVE_GZIP} -9 -n -f "${CMAKE_CURRENT_BINARY_DIR}/packaging/hive-qt.1"
  DEPENDS packaging/changelog packaging/hive-qt.1
  VERBATIM
)
add_custom_target(hive_packaging_docs ALL DEPENDS ${HIVE_PACKAGING_DOCS})
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/packaging/changelog.Debian.gz"
        DESTINATION share/doc/hive-qt)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/packaging/hive-qt.1.gz"
        DESTINATION share/man/man1)

# --- Paket Debian: cmake --build build && (cd build && cpack -G DEB) ---
set(CPACK_GENERATOR "DEB")
set(CPACK_PACKAGE_NAME "hive-qt")
set(CPACK_PACKAGE_VENDOR "BEE")
set(CPACK_PACKAGE_CONTACT "BEE <maintainer@bee.org>")
set(CPACK_PACKAGE_VERSION "0.1.0")
set(CPACK_DEBIAN_PACKAGE_VERSION "0.1.0-17")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Modern Qt 6 Widgets file manager")
set(CPACK_PACKAGE_DESCRIPTION "Frameless and theme-aware file manager with icon, list,
columns and gallery views. Supports history navigation, trash, inline
rename, a global menu, and BeeRAR archive actions in the file context
menu.")
set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://bee.org/hive")
set(CPACK_DEBIAN_PACKAGE_DEPENDS "hicolor-icon-theme")
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "beerar (>= 1.0.0), desktop-file-utils")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA
    "${CMAKE_CURRENT_SOURCE_DIR}/packaging/postinst;${CMAKE_CURRENT_SOURCE_DIR}/packaging/postrm")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_STRIP_FILES TRUE)
include(CPack)

enable_testing()
find_package(Qt6 COMPONENTS Test QUIET)
if(Qt6Test_FOUND)
  qt_add_executable(hive-clip-repro tests/clipboard_repro.cpp
    src/mainwindow.cpp src/mainwindow.h
    src/appimageinstaller.cpp src/appimageinstaller.h
    src/hivedialog.cpp       src/hivedialog.h
    src/hivemessagebox.cpp   src/hivemessagebox.h
    src/propertiesdialog.cpp src/propertiesdialog.h
    src/toolbar.cpp src/toolbar.h
    src/trafficlights.cpp src/trafficlights.h
    src/sidebar.cpp src/sidebar.h
    src/breadcrumbbar.cpp src/breadcrumbbar.h
    src/directorymodel.cpp src/directorymodel.h
    src/iconview.cpp src/iconview.h
    src/folderdropanimator.cpp src/folderdropanimator.h
    src/hivestyle.cpp       src/hivestyle.h
    src/listview.cpp src/listview.h
    src/columnsview.cpp src/columnsview.h
    src/galleryview.cpp src/galleryview.h
    src/theme.cpp src/theme.h
    src/overlayscroll.cpp src/overlayscroll.h
    src/fileoperations.cpp src/fileoperations.h
    src/remote.cpp src/remote.h
    src/remotemounts.cpp src/remotemounts.h
    src/connecttoserverdialog.cpp src/connecttoserverdialog.h
    src/globalmenubar.cpp src/globalmenubar.h
    assets/resources.qrc
  )
  target_include_directories(hive-clip-repro PRIVATE src)
  target_link_libraries(hive-clip-repro PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Concurrent Qt6::Network Qt6::Svg Qt6::Test Qt6::DBus dbusmenu-lxqt X11::xcb bos-window-controls KF6::KIOCore hive-wayland-appmenu)

  qt_add_executable(hive-gui-repro tests/gui_repro.cpp
    src/mainwindow.cpp src/mainwindow.h
    src/appimageinstaller.cpp src/appimageinstaller.h
    src/hivedialog.cpp       src/hivedialog.h
    src/hivemessagebox.cpp   src/hivemessagebox.h
    src/propertiesdialog.cpp src/propertiesdialog.h
    src/toolbar.cpp src/toolbar.h
    src/trafficlights.cpp src/trafficlights.h
    src/sidebar.cpp src/sidebar.h
    src/breadcrumbbar.cpp src/breadcrumbbar.h
    src/directorymodel.cpp src/directorymodel.h
    src/iconview.cpp src/iconview.h
    src/folderdropanimator.cpp src/folderdropanimator.h
    src/hivestyle.cpp       src/hivestyle.h
    src/listview.cpp src/listview.h
    src/columnsview.cpp src/columnsview.h
    src/galleryview.cpp src/galleryview.h
    src/theme.cpp src/theme.h
    src/overlayscroll.cpp src/overlayscroll.h
    src/fileoperations.cpp src/fileoperations.h
    src/remote.cpp src/remote.h
    src/remotemounts.cpp src/remotemounts.h
    src/connecttoserverdialog.cpp src/connecttoserverdialog.h
    src/globalmenubar.cpp src/globalmenubar.h
    assets/resources.qrc
  )
  target_include_directories(hive-gui-repro PRIVATE src)
  target_link_libraries(hive-gui-repro PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Concurrent Qt6::Network Qt6::Svg Qt6::Test Qt6::DBus dbusmenu-lxqt X11::xcb bos-window-controls KF6::KIOCore hive-wayland-appmenu)

  qt_add_executable(hive-remote-repro tests/remote_repro.cpp
    src/mainwindow.cpp src/mainwindow.h
    src/appimageinstaller.cpp src/appimageinstaller.h
    src/hivedialog.cpp       src/hivedialog.h
    src/hivemessagebox.cpp   src/hivemessagebox.h
    src/propertiesdialog.cpp src/propertiesdialog.h
    src/toolbar.cpp src/toolbar.h
    src/trafficlights.cpp src/trafficlights.h
    src/sidebar.cpp src/sidebar.h
    src/breadcrumbbar.cpp src/breadcrumbbar.h
    src/directorymodel.cpp src/directorymodel.h
    src/iconview.cpp src/iconview.h
    src/folderdropanimator.cpp src/folderdropanimator.h
    src/hivestyle.cpp       src/hivestyle.h
    src/listview.cpp src/listview.h
    src/columnsview.cpp src/columnsview.h
    src/galleryview.cpp src/galleryview.h
    src/theme.cpp src/theme.h
    src/overlayscroll.cpp src/overlayscroll.h
    src/fileoperations.cpp src/fileoperations.h
    src/remote.cpp src/remote.h
    src/remotemounts.cpp src/remotemounts.h
    src/connecttoserverdialog.cpp src/connecttoserverdialog.h
    src/globalmenubar.cpp src/globalmenubar.h
    assets/resources.qrc
  )
  target_include_directories(hive-remote-repro PRIVATE src)
  target_link_libraries(hive-remote-repro PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Concurrent Qt6::Network Qt6::Svg Qt6::Test Qt6::DBus dbusmenu-lxqt X11::xcb bos-window-controls KF6::KIOCore hive-wayland-appmenu)

  add_test(NAME remote-repro COMMAND hive-remote-repro)

endif()


