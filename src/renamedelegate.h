#pragma once

#include "directorymodel.h"

#include <QLineEdit>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QString>
#include <QTimer>
#include <QWidget>

// Inline rename editor: the base name starts selected, and an existing file
// extension is kept intact while the user types a new name.
class RenameDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void setEditorData(QWidget *editorWidget, const QModelIndex &index) const override
    {
        QStyledItemDelegate::setEditorData(editorWidget, index);
        auto *editor = qobject_cast<QLineEdit *>(editorWidget);
        if (!editor)
            return;

        const QString name = index.data(Qt::DisplayRole).toString();
        const bool isDir = index.data(DirectoryModel::IsDirRole).toBool();
        const int lastDot = name.lastIndexOf(QLatin1Char('.'));

        // File (bukan folder) dengan ekstensi: seleksi hanya nama (0..titik terakhir).
        // Folder / file tanpa ekstensi / hidden file (.gitignore): seleksi semua.
        const bool selectStem = !isDir && lastDot > 0 && lastDot + 1 < name.size();

        auto applySelection = [editor, selectStem, lastDot]() {
            if (!editor)
                return;
            editor->setFocus();

            // Panjang blok yang dipilih: stem (tanpa ekstensi) atau seluruh teks.
            int len = selectStem ? lastDot : editor->text().size();
            len = qBound(0, len, editor->text().size());

            // Posisikan kursor di akhir blok, lalu geser balik ke awal sambil
            // menjaga seleksi. Hasilnya blok [0, len) terpilih dengan kursor di 0,
            // sehingga QLineEdit menampilkan AWAL teks (tidak men-scroll ke ekor)
            // dan tepi padding tidak memotong teks secara aneh.
            if (len > 0) {
                editor->setCursorPosition(len);
                editor->cursorBackward(true, len);
            } else {
                editor->setCursorPosition(0);
            }
        };

        // Terapkan sekarang + sekali lagi setelah editor terpasang penuh,
        // karena fokus internal QAbstractItemView kadang menimpa seleksi.
        // singleShot dengan context editor: otomatis batal bila editor hancur.
        applySelection();
        QTimer::singleShot(0, editor, applySelection);
    }

    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const override
    {
        QWidget *widget = QStyledItemDelegate::createEditor(parent, option, index);
        auto *editor = qobject_cast<QLineEdit *>(widget);
        if (!editor)
            return widget;

        const QString name = index.data(Qt::DisplayRole).toString();
        QString suffix;
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        if (!index.data(DirectoryModel::IsDirRole).toBool() && dot > 0 && dot + 1 < name.size())
            suffix = name.mid(dot + 1);

        if (!suffix.isEmpty()) {
            const QString dottedSuffix = QLatin1Char('.') + suffix;
            QObject::connect(editor, &QLineEdit::textChanged, editor,
                             [editor, dottedSuffix, suffix](const QString &text) {
                                 if (text.endsWith(dottedSuffix, Qt::CaseSensitive))
                                     return;

                                 QString stem = text;
                                 const int dot = stem.lastIndexOf(QLatin1Char('.'));
                                 if (dot >= 0 && dot + 1 < stem.size()) {
                                     const QString fragment = stem.mid(dot + 1);
                                     if (fragment.size() < suffix.size() &&
                                         suffix.startsWith(fragment, Qt::CaseInsensitive))
                                         stem.truncate(dot);
                                 }

                                 const int cursor = editor->cursorPosition();
                                 const QSignalBlocker blocker(editor);
                                 editor->setText(stem + dottedSuffix);
                                 editor->setCursorPosition(qMin(cursor, stem.size()));
                             });
        }
        return widget;
    }
};
