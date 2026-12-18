# Hive (Qt 6 Widgets)

Port **Qt6 / C++** dari file manager Hive (versi asli: Rust + GTK4 di folder `../hive`).
Proyek ini sengaja **tidak** bergantung pada KDE Frameworks, jadi bisa dipakai di desktop
GNOME, LXQt, XFCE, Plasma, atau session lain yang mendukung Qt 6.

![Hive Icon View](screenshots/hive-icon.png)
*Ikon View - mode grid 4 kolom*

![Hive AppImage Integration](screenshots/hive-list.png)
*AppImage Integration - List View dengan global menu, file associations, dan install seperti DMG macOS*

## Fitur Utama

### Antarmuka
- **Window frameless** 1144×726 (min 700×450), sudut membulat 12px, custom window controls
  (merah/kuning/hijau dengan simbol saat hover): drag dari toolbar, `QSizeGrip` di kanan bawah.
- **Unified toolbar** 52px: navigasi back/forward, judul folder, search bar animasi, switcher
  4 mode, menu sorting (Nama/Ukuran/Tanggal/Jenis + descending), toggle dark mode.
- **Sidebar** dengan kategori Favorites dan Locations, item aktif di-highlight.
- **Breadcrumb path bar** di bawah window + jumlah item.
- **4 mode tampilan**:
  - **Icon** — grid 4 kolom dengan ikon dan label lengkap.
  - **List** — tabel Nama / Ukuran / Tanggal Modifikasi / Jenis, sorting klik header.
  - **Columns** — Miller columns; klik folder menambah pane, double-click menavigasi.
  - **Gallery** — preview besar + filmstrip thumbnail, mendukung gambar (PNG/JPEG/WebP/dll).
- Dark/light mengikuti skema warna sistem Qt (`QStyleHints::colorScheme`), bisa di-toggle manual.
- History back/forward, parent directory, refresh, hidden files, pencarian nama.
- Ikon mengikuti Breeze (terpasang) dengan fallback tema sistem/Qt.
- Lokasi **Applications** menampilkan file `.desktop` dan meluncurkan aplikasi langsung dari `Exec` (termasuk field code `%`, `TryExec`, `Path`, dan `Terminal`).
- Di tampilan file, folder biasa memakai folder kuning Hive yang diberikan (diperbesar ~18%). Delapan folder standar (Desktop/Documents/Downloads/Music/Pictures/Public/Templates/Videos) memakai folder yang sama dengan simbol Breeze yang diukir halus di tengahnya, bukan kotak tempelan. Sidebar tetap memakai ikon Breeze.

### Global Menu & Desktop Integration

Menu diekspor melalui protokol `com.canonical.dbusmenu` menggunakan `libdbusmenu-lxqt` dan mendaftar ke `com.canonical.AppMenu.Registrar`. Untuk panel berbasis X11, Hive men-set `_NET_WM_DESKTOP_FILE`, `_KDE_NET_WM_APPMENU_SERVICE_NAME`, dan `_KDE_NET_WM_APPMENU_OBJECT_PATH` agar nama aplikasi dan menunya dikenali. Jenis jendela dinormalisasi ke `_NET_WM_WINDOW_TYPE_NORMAL` agar panel tidak mengabaikan jendela; tip `Qt::FramelessWindowHint` tetap dipakai, jadi Hive tidak memakai title bar sistem.

Menu bar `File`, `Edit`, `View`, `Go`, dan `Help` dibuat dengan `QMenuBar` dan diekspor ke penyedia global menu sistem. Menu bar tetap tampil di dalam jendela Hive.

### AppImage Integration

Hive mendukung distribusi via **AppImage** dengan integrasi desktop penuh:

- **Desktop entry** terintegrasi (`org.bee.hive.qt.desktop`) dengan MIME type `inode/directory` untuk membuka folder langsung dari file manager.
- **Icon theme** tersemat (hive.svg) agar konsisten di semua desktop environment.
- **DBusMenu/Global Menu** support: menu bar diekspor ke panel Plasma, XFCE, Budgie, Unity via `libdbusmenu-lxqt` dan `appmenu-gtk-module`.
- **File associations**: `xdg-open` dan `gio open` akan membuka Hive untuk folder.
- **Single instance**: menjalankan `hive-qt` kedua kali akan memfokuskan window yang sudah ada dan membuka path baru di tab/side-pane.
- **Command line**: `hive-qt /path/to/dir` membuka direktori; `hive-qt --new-window` memaksa window baru.
- **AppImage runtime**: tidak memerlukan dependency Qt di sistem host; semua library Qt, plugins (platform, styles, icon engines), dan `libdbusmenu-lxqt` dibundle.

Build AppImage:

```bash
# Butuh: linuxdeploy, linuxdeploy-plugin-qt, appimagetool
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
# Gunakan script packaging (jika tersedia) atau linuxdeploy manual:
linuxdeploy --appdir AppDir -e build/hive-qt -d packaging/org.bee.hive.qt.desktop -i assets/hive.svg
appimagetool AppDir
```

### Shortcuts

| Shortcut | Aksi |
|---|---|
| `Ctrl + 1` | Icon View |
| `Ctrl + 2` | List View |
| `Ctrl + 3` | Columns View |
| `Ctrl + 4` | Gallery View |
| `Ctrl + F` | Buka/tutup search bar |
| `Esc` | Tutup search bar |
| `Alt + Up` | Parent folder |
| `Alt + Left` / `Alt + Right` | Back / Forward |
| `Ctrl + R` / `F5` | Refresh |
| `Ctrl + H` | Tampilkan/sembunyikan file hidden |

## Prasyarat

```bash
# Debian / Ubuntu / Pop!_OS
sudo apt install build-essential cmake ninja-build qt6-base-dev libdbusmenu-lxqt-dev
```

Optional untuk AppImage build:
```bash
sudo apt install linuxdeploy linuxdeploy-plugin-qt appimagetool
```

## Build

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j$(nproc)
./build/hive-qt ~/Documents
```

Atau gunakan script instalasi:

```bash
./install.sh
```

`install.sh` mengompilasi lalu memasang `hive-qt`, desktop entry `org.bee.hive.qt.desktop`, dan `hive.svg` ke `~/.local`.

### Debian Package

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
cpack -G DEB
```

## Struktur Source

```
src/
  main.cpp             entry point + theme/screen setup
  mainwindow.*         navigasi, history, shortcuts, komposisi UI
  toolbar.*            toolbar + window controls + search + sort
  trafficlights.*      tombol merah/kuning/hijau (custom paint)
  sidebar.*            Favorites / Locations
  breadcrumbbar.*      path bar bawah + item count + size grip
  directorymodel.*     model direktori (QFileSystem via QDir)
  iconview.*           grid 4 kolom
  listview.*           tabel multi-kolom
  columnsview.*        Miller columns
  galleryview.*        preview + filmstrip
  fileoperations.*     format ukuran, ikon, MIME, open file
  theme.*              stylesheet light/dark + ikon
```

## Lisensi

GPL-3.0-or-later
