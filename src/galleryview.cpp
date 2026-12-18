#include "galleryview.h"
#include "directorymodel.h"
#include "fileoperations.h"
#include "droplistview.h"
#include "icondelegate.h"

#include <QFileInfo>
#include <QIcon>
#include <QImage>
#include <QImageReader>
#include <QItemSelectionModel>
#include <QLabel>
#include <QListView>
#include <QPainter>
#include <QResizeEvent>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

GalleryView::GalleryView(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 14, 14, 10);
    layout->setSpacing(10);

    m_preview = new QLabel(this);
    m_preview->setObjectName(QStringLiteral("galleryPreview"));
    m_preview->setAlignment(Qt::AlignCenter);
    m_preview->setMinimumHeight(220);
    m_preview->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    m_caption = new QLabel(this);
    m_caption->setObjectName(QStringLiteral("galleryCaption"));
    m_caption->setAlignment(Qt::AlignCenter);
    m_caption->setWordWrap(false);

    m_strip = new DropListView(this);
    m_strip->setObjectName(QStringLiteral("galleryStrip"));
    m_strip->setViewMode(QListView::IconMode);
    m_strip->setFlow(QListView::LeftToRight);
    m_strip->setWrapping(false);
    m_strip->setResizeMode(QListView::Adjust);
    m_strip->setMovement(QListView::Static);
    m_strip->setGridSize(QSize(96, 96));
    m_strip->setIconSize(QSize(56, 56));
    m_strip->setWordWrap(false);
    m_strip->setTextElideMode(Qt::ElideRight);
    m_strip->setItemDelegate(new ElidedIconDelegate(m_strip));
    m_strip->setSpacing(2);
    m_strip->setFixedHeight(112);
    m_strip->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_strip->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_strip->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_strip->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_strip->setFrameShape(QFrame::NoFrame);
    m_strip->setContextMenuPolicy(Qt::CustomContextMenu);
    m_strip->setDragEnabled(true);
    m_strip->setAcceptDrops(true);
    m_strip->setDropIndicatorShown(true);
    m_strip->setDragDropMode(QAbstractItemView::DragDrop);
    m_strip->setDefaultDropAction(Qt::CopyAction);

    layout->addWidget(m_preview, 1);
    layout->addWidget(m_caption, 0);
    layout->addWidget(m_strip, 0);

    connect(m_strip, &QListView::doubleClicked, this, &GalleryView::activateIndex);
    connect(m_strip, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const QModelIndex idx = m_strip->indexAt(pos);
        if (idx.isValid()) {
            const QUrl url = idx.data(DirectoryModel::UrlRole).toUrl();
            if (url.isValid())
                emit contextMenuRequested(url, m_strip->viewport()->mapToGlobal(pos));
        } else {
            emit backgroundContextMenuRequested(m_strip->viewport()->mapToGlobal(pos));
        }
    });
}

void GalleryView::setDirectoryModel(DirectoryModel *model)
{
    m_model = model;
    m_strip->dirModel = model;
    m_strip->onDrop = [this](const DragDrop::DropInfo &info) {
        emit filesDropped(info);
    };
    m_strip->setModel(model);

    if (QItemSelectionModel *selection = m_strip->selectionModel()) {
        connect(selection, &QItemSelectionModel::currentChanged, this,
                [this](const QModelIndex &current, const QModelIndex &) {
                    updatePreview(current);
                });
    }

    connect(model, &QAbstractItemModel::modelReset, this, [this]() {
        QTimer::singleShot(0, this, [this]() { refreshPreview(); });
    });

    refreshPreview();
}

void GalleryView::refreshPreview()
{
    if (!m_model || m_model->rowCount() == 0) {
        clearPreview();
        return;
    }

    QModelIndex index = m_model->indexForUrl(m_currentUrl);
    if (!index.isValid())
        index = m_strip->currentIndex();
    if (!index.isValid())
        index = m_model->index(0, 0);

    m_strip->setCurrentIndex(index);
    updatePreview(index);
}

void GalleryView::clearPreview()
{
    m_source = QPixmap();
    m_currentUrl = QUrl();
    m_currentName.clear();
    m_preview->setPixmap(QPixmap());
    m_caption->clear();
}

void GalleryView::activateIndex(const QModelIndex &index)
{
    if (!index.isValid())
        return;

    const QUrl url = index.data(DirectoryModel::UrlRole).toUrl();
    if (index.data(DirectoryModel::IsDirRole).toBool())
        emit navigationRequested(url);
    else
        emit activationRequested(url);
}

void GalleryView::updatePreview(const QModelIndex &index)
{
    m_source = QPixmap();
    m_currentName.clear();

    if (!index.isValid()) {
        m_currentUrl = QUrl();
        m_caption->setText(tr("No selection"));
        m_source = Fs::themedIcon(QStringLiteral("image-x-generic"),
                                  QStringLiteral("image-x-generic-symbolic"),
                                  QStyle::SP_FileIcon)
                       .pixmap(192);
        applyScaledPreview();
        return;
    }

    m_currentUrl = index.data(DirectoryModel::UrlRole).toUrl();
    m_currentName = index.data(DirectoryModel::NameRole).toString();
    const bool isDir = index.data(DirectoryModel::IsDirRole).toBool();
    const QString suffix = QFileInfo(m_currentName).suffix().toLower();

    const QString currentLocalPath = m_currentUrl.isLocalFile() ? m_currentUrl.toLocalFile() : (Fs::isTrashUrl(m_currentUrl) ? Fs::trashedLocalPath(m_currentUrl) : QString());
    if (!isDir && !currentLocalPath.isEmpty() && Fs::isImageSuffix(suffix)) {
        QImageReader reader(currentLocalPath);
        reader.setAutoTransform(true);
        const QSize original = reader.size();
        if (original.isValid()) {
            QSize target = original;
            const int maxSide = 2400;
            if (target.width() > maxSide || target.height() > maxSide)
                target.scale(maxSide, maxSide, Qt::KeepAspectRatio);
            reader.setScaledSize(target);
        }
        const QImage image = reader.read();
        if (!image.isNull()) {
            m_source = QPixmap::fromImage(image);
            m_caption->setText(m_currentName);
            applyScaledPreview();
            return;
        }
    }

    if (!isDir && !currentLocalPath.isEmpty() && Fs::isAudioSuffix(suffix)) {
        const QIcon cover = Fs::audioCoverThumbnail(currentLocalPath, 128);
        if (!cover.isNull()) {
            m_source = cover.pixmap(512, 512);
            const QString size = index.data(DirectoryModel::SizeRole).toLongLong() > 0
                ? Fs::formatSize(index.data(DirectoryModel::SizeRole).toLongLong())
                : QString();
            m_caption->setText(size.isEmpty() ? m_currentName
                                              : m_currentName + QStringLiteral("  \u00B7  ") + size);
            applyScaledPreview();
            return;
        }
    }

    const QIcon icon = index.data(Qt::DecorationRole).value<QIcon>();
    m_source = icon.pixmap(256);
    if (m_source.isNull())
        m_source = Fs::themedIcon(QStringLiteral("text-x-generic"),
                                  QStringLiteral("text-x-generic-symbolic"),
                                  QStyle::SP_FileIcon)
                       .pixmap(192);

    const QString size = index.data(DirectoryModel::SizeRole).toLongLong() > 0 && !isDir
        ? Fs::formatSize(index.data(DirectoryModel::SizeRole).toLongLong())
        : QString();
    m_caption->setText(size.isEmpty() ? m_currentName : m_currentName + QStringLiteral("  \u00B7  ") + size);
    applyScaledPreview();
}

void GalleryView::applyScaledPreview()
{
    if (m_source.isNull())
        return;

    QSize target = m_preview->size() - QSize(24, 24);
    if (target.width() <= 32 || target.height() <= 32)
        return;

    const bool isIcon = m_source.width() <= 256 && m_source.height() <= 256;
    QPixmap scaled;
    if (isIcon) {
        const int side = qMin(qMin(target.width(), target.height()), 192);
        scaled = m_source.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    } else {
        scaled = m_source.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    QPainter p(&scaled);
    const QRectF r(0.5, 0.5, scaled.width() - 1.0, scaled.height() - 1.0);
    const QString suffix = QFileInfo(m_currentUrl.toLocalFile()).suffix();
    if (Fs::isVideoSuffix(suffix)) {
        const qreal b = qMax(3.0, r.height() / 14.0);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(28, 28, 30));
        p.drawRect(QRectF(r.left(), r.top(), r.width(), b));
        p.drawRect(QRectF(r.left(), r.bottom() - b, r.width(), b));
        p.drawRect(QRectF(r.left(), r.top() + b, b, r.height() - 2 * b));
        p.drawRect(QRectF(r.right() - b, r.top() + b, b, r.height() - 2 * b));
        p.setBrush(QColor(235, 235, 235));
        const int holes = qMax(3, int(r.width() / (b * 3.0)));
        const qreal hw = r.width() / (holes * 2.0);
        const qreal hh = b * 0.55;
        for (int i = 0; i < holes; ++i) {
            const qreal cx = r.left() + (i + 0.5) * r.width() / holes;
            p.drawRoundedRect(QRectF(cx - hw / 2, r.top() + (b - hh) / 2, hw, hh), 2, 2);
            p.drawRoundedRect(QRectF(cx - hw / 2, r.bottom() - (b + hh) / 2, hw, hh), 2, 2);
        }
    } else if (Fs::isAudioSuffix(suffix)) {
        // Cover art audio (sering dominan putih) diberi border tipis agar terbatas.
        p.setPen(QPen(QColor(0xd0, 0xd7, 0xde), 1));
        p.drawRect(r);
    }
    // gambar (image/*): tanpa border
    p.end();
    m_preview->setPixmap(scaled);
}

void GalleryView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    applyScaledPreview();
}
