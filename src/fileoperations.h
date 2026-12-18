#pragma once

#include <functional>

#include <QIcon>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QStyle>
#include <QUrl>

class QFileInfo;

namespace Fs {

// Return false from the callback to abort the copy. done/total are bytes.
using CopyProgressCallback = std::function<bool(qint64 done, qint64 total)>;
qint64 totalSizeOfPath(const QString &path);

QString formatSize(qint64 bytes);
QString kindForFile(const QFileInfo &info);
QIcon iconForEntry(bool isDir, const QString &suffix, const QUrl &url);
// Embedded Hive icon for one of the eight standard XDG folders.
// Returns a null icon for any other directory.
QIcon standardFolderIcon(const QUrl &url);
// Path resource SVG untuk folder standar (mis. ":/hive/folder-documents.svg"),
// atau string kosong bila folder bukan salah satu folder standar.
QString standardFolderIconResource(const QUrl &url);
QIcon iconForDesktopFile(const QString &desktopFilePath);
QIcon appImageIcon(const QString &appImagePath);
QIcon imageThumbnail(const QString &imagePath, int size = 96);

QIcon themedIcon(const QString &name, QStyle::StandardPixmap fallback);
QIcon themedIcon(const QString &name, const QString &fallbackName, QStyle::StandardPixmap fallback);

QUrl normalize(const QUrl &url);
QUrl parentOf(const QUrl &url);
QString folderTitle(const QUrl &url);
QList<QPair<QString, QUrl>> breadcrumb(const QUrl &url);
bool isImageSuffix(const QString &suffix);
bool isVideoSuffix(const QString &suffix);
bool isAudioSuffix(const QString &suffix);
bool isPdfSuffix(const QString &suffix);
// Thumbnail halaman pertama PDF (dirender dengan pdftoppm/poppler-utils).
QIcon pdfThumbnail(const QString &pdfPath, int size = 128);
QIcon videoThumbnail(const QString &videoPath, int size = 128);
QIcon audioCoverThumbnail(const QString &audioPath, int size = 128);
// true bila file audio punya cover art nyata (embedded/folder/bMusic/online).
// false berarti memakai ikon audio fallback -> jangan gambar border kotak.
bool audioHasCoverArt(const QString &audioPath, int size = 128);
QString audioCoverCachePath(const QString &audioPath, int size = 128);

bool isAppImageFile(const QUrl &url);
bool isInApplicationsFolder(const QUrl &url);
// true bila file .desktop ini milik pengguna (bisa dihapus tanpa root).
bool isUserDesktopEntry(const QString &desktopFilePath);
// Path executable yang dirujuk Exec dari file .desktop ini (kosong bila tak ada /
// tak terbaca). Dipakai untuk menemukan AppImage milik entri terintegrasi Hive.
QString appImageExecutableForDesktop(const QString &desktopFilePath);
// Hapus file AppImage yang terpasang di ~/Applications (integrasi Hive saja;
// path di luar ~/Applications atau bukan AppImage ditolak).
bool uninstallAppImage(const QString &appImagePath, QString *error = nullptr);
// Hapus entri .desktop integrasi Hive milik AppImage ini (Exec menunjuk
// AppImage tersebut); true bila ada entri yang terhapus.
bool removeIntegratedDesktopEntry(const QString &appImagePath);
// Bersihkan sisa integrasi Hive untuk satu AppImage: entri .desktop yang
// Exec-nya menunjuk AppImage tersebut + ikon appimage_<sanitized>.png.
// Dipakai oleh uninstall dan jalur hapus permanen biasa (deleteSelected/
// Empty Trash) agar tidak ada aplikasi hantu di menu setelah file-nya hilang.
// Hanya menyentuh AppImage di ~/Applications; path lain dibiarkan.
void cleanupIntegratedAppImage(const QString &appImagePath);
// Pembersihan otomatis menyeluruh (dipanggil saat Hive start): hapus entri
// integrasi Hive (.desktop bermarker X-AppImage-IntegratedBy=Hive, atau
// pola appimage_*.desktop untuk entri lama) yang Exec-nya menunjuk AppImage
// di ~/Applications yang sudah tidak ada lagi dan tidak sedang menunggu di
// Trash, beserta ikon appimage_*.png miliknya. Juga hapus ikon appimage_*.png
// yatim yang tidak direferensikan entri manapun dan tidak punya AppImage
// se-stem di ~/Applications. Entri non-Hive, entri dengan target hidup,
// dan item Trash tidak disentuh. Mengembalikan jumlah item yang dibersihkan.
int cleanupOrphanedAppImageIntegrations();
// Nama paket Debian pemilik file, kosong bila file bukan dari paket.
QString packageOwningPath(const QString &path);
// Id launcher Plasma ("applications:<file>.desktop") untuk file .desktop ini.
// Entri di luar folder aplikasi XDG disalin ke ~/.local/share/applications
// supaya Plasma bisa meresolusinya.
bool taskManagerLauncherId(const QString &desktopFilePath, QString *launcherId,
                           QString *error = nullptr);
// Pin aplikasi .desktop ke task manager Plasma (icontasks/taskmanager).
bool pinToTaskManager(const QString &desktopFilePath, QString *error = nullptr);
bool runAppImage(const QString &path, QString *error = nullptr);
QString extractAppImageContents(const QString &path, QString *error = nullptr);
QString integrateAppImage(const QString &path, QString *error = nullptr);
QString appImageInstallDestination(const QString &sourcePath);
bool installAppImageToApplications(const QString &sourcePath, QString *appName,
                                   QString *destPath, QString *error = nullptr);
// Launch an application described by a .desktop file (Desktop Entry Exec).
bool launchDesktopFile(const QString &desktopFilePath, QString *error = nullptr);
void openFile(const QUrl &url);

// BeeRAR integration: detect archives and launch it detached from the file manager.
bool isArchiveFile(const QUrl &url);
QString beeRARExecutable();
bool runBeeRAR(const QStringList &args, QString *error = nullptr);

// UniqueName keeps the existing "name (copy)" behavior. Replace overwrites an
// existing destination and is only used after the user confirms the warning.
enum class ExistingPolicy { UniqueName, Replace };

bool copyFileOrDir(const QString &src, const QString &dstDir, QString *error = nullptr,
                   const CopyProgressCallback &progress = {},
                   ExistingPolicy existing = ExistingPolicy::UniqueName);
bool moveFileOrDir(const QString &src, const QString &dstDir, QString *error = nullptr,
                   const CopyProgressCallback &progress = {},
                   ExistingPolicy existing = ExistingPolicy::UniqueName);
bool linkFileOrDir(const QString &src, const QString &dstDir, QString *error = nullptr);
bool copyUrlsToDir(const QList<QUrl> &urls, const QUrl &destDir, Qt::DropAction action,
                   QString *error = nullptr, ExistingPolicy existing = ExistingPolicy::UniqueName);
QUrl trashRootUrl();
QUrl trashUrlForLocalPath(const QString &localPath);
QString localPathForUrl(const QUrl &url);
QList<QUrl> localUrlsFor(const QList<QUrl> &urls);
QString trashFilesDirectory();
QString trashInfoDirectory();
void ensureTrashDirectories();
bool isTrashUrl(const QUrl &url);
QString trashedLocalPath(const QUrl &url);
bool isTrashDirectory(const QUrl &url);
bool isInTrash(const QUrl &url);
QString trashOriginalPath(const QString &trashedFilePath);
void removeTrashInfoFor(const QString &trashedFilePath);
bool isTrashEmpty();
bool emptyTrash(QString *error = nullptr);
bool restoreFromTrash(const QList<QUrl> &urls, QString *error = nullptr);
bool moveToTrash(const QList<QUrl> &urls, QString *error = nullptr);
bool deletePermanently(const QList<QUrl> &urls, QString *error = nullptr);
bool renameEntry(const QUrl &url, const QString &newName, QString *error = nullptr);
bool createNewFolder(const QUrl &dir, QString *error = nullptr, QString *createdName = nullptr);
bool openTerminal(const QString &dir, QString *error = nullptr);
QString defaultDesktopForPath(const QString &path);
QString appNameForDesktop(const QString &desktopPath);
bool openWithDesktop(const QString &desktopPath, const QString &filePath, QString *error = nullptr);
bool openFileWith(const QString &path, const QString &program, QString *error = nullptr);

QString defaultApplicationForMime(const QString &mimeType);

} // namespace Fs
