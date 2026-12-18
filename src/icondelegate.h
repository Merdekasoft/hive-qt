#pragma once

#include "renamedelegate.h"

#include <QApplication>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QPixmap>
#include <QPersistentModelIndex>
#include <QStyle>
#include <QStyleOptionViewItem>

// Label ikon dibungkus (word wrap) sampai 3 baris dan dielide di akhir baris
// terakhir bila masih panjang, seperti Dolphin. Jumlah baris mengikuti tinggi
// sel yang tersedia, jadi filmstrip Gallery tetap satu baris. Text tetap
// digambar oleh style Qt (bukan manual) supaya warna hover/selection dari
// stylesheet tetap akurat. Juga menyediakan editor rename inline yang bersih
// (diposisikan di area label, tanpa blok seleksi biru di belakangnya).
class ElidedIconDelegate : public RenameDelegate
{
public:
    using RenameDelegate::RenameDelegate;

    // Ikon view memakai grid tetap: sel harus selebar/tinggi grid, bukan sebesar
    // teks. Tanpa ini Qt memberi item rect setinggi satu baris teks sehingga
    // label multi-baris terpotong.
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (option.widget) {
            if (auto *view = qobject_cast<const QListView *>(option.widget)) {
                const QSize grid = view->gridSize();
                if (grid.isValid() && !grid.isEmpty() && view->viewMode() == QListView::IconMode)
                    return grid;
            }
        }
        return RenameDelegate::sizeHint(option, index);
    }

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const override
    {
        QWidget *w = RenameDelegate::createEditor(parent, option, index);
        m_editingIndex = QPersistentModelIndex(index);
        if (auto *le = qobject_cast<QLineEdit *>(w)) {
            le->setStyleSheet(QStringLiteral(
                "QLineEdit {"
                "  background: #ffffff;"
                "  color: #1f1f1f;"
                "  border: 1.5px solid #1a73e8;"
                "  border-radius: 4px;"
                "  padding: 2px 6px;"
                "  text-align: center;"
                "}"));
            // Catatan: padding horizontal cukup dari stylesheet (6px). Tidak
            // memakai setTextMargins agar tidak dobel-padding yang membuat teks
            // terpotong aneh di tepi.
        }
        return w;
    }

    void destroyEditor(QWidget *editor, const QModelIndex &index) const override
    {
        m_editingIndex = QPersistentModelIndex();
        RenameDelegate::destroyEditor(editor, index);
    }

protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);

        // Sumber teks selalu nama asli dari model (bukan option->text), supaya
        // initStyleOption aman dipanggil berulang oleh paint() tanpa membungkus
        // ulang teks yang sudah terbungkus.
        const QString name = index.data(Qt::DisplayRole).toString();
        const QFontMetrics fm(option->font);
        // lineSpacing() (ascent+descent+leading) sama dengan jarak antar baris
        // yang dipakai QTextLayout saat menggambar, jadi tinggi blok label dan
        // jumlah baris dihitung dari angka itu agar tidak bertumpuk/terpotong.
        const int lineH = qMax(1, fm.lineSpacing());

        // Lebar label konsisten: selebar sel dikurangi margin kiri/kanan.
        const int labelWidth = qMax(20, option->rect.width() - 16);

        // Tinggi sel yang otoritatif adalah gridSize view (option->rect kadang
        // beberapa piksel lebih pendek karena padding stylesheet).
        int cellH = option->rect.height();
        int decoH = option->decorationSize.height();
        if (option->widget) {
            if (auto *view = qobject_cast<const QListView *>(option->widget)) {
                const QSize grid = view->gridSize();
                if (view->viewMode() == QListView::IconMode && grid.isValid() && !grid.isEmpty())
                    cellH = grid.height();
            }
        }

        // 8 px = jarak ikon ke baris pertama label.
        const int availH = qMax(lineH, cellH - decoH - 8);
        const int maxLines = qBound(1, availH / lineH, 3);

        option->text = wrapName(fm, name, labelWidth, maxLines).join(QLatin1Char('\n'));
        option->features |= QStyleOptionViewItem::WrapText;
        // Elide sudah dilakukan per baris di atas; matikan elide bawaan style
        // supaya teks multi-baris tidak dipotong jadi satu baris.
        option->textElideMode = Qt::ElideNone;
        option->displayAlignment = Qt::AlignHCenter | Qt::AlignTop;
        option->decorationAlignment = Qt::AlignHCenter | Qt::AlignTop;
        option->decorationPosition = QStyleOptionViewItem::Top;
    }

    void updateEditorGeometry(QWidget *editor, const QStyleOptionViewItem &option,
                              const QModelIndex &index) const override
    {
        const QRect r = option.rect;
        QRect dec;
        if (option.widget)
            dec = option.widget->style()->subElementRect(QStyle::SE_ItemViewItemDecoration, &option, option.widget);
        if (!dec.isValid())
            dec = QRect(r.left(), r.top(), r.width(), r.height() * 2 / 3);

        const int colW = r.width();
        // Kunci lebar editor maksimal selebar kolom grid (option.rect.width()-8)
        // dan pusatkan di bawah ikon; tidak pernah melewati batas kolom sehingga
        // tidak menabrak item di sebelahnya.
        const int w = qMax(20, colW - 8);
        const int x = r.left() + (colW - w) / 2;
        const int y = dec.bottom() + 2;
        const int h = 26;
        editor->setGeometry(QRect(x, y, w, h));
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);

        const bool editing = m_editingIndex.isValid() && m_editingIndex == index;
        QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();

        // 1) Ikon: digambar tanpa state seleksi/hover, karena blok highlight
        // hanya di area label (lihat langkah 2). Kalau seluruh sel grid yang
        // disorot, blok birunya membengkak dan label 1 baris terlihat aneh.
        QStyleOptionViewItem iconOpt = opt;
        iconOpt.text.clear();
        iconOpt.features &= ~QStyleOptionViewItem::HasDisplay;
        iconOpt.state &= ~(QStyle::State_Selected | QStyle::State_HasFocus
                           | QStyle::State_MouseOver);
        style->drawControl(QStyle::CE_ItemViewItem, &iconOpt, painter, opt.widget);

        // 2) Blok label: selebar sel, tinggi pas sejumlah baris teks aktual.
        const QStringList lines = opt.text.split(QLatin1Char('\n'));
        const int lineH = qMax(1, QFontMetrics(opt.font).lineSpacing());
        QRect deco = style->subElementRect(QStyle::SE_ItemViewItemDecoration, &iconOpt, opt.widget);
        const int blockH = lines.size() * lineH + 8;
        QRect labelRect(opt.rect.left() + 4, deco.bottom() + 3,
                        opt.rect.width() - 8, blockH);
        labelRect = labelRect.intersected(opt.rect.adjusted(0, 0, 0, -2));

        // Latar hover/seleksi digambar oleh style (warna accent dari tema),
        // teksnya kosong. Teks label digambar sendiri per baris di langkah 3:
        // style Qt membuang karakter '\n' pada teks item, sehingga label
        // multi-baris akan menyatu jadi satu baris panjang.
        QStyleOptionViewItem textOpt = opt;
        textOpt.rect = labelRect;
        textOpt.text.clear();
        textOpt.features &= ~(QStyleOptionViewItem::HasDecoration
                              | QStyleOptionViewItem::HasDisplay);
        if (editing) {
            // Saat rename, editor putih jadi fokus visual: tanpa blok seleksi.
            textOpt.state &= ~QStyle::State_Selected;
            textOpt.backgroundBrush = Qt::NoBrush;
        }
        style->drawControl(QStyle::CE_ItemViewItem, &textOpt, painter, opt.widget);

        if (editing)
            return;  // editor menutupi label; tak perlu border/frame

        // 3) Teks label: rata tengah, jarak antar baris = lineSpacing font.
        QPalette::ColorGroup cg = QPalette::Active;
        if (!(textOpt.state & QStyle::State_Enabled))
            cg = QPalette::Disabled;
        else if (!(textOpt.state & QStyle::State_Active))
            cg = QPalette::Inactive;
        const bool selected = opt.state & QStyle::State_Selected;
        const QColor textColor = selected ? opt.palette.color(cg, QPalette::HighlightedText)
                                          : opt.palette.color(cg, QPalette::Text);

        painter->save();
        painter->setFont(opt.font);
        painter->setPen(textColor);
        const int textX = labelRect.left() + 4;
        const int textW = qMax(10, labelRect.width() - 8);
        int textY = labelRect.top() + 4;
        for (const QString &line : lines) {
            painter->drawText(QRect(textX, textY, textW, lineH),
                              Qt::AlignHCenter | Qt::AlignTop, line);
            textY += lineH;
        }
        painter->restore();

        if (index.data(DirectoryModel::ThumbnailRole).toBool()) {
            if (index.data(DirectoryModel::IsVideoRole).toBool())
                drawFilmFrame(painter, opt);
            else if (index.data(DirectoryModel::IsAudioRole).toBool()
                     && index.data(DirectoryModel::HasCoverArtRole).toBool())
                drawCoverBorder(painter, opt);
            // audio tanpa cover art (ikon fallback) & image: tanpa border
        }

        // Proses berjalan (mis. uninstall aplikasi): cincin berputar di ikon.
        const int busyPhase = index.data(DirectoryModel::BusyPhaseRole).toInt();
        if (busyPhase >= 0) {
            QColor accent = opt.palette.color(QPalette::Highlight);
            if (!accent.isValid())
                accent = QColor(QStringLiteral("#4a90d9"));
            drawBusyRing(painter, deco, busyPhase, accent);
        }
    }

private:
    // Bungkus nama jadi baris-baris yang muat di `width`; maksimal `maxLines`
    // baris, sisa teks dielide (...) di akhir baris terakhir. Kata tunggal yang
    // lebih lebar dari kolom juga dielide agar tidak menembus sel tetangga.
    static QStringList wrapName(const QFontMetrics &fm, const QString &name,
                                int width, int maxLines)
    {
        QStringList lines;
        if (name.isEmpty() || width <= 0 || maxLines < 1)
            return lines;

        // Ekstensi dipisah dulu supaya tidak pernah terpotong di tengah
        // ("paket.de" + "b"): ekstensi menempel pada kata sebelumnya dan hanya
        // pindah utuh ke baris berikutnya kalau tidak muat.
        QString stem = name;
        QString ext;
        const int lastDot = name.lastIndexOf(QLatin1Char('.'));
        if (lastDot > 0 && lastDot < name.size() - 1) {
            stem = name.left(lastDot);
            ext = name.mid(lastDot);
        }

        const QStringList words = stem.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (words.isEmpty() && ext.isEmpty())
            return lines;

        // Kata yang lebih lebar dari kolom (nama file tanpa spasi, mis.
        // "Bacharuddin-Jusuf-Habibie-by-Tasya-Putri-Hasanah-1.pdf") dipecah per
        // karakter supaya tetap memakai 2-3 baris, bukan langsung dielide di
        // baris pertama. `glued` menandai potongan yang menyambung kata
        // sebelumnya, jadi tidak disisipi spasi.
        QStringList pieces;
        QList<bool> glued;
        for (const QString &word : words) {
            if (fm.horizontalAdvance(word) <= width) {
                pieces.append(word);
                glued.append(false);
                continue;
            }
            QString chunk;
            bool first = true;
            for (const QChar ch : word) {
                if (!chunk.isEmpty() && fm.horizontalAdvance(chunk + ch) > width) {
                    pieces.append(chunk);
                    glued.append(!first);
                    first = false;
                    chunk = ch;
                } else {
                    chunk += ch;
                }
            }
            if (!chunk.isEmpty()) {
                pieces.append(chunk);
                glued.append(!first);
            }
        }
        if (!ext.isEmpty()) {
            pieces.append(ext);
            glued.append(true);  // menempel langsung ke kata sebelumnya
        }
        if (pieces.isEmpty())
            return lines;

        auto joinPiece = [&pieces, &glued](const QString &line, int idx) {
            return line + (glued.at(idx) ? QString() : QStringLiteral(" ")) + pieces.at(idx);
        };

        int i = 0;
        while (i < pieces.size() && lines.size() < maxLines) {
            QString line = pieces.at(i++);
            while (i < pieces.size()) {
                const QString candidate = joinPiece(line, i);
                if (fm.horizontalAdvance(candidate) > width)
                    break;
                line = candidate;
                ++i;
            }
            lines.append(line);
        }

        if (i < pieces.size()) {
            QString rest = pieces.at(i);
            for (int j = i + 1; j < pieces.size(); ++j)
                rest = joinPiece(rest, j);
            if (lines.size() >= maxLines) {
                QString tail = lines.last();
                for (int j = i; j < pieces.size(); ++j)
                    tail = joinPiece(tail, j);
                lines.last() = fm.elidedText(tail, Qt::ElideRight, width);
            } else {
                lines.append(fm.elidedText(rest, Qt::ElideRight, width));
            }
        }

        for (QString &line : lines) {
            if (fm.horizontalAdvance(line) > width)
                line = fm.elidedText(line, Qt::ElideRight, width);
        }
        return lines;
    }

    // Cincin progress melingkari ikon selama item sedang diproses.
    static void drawBusyRing(QPainter *painter, const QRect &deco, int phase,
                             const QColor &accent)
    {
        const int d = qMax(8, qMin(deco.width(), deco.height()) - 2);
        const QRectF ring(deco.center().x() - d / 2.0, deco.center().y() - d / 2.0,
                          d, d);
        // Latar gelap tipis supaya cincin tetap terbaca di atas ikon berwarna.
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(QColor(0, 0, 0, 46), 5, Qt::SolidLine, Qt::RoundCap));
        painter->drawEllipse(ring);
        QColor track = accent;
        track.setAlpha(90);
        painter->setPen(QPen(track, 3, Qt::SolidLine, Qt::RoundCap));
        painter->drawEllipse(ring);
        painter->setPen(QPen(accent, 3, Qt::SolidLine, Qt::RoundCap));
        painter->drawArc(ring, (90 - phase) * 16, -110 * 16);
        painter->restore();
    }

    // Frame film negative untuk thumbnail video: pita gelap + sprocket holes.
    static void drawFilmFrame(QPainter *painter, const QStyleOptionViewItem &opt)
    {
        const QPixmap pm = opt.icon.pixmap(opt.decorationSize);
        if (pm.isNull() || !opt.widget)
            return;
        const QSize ds = pm.size();
        const QRect st = opt.widget->style()->subElementRect(QStyle::SE_ItemViewItemDecoration, &opt, opt.widget);
        if (!st.isValid())
            return;
        const QRectF t(st.left() + (st.width() - ds.width()) / 2.0,
                       st.top() + (st.height() - ds.height()) / 2.0,
                       ds.width(), ds.height());

        const qreal b = qMax(2.0, t.height() / 14.0);  // ketebalan pita film
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, false);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(28, 28, 30));
        painter->drawRect(QRectF(t.left(), t.top(), t.width(), b));
        painter->drawRect(QRectF(t.left(), t.bottom() - b, t.width(), b));
        painter->drawRect(QRectF(t.left(), t.top() + b, b, t.height() - 2 * b));
        painter->drawRect(QRectF(t.right() - b, t.top() + b, b, t.height() - 2 * b));

        // Lubang sprocket di pita atas & bawah.
        painter->setBrush(QColor(235, 235, 235));
        const int holes = qMax(2, int(t.width() / (b * 3.0)));
        const qreal hw = t.width() / (holes * 2.0);
        const qreal hh = b * 0.55;
        for (int i = 0; i < holes; ++i) {
            const qreal cx = t.left() + (i + 0.5) * t.width() / holes;
            painter->drawRoundedRect(QRectF(cx - hw / 2, t.top() + (b - hh) / 2, hw, hh), 1, 1);
            painter->drawRoundedRect(QRectF(cx - hw / 2, t.bottom() - (b + hh) / 2, hw, hh), 1, 1);
        }
        painter->restore();
    }

    // Border tipis di sekeliling thumbnail (cover/foto).
    static void drawCoverBorder(QPainter *painter, const QStyleOptionViewItem &opt)
    {
        const QPixmap pm = opt.icon.pixmap(opt.decorationSize);
        if (pm.isNull())
            return;
        const QSize ds = pm.size();
        if (!opt.widget)
            return;
        const QRect st = opt.widget->style()->subElementRect(QStyle::SE_ItemViewItemDecoration, &opt, opt.widget);
        if (!st.isValid())
            return;
        const QRectF target(st.left() + (st.width() - ds.width()) / 2.0,
                            st.top() + (st.height() - ds.height()) / 2.0,
                            ds.width(), ds.height());
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, false);
        painter->setPen(QPen(QColor(0xd0, 0xd7, 0xde), 1));
        painter->drawRect(target.adjusted(0.5, 0.5, -0.5, -0.5));
        painter->restore();
    }

    mutable QPersistentModelIndex m_editingIndex;
};