#pragma once

#include <QModelIndex>
#include <QObject>
#include <QPersistentModelIndex>
#include <QRect>
#include <QString>
#include <QUrl>

class QAbstractItemView;
class QMimeData;
class QPainter;
class QRectF;
class QSvgRenderer;
class QVariantAnimation;

// Painter folder vektor yang dipakai animasi drop folder biasa. Dibuat publik
// agar dialog AppImage bisa memakai artwork dan gerakan flap yang sama.
namespace FolderArtwork {
void paint(QPainter *painter, const QRectF &rect, qreal progress,
           QSvgRenderer *emboss);
}

// Menampilkan animasi folder terbuka saat file/folder di-drag di atas sebuah
// folder di dalam view. Animasi digambar langsung oleh view (lihat paint())
// supaya tetap menyatu dengan latar item dan tidak butuh widget overlay.
class FolderDropAnimator : public QObject
{
public:
    explicit FolderDropAnimator(QAbstractItemView *view);
    ~FolderDropAnimator() override;

    // Digambar oleh view setelah item-item selesai digambar.
    void paint(QPainter *painter);

    // Lepas kondisi "folder terbuka" setelah drop. Dipanggil pemilik view saat
    // menu drop (Copy/Move/Link Here) sudah ditutup atau operasi langsung
    // selesai, supaya folder tetap terlihat terbuka selama menu tampil.
    void releaseDrop();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QPoint viewportPosition(QObject *watched, const QPoint &pos) const;
    void updateHover(const QPoint &viewportPos, const QMimeData *mime);
    void setEmbossResource(const QUrl &folderUrl);
    void animateTo(qreal target);
    void updateRepaint();
    QRect decorationRect(const QModelIndex &index) const;

    QAbstractItemView *m_view = nullptr;
    QVariantAnimation *m_animation = nullptr;
    QSvgRenderer *m_embossRenderer = nullptr;
    QString m_embossResource;
    QPersistentModelIndex m_index;
    QRect m_lastRect;
    qreal m_progress = 0.0;
    qreal m_target = 0.0;
    // Drop pada folder menahan animasi terbuka sampai releaseDrop() dipanggil,
    // karena setelah drop biasanya muncul menu aksi yang menutupi folder.
    bool m_heldAfterDrop = false;
};
