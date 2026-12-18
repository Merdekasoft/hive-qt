#include "mainwindow.h"
#include "singleinstance.h"
#include "theme.h"
#include "fileoperations.h"
#include "hivestyle.h"

#include <QApplication>
#include <QCursor>
#include <QDebug>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QScreen>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTimer>
#include <QUrl>
#include <QWindow>

namespace {

QUrl targetFromArgument(const QString &arg)
{
    QUrl candidate;
    if (arg.startsWith(QStringLiteral("trash:"), Qt::CaseInsensitive)
        || arg.startsWith(QStringLiteral("recentlyused:"), Qt::CaseInsensitive)) {
        candidate = Fs::normalize(QUrl(arg));
    } else if (arg.startsWith(QLatin1Char('/'))) {
        candidate = Fs::normalize(QUrl::fromLocalFile(arg));
    } else {
        const QUrl direct(arg);
        if (direct.isValid() && !direct.scheme().isEmpty())
            candidate = Fs::normalize(direct);
        else
            candidate = Fs::normalize(
                QUrl::fromUserInput(arg, QDir::currentPath(), QUrl::AssumeLocalFile));
    }
    return candidate;
}

// Argumen berupa berkas yang sudah ada dibuka lewat aplikasi eksternal,
// bukan ditampilkan sebagai isi folder.
bool isOpenableFile(const QUrl &url)
{
    if (url.isEmpty() || !(url.isLocalFile() || Fs::isTrashUrl(url)))
        return false;
    const QFileInfo fi(Fs::localPathForUrl(url));
    return fi.exists() && fi.isFile();
}

} // namespace

int main(int argc, char *argv[])
{
    QElapsedTimer startupTimer;
    startupTimer.start();

    QApplication app(argc, argv);
    HiveStyle::install();

    const bool startupDebug = qEnvironmentVariableIsSet("HIVE_DEBUG_STARTUP");
    const auto logStartup = [&startupTimer, startupDebug](const char *phase) {
        if (startupDebug) {
            qInfo().noquote()
                << QStringLiteral("hive startup: %1 (+%2 ms)")
                       .arg(QString::fromLatin1(phase))
                       .arg(startupTimer.elapsed());
        }
    };
    logStartup("QApplication ready");
    QApplication::setApplicationName(QStringLiteral("Hive"));
    QApplication::setApplicationDisplayName(QStringLiteral("Hive"));
    QApplication::setOrganizationName(QStringLiteral("BEE"));
    QApplication::setOrganizationDomain(QStringLiteral("bee.org"));
    QApplication::setDesktopFileName(QStringLiteral("org.bee.hive.qt"));
    QIcon appIcon = QIcon::fromTheme(QStringLiteral("system-file-manager"));
    if (appIcon.isNull())
        appIcon = QIcon(QStringLiteral(":/hive/hive.svg"));
    QApplication::setWindowIcon(appIcon);

    // Force Breeze icon theme.
    QStringList iconPaths = QIcon::themeSearchPaths();
    const QStringList extraIconPaths = {
        QStringLiteral("/usr/share/icons"),
        QDir::homePath() + QStringLiteral("/.local/share/icons"),
    };
    for (const QString &path : extraIconPaths) {
        if (!iconPaths.contains(path))
            iconPaths.append(path);
    }
    QIcon::setThemeSearchPaths(iconPaths);
    QIcon::setThemeName(QStringLiteral("breeze"));
    QIcon::setFallbackThemeName(QStringLiteral("hicolor"));

    const QStringList args = app.arguments();
    const QString arg = args.size() > 1 ? args.at(1) : QString();
    const QUrl requested = arg.isEmpty() ? QUrl() : targetFromArgument(arg);
    const bool openFile = isOpenableFile(requested);

    // Single instance: instance kedua hanya meneruskan permintaan (URL/berkas)
    // ke instance pertama lalu keluar. Ini menggantikan perilaku GApplication
    // pada Hive GTK asli dan mencegah jendela identik bertumpuk.
    SingleInstance instance;
    const QString payload =
        (requested.isValid() && !requested.isEmpty()) ? requested.toString() : QString();
    if (!instance.start(payload))
        return 0;

    // Tidak ada instance lain dan argumennya berkas: buka dengan handler
    // eksternal seperti perilaku sebelumnya.
    if (openFile) {
        Fs::openFile(requested);
        return 0;
    }

    // Pembersihan otomatis: entri integrasi AppImage Hive yang AppImage-nya
    // sudah hilang (dihapus di luar Hive / versi lama) dibersihkan diam-diam
    // agar tidak ada aplikasi hantu di menu. Item Trash & target hidup aman.
    Fs::cleanupOrphanedAppImageIntegrations();

    ThemeManager &theme = ThemeManager::instance();
    QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged,
                     &theme, [&theme](Qt::ColorScheme) { theme.applyFromSystem(); });
    theme.applyFromSystem();
    logStartup(ThemeManager::compositingAvailable() ? "compositing available"
                                                    : "compositing unavailable (opaque fallback)");

    const QUrl start =
        (requested.isValid() && !requested.isEmpty())
            ? requested
            : QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::HomeLocation));

    MainWindow window(start);
    logStartup("MainWindow constructed");

    const auto handleRequest = [&window](const QString &request) {
        const QUrl target = request.isEmpty() ? QUrl() : targetFromArgument(request);
        if (isOpenableFile(target)) {
            Fs::openFile(target);
            window.present();
        } else if (target.isValid() && !target.isEmpty()) {
            window.present(target);
        } else {
            window.present();
        }
    };

    QObject::connect(&instance, &SingleInstance::activated, &window, handleRequest);

    window.present();
    logStartup("window presented");

    // Permintaan yang tiba sebelum koneksi sinyal terpasang.
    if (instance.hasPending())
        handleRequest(instance.takePending());

    // Selalu pusatkan jendela saat dibuka. Pilih layar dari posisi kursor
    // agar multi-monitor terasa wajar. Dicoba beberapa kali karena ukuran
    // frame bisa baru stabil setelah window ter-map (terutama Wayland).
    const auto centerOnScreen = [&window]() {
        if (!window.isVisible() || window.isMaximized() || window.isFullScreen())
            return;
        QScreen *screen = QGuiApplication::screenAt(QCursor::pos());
        if (!screen)
            screen = window.screen();
        if (!screen)
            screen = QGuiApplication::primaryScreen();
        if (!screen)
            return;
        const QRect available = screen->availableGeometry();
        const QSize size = window.size();
        if (size.isEmpty())
            return;
        const QPoint topLeft = available.center() - QPoint(size.width() / 2, size.height() / 2);
        window.move(topLeft);
        if (QWindow *wh = window.windowHandle())
            wh->setPosition(topLeft);
    };
    QTimer::singleShot(0, &window, centerOnScreen);
    QTimer::singleShot(50, &window, [centerOnScreen, logStartup]() {
        centerOnScreen();
        logStartup("window centered");
    });

    return app.exec();
}
