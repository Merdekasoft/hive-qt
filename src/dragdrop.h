#pragma once

#include <QAbstractItemView>
#include <QApplication>
#include <QCursor>
#include <QDrag>
#include <QDropEvent>
#include <QEvent>
#include <QFileIconProvider>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QIcon>
#include <QList>
#include <QMimeData>
#include <QModelIndex>
#include <QObject>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPoint>
#include <QUrl>
#include <QWidget>
#include <algorithm>
#include <functional>

// Shared clipboard/drag MIME handling so every view behaves like a file manager.
namespace DragDrop {

// Satu kejadian drop, lengkap dengan posisi layar dan view penerimanya.
// globalPos dihitung dari QDropEvent (viewport()->mapToGlobal), bukan dari
// QCursor::pos() yang bisa basi saat drag.
struct DropInfo {
    QList<QUrl> urls;
    QUrl dest;
    Qt::DropAction action = Qt::CopyAction;
    QPoint globalPos;
    QWidget *source = nullptr;
    bool showMenu = false;
};

// Apakah drop ini harus memunculkan menu Copy/Move/Link Here. Menu hanya
// ditampilkan tanpa modifier dan pada platform yang benar-benar interaktif.
inline bool dropShowsActionMenu(const QDropEvent *event)
{
    if (!event)
        return false;
    if (event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier))
        return false;
    const QString platform = QGuiApplication::platformName();
    return platform != QLatin1String("offscreen") && platform != QLatin1String("minimal");
}

inline QByteArray encodeUrls(const QByteArray &verb, const QList<QUrl> &urls)
{
    QByteArray data = verb;
    for (const QUrl &url : urls)
        data += '\n' + url.toEncoded();
    return data;
}

inline QMimeData *createMime(const QList<QUrl> &urls, Qt::DropAction action)
{
    auto *mime = new QMimeData;
    mime->setUrls(urls);
    const bool cut = action == Qt::MoveAction;
    mime->setData(QStringLiteral("x-special/gnome-copied-files"),
                  encodeUrls(cut ? "cut" : "copy", urls));
    mime->setData(QStringLiteral("application/x-kde-cutselection"),
                  cut ? encodeUrls("cut", urls) : QByteArray("0"));
    return mime;
}

inline bool mimeWantsMove(const QMimeData *mime)
{
    if (!mime)
        return false;
    const QByteArray kde = mime->data(QStringLiteral("application/x-kde-cutselection"));
    if (!kde.isEmpty())
        return kde.startsWith("cut") || kde.startsWith("1");
    const QByteArray gnome = mime->data(QStringLiteral("x-special/gnome-copied-files"));
    return gnome.startsWith("cut");
}

inline Qt::DropAction actionFor(const QDropEvent *event,
                                Qt::DropAction fallback = Qt::CopyAction)
{
    const Qt::KeyboardModifiers mods = event->modifiers();
    if (mods & Qt::ShiftModifier)
        return Qt::MoveAction;
    if (mods & Qt::AltModifier)
        return Qt::LinkAction;
    if (mods & Qt::ControlModifier)
        return Qt::CopyAction;
    if (mimeWantsMove(event->mimeData()))
        return Qt::MoveAction;
    const Qt::DropAction proposed = event->dropAction();
    if (proposed == Qt::CopyAction || proposed == Qt::MoveAction || proposed == Qt::LinkAction)
        return proposed;
    return fallback;
}

inline QPixmap decorationPixmap(const QModelIndex &index, int size)
{
    const QVariant deco = index.data(Qt::DecorationRole);
    QPixmap pm;
    if (deco.canConvert<QIcon>())
        pm = deco.value<QIcon>().pixmap(size, size);
    else if (deco.canConvert<QPixmap>())
        pm = deco.value<QPixmap>();
    if (!pm.isNull() && (pm.width() > size || pm.height() > size))
        pm = pm.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (pm.isNull()) {
        QFileIconProvider provider;
        pm = provider.icon(QFileIconProvider::File).pixmap(size, size);
    }
    return pm;
}

// Pixmap drag yang mengikuti pointer (termasuk thumbnail gambar/video yang
// sudah disediakan model lewat DecorationRole).
inline QPixmap dragPixmap(const QModelIndexList &indexes, int iconSize = 96)
{
    QList<QModelIndex> items;
    for (const QModelIndex &idx : indexes) {
        if (idx.isValid() && idx.column() == 0)
            items.append(idx);
        if (items.size() >= 4)
            break;
    }
    if (items.isEmpty())
        return QPixmap();

    const qreal dpr = qApp->devicePixelRatio();
    const int count = items.size();
    const int stack = (count > 1) ? (count - 1) * 10 : 0;
    const int badgeH = (count > 1) ? 22 : 0;
    const int w = iconSize + stack + 10;
    const int h = iconSize + stack + badgeH + 10;

    QPixmap canvas(QSize(int(w * dpr), int(h * dpr)));
    canvas.setDevicePixelRatio(dpr);
    canvas.fill(Qt::transparent);

    QPainter p(&canvas);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    // Gambar tumpukan dari belakang ke depan.
    for (int i = count - 1; i >= 0; --i) {
        const int offset = i * 10;
        const QRect rect(offset + 4, offset + 4, iconSize, iconSize);
        QPixmap pm = decorationPixmap(items.at(i), iconSize);
        if (pm.isNull())
            continue;

        // Bayangan lembut agar thumbnail/file terlihat "terangkat".
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, 35));
        p.drawRoundedRect(rect.translated(0, 2), 8, 8);

        QPainterPath clip;
        clip.addRoundedRect(rect, 8, 8);
        p.save();
        p.setClipPath(clip);
        p.fillRect(rect, QColor(255, 255, 255, 30));
        const QSize scaled = pm.size().scaled(rect.size(), Qt::KeepAspectRatio);
        const QPoint topLeft(rect.center().x() - scaled.width() / 2,
                             rect.center().y() - scaled.height() / 2);
        p.drawPixmap(QRect(topLeft, scaled), pm);
        p.restore();

        p.setPen(QColor(255, 255, 255, 120));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(rect, 8, 8);
    }

    if (count > 1) {
        const QString label = QString::number(indexes.size());
        QFont font = p.font();
        font.setBold(true);
        font.setPointSize(qMax(8, font.pointSize() - 1));
        p.setFont(font);
        const QFontMetrics fm(font);
        const int bw = qMax(22, fm.horizontalAdvance(label) + 12);
        const QRect badge(w - bw - 2, h - badgeH - 2, bw, 20);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(52, 120, 246));
        p.drawRoundedRect(badge, 10, 10);
        p.setPen(Qt::white);
        p.drawText(badge, Qt::AlignCenter, label);
    }

    p.end();
    return canvas;
}

// Hilangkan badge (+) bawaan drag tanpa membuat pointer hilang.
inline void setDragCursorNoBadge(QDrag *drag)
{
    // Jangan pakai pixmap 1x1 transparan: itu membuat pointer tampak hilang.
    QPixmap cursor(24, 24);
    cursor.fill(Qt::transparent);
    QPainter p(&cursor);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    static const QPointF pts[] = {
        QPointF(4, 2), QPointF(4, 17), QPointF(8.2, 13.2),
        QPointF(11.2, 20.0), QPointF(13.2, 19.1), QPointF(10.2, 12.4),
        QPointF(15.5, 12.4)
    };
    path.moveTo(pts[0]);
    for (int i = 1; i < 7; ++i) path.lineTo(pts[i]);
    path.closeSubpath();
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 235));
    p.drawPath(path);
    QPainterPath inner;
    static const QPointF innerPts[] = {
        QPointF(5.2, 4.2), QPointF(5.2, 14.4), QPointF(8.4, 11.6),
        QPointF(11.3, 18.2), QPointF(12.0, 17.9), QPointF(9.0, 11.2),
        QPointF(13.0, 11.2)
    };
    inner.moveTo(innerPts[0]);
    for (int i = 1; i < 7; ++i) inner.lineTo(innerPts[i]);
    inner.closeSubpath();
    p.setBrush(QColor(30, 30, 30, 245));
    p.drawPath(inner);
    p.end();
    drag->setDragCursor(cursor, Qt::CopyAction);
    drag->setDragCursor(cursor, Qt::MoveAction);
    drag->setDragCursor(cursor, Qt::LinkAction);
}


// QDrag yang tahan terhadap bug Qt Wayland (terlihat pada Qt 6.8.2, coredump
// QWaylandDrag::finishDrag -> QBasicDrag::eventFilter -> QObject::deleteLater
// -> SIGSEGV).
//
// Plugin Wayland memanggil deleteLater() pada QDrag dari beberapa jalur
// (drop, finished, cancelled). Karena QDrag::exec() menjalankan nested event
// loop, DeferredDelete bisa dieksekusi saat drag masih berjalan; QBasicDrag
// lalu menyimpan pointer beku dan crash pada finishDrag berikutnya.
//
// Selama exec() berjalan event DeferredDelete untuk objek ini ditahan. Bila
// platform memang sudah meminta penghapusan, permintaan itu dijadwalkan ulang
// setelah exec() kembali. Penghapusan tidak dilakukan bila tidak ada
// permintaan, karena di X11 QXcbDrag masih memakai QDrag untuk melayani
// permintaan data XDND setelah drop (handleFinished/timer transaksi).
// Parent dipindah ke QApplication supaya drag tidak ikut mati bila view sumber
// dihapus oleh navigasi yang dipicu drop.
class SafeDrag : public QDrag
{
public:
    explicit SafeDrag(QWidget *source)
        : QDrag(source)
    {
        setParent(qApp);
    }

    Qt::DropAction exec(Qt::DropActions supportedActions = Qt::MoveAction)
    {
        return execGuarded(supportedActions, Qt::IgnoreAction);
    }

    Qt::DropAction exec(Qt::DropActions supportedActions, Qt::DropAction defaultAction)
    {
        return execGuarded(supportedActions, defaultAction);
    }

protected:
    bool event(QEvent *event) override
    {
        if (m_inExec && event->type() == QEvent::DeferredDelete) {
            m_deleteRequested = true;
            return true;
        }
        return QDrag::event(event);
    }

private:
    Qt::DropAction execGuarded(Qt::DropActions supportedActions, Qt::DropAction defaultAction)
    {
        m_inExec = true;
        m_deleteRequested = false;
        const Qt::DropAction result = QDrag::exec(supportedActions, defaultAction);
        m_inExec = false;
        if (m_deleteRequested) {
            m_deleteRequested = false;
            // Jalankan di iterasi event loop berikutnya, setelah drag loop
            // benar-benar selesai, bukan di tengah stack platform.
            QMetaObject::invokeMethod(this, [this]() { deleteLater(); },
                                      Qt::QueuedConnection);
        }
        return result;
    }

    bool m_inExec = false;
    bool m_deleteRequested = false;
};

class DropTargetFilter : public QObject
{
public:
    explicit DropTargetFilter(QAbstractItemView *view)
        : QObject(view)
        , m_view(view)
    {
    }

    std::function<QUrl(const QPoint &)> destination;
    std::function<void(const DropInfo &)> dropped;

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove) {
            auto *dragEvent = static_cast<QDragMoveEvent *>(event);
            if (dragEvent->mimeData() && dragEvent->mimeData()->hasUrls()) {
                dragEvent->acceptProposedAction();
                return true;
            }
        } else if (event->type() == QEvent::Drop) {
            auto *dropEvent = static_cast<QDropEvent *>(event);
            const QMimeData *mime = dropEvent->mimeData();
            if (!mime || !mime->hasUrls())
                return false;

            const QPoint viewportPos = viewportPosition(watched, dropEvent->position().toPoint());
            const QUrl dest = destination ? destination(viewportPos) : QUrl();
            if (!dest.isValid() || (!dest.isLocalFile() && dest.scheme() != QLatin1String("trash"))) {
                dropEvent->ignore();
                return true;
            }

            DropInfo info;
            info.urls = mime->urls();
            info.dest = dest;
            info.action = actionFor(dropEvent);
            info.globalPos = globalPosition(watched, viewportPos);
            info.source = m_view ? static_cast<QWidget *>(m_view)
                                 : qobject_cast<QWidget *>(watched);
            info.showMenu = dropShowsActionMenu(dropEvent);

            if (info.showMenu)
                dropEvent->setDropAction(Qt::IgnoreAction);
            else
                dropEvent->setDropAction(info.action);
            dropEvent->accept();

            if (dropped)
                dropped(info);
            return true;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QPoint viewportPosition(QObject *watched, const QPoint &pos) const
    {
        if (m_view && watched == m_view)
            return m_view->viewport()->mapFrom(m_view, pos);
        return pos;
    }

    QPoint globalPosition(QObject *watched, const QPoint &viewportPos) const
    {
        if (m_view)
            return m_view->viewport()->mapToGlobal(viewportPos);
        if (auto *widget = qobject_cast<QWidget *>(watched))
            return widget->mapToGlobal(viewportPos);
        return viewportPos;
    }

    QAbstractItemView *m_view = nullptr;
};

} // namespace DragDrop
