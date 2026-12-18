#pragma once

#include <QProxyStyle>

class QMenu;

/**
 * HiveStyle — QProxyStyle yang menggambar ulang popup menu Hive (QMenu).
 *
 * Kenapa ada kelas ini:
 *   Menu bawaan menggambar sudut dua kali: stylesheet `QMenu { border-radius }`
 *   dan frame bawaan style (PE_PanelMenu + PE_FrameMenu). Kalau jendela menu
 *   tidak transparan, latar persegi juga ikut terlihat di balik border.
 *   Di sini hanya SATU lapis yang menggambar panel + border (PE_PanelMenu),
 *   sedangkan PE_FrameMenu dan CE_MenuEmptyArea dikosongkan.
 *
 * Pemakaian (di main.cpp, tepat setelah QApplication dibuat):
 *     HiveStyle::install();
 *
 * PENTING: jangan pernah menaruh aturan `QMenu`, `QMenu::item`, `QMenu::icon`,
 * `QMenu::separator`, atau `QMenu::right-arrow` di stylesheet aplikasi. Selama
 * stylesheet mengatur QMenu, Qt memakai QStyleSheetStyle untuk menu tersebut
 * dan HiveStyle tidak dipanggil.
 *
 * Semua warna diambil dari QPalette (Base, Text, Highlight, HighlightedText),
 * jadi tema terang dan gelap tetap aman tanpa nilai warna hard-coded.
 */
class HiveStyle : public QProxyStyle
{
    Q_OBJECT

public:
    // Radius sudut menu & item (px logis). 4px adalah ukuran yang cocok dengan
    // lubang bayangan KWin/Breeze (sekitar 3-5px). Turunkan ke 3px hanya bila
    // masih terlihat garis terang di luar border; jangan dinaikkan tanpa
    // memastikan bayangan KWin ikut membesar.
    static constexpr qreal kMenuRadius = 4.0;
    static constexpr qreal kItemRadius = 4.0;

    explicit HiveStyle(const QString &baseStyleName = QString());
    explicit HiveStyle(QStyle *baseStyle);

    /// Memasang HiveStyle ke seluruh aplikasi, membungkus style yang sedang aktif.
    static void install();

    void polish(QWidget *widget) override;
    void unpolish(QWidget *widget) override;

    void drawPrimitive(PrimitiveElement element, const QStyleOption *option,
                       QPainter *painter, const QWidget *widget) const override;
    void drawControl(ControlElement element, const QStyleOption *option,
                     QPainter *painter, const QWidget *widget) const override;
    int pixelMetric(PixelMetric metric, const QStyleOption *option,
                    const QWidget *widget) const override;
    int styleHint(StyleHint hint, const QStyleOption *option, const QWidget *widget,
                  QStyleHintReturn *returnData) const override;
    QSize sizeFromContents(ContentsType type, const QStyleOption *option,
                           const QSize &contentsSize, const QWidget *widget) const override;
};
