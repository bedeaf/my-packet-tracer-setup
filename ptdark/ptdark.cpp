// Black theme for Cisco Packet Tracer, preloaded into PacketTracer.
// Canvas: grey turns black, black or white lines and text turn white, colours stay.
// Interface: colours of the built-in dark stylesheet are swapped while it is applied.
// Cursors: black ones turn white with a black outline.
// Device buttons: their white tiles are inverted after painting, icons keep their colour.
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtGui/QBackingStore>
#include <QtGui/QCursor>
#include <QtGui/QImage>
#include <QtGui/QPaintEvent>
#include <QtGui/QPalette>
#include <QtGui/QPixmap>
#include <QtWidgets/QApplication>
#include <QtWidgets/QGraphicsView>
#include <QtWidgets/QPushButton>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>

static int g_bg = -1;            // canvas grey level (PTDARK_BG overrides it)

static QRgb canvas_pixel(QRgb p) {
    int r = qRed(p), g = qGreen(p), b = qBlue(p);
    int hi = std::max({r, g, b}), lo = std::min({r, g, b});
    int chroma = hi - lo, v = (r + g + b) / 3;
    // Distance from the canvas grey: 0 on empty canvas, 255 on black lines and on
    // text, which the stylesheet below draws at level 200.
    int d = v < g_bg ? (g_bg - v) * 255 / std::max(g_bg, 1)
                     : (v - g_bg) * 255 / std::max(200 - g_bg, 1);
    d = d < 6 ? 0 : std::min(d, 255);   // tiny offsets are still empty canvas
    int k = std::clamp((chroma - 14) * 255 / 40, 0, 255);   // 0 neutral, 255 coloured
    auto mix = [&](int c) { return (d * (255 - k) + c * k) / 255; };
    return qRgb(mix(r), mix(g), mix(b));
}

// White tile to black, black label to light grey, coloured icon parts unchanged.
static QRgb tile_pixel(QRgb p) {
    int r = qRed(p), g = qGreen(p), b = qBlue(p);
    int chroma = std::max({r, g, b}) - std::min({r, g, b}), v = (r + g + b) / 3;
    int d = v > 225 ? 0 : (225 - v) * 200 / 225;
    int k = std::clamp((chroma - 14) * 255 / 30, 0, 255);
    auto mix = [&](int c) { return (d * (255 - k) + c * k) / 255; };
    return qRgb(mix(r), mix(g), mix(b));
}

// Apply fn to the pixels a widget has just painted into its window's image.
static void repaint_pixels(QWidget *w, const QRegion &region, QRgb (*fn)(QRgb)) {
    QBackingStore *bs = w->backingStore();
    if (!bs || !bs->paintDevice() || bs->paintDevice()->devType() != QInternal::Image) return;
    QImage *img = static_cast<QImage *>(bs->paintDevice());
    if (img->depth() != 32) return;
    const qreal s = img->devicePixelRatio();
    const QPoint o = w->mapTo(w->window(), QPoint(0, 0));
    uchar *bits = const_cast<uchar *>(img->constBits());
    for (const QRect &q : region) {
        QRect t(qRound((q.x() + o.x()) * s), qRound((q.y() + o.y()) * s),
                qRound(q.width() * s), qRound(q.height() * s));
        t = t.intersected(img->rect());
        QRgb key = 0, val = fn(0);
        for (int y = t.top(); y <= t.bottom(); ++y) {
            QRgb *row = reinterpret_cast<QRgb *>(bits + qsizetype(y) * img->bytesPerLine()) + t.left();
            for (int n = t.width(); n > 0; --n, ++row) {
                if (*row != key) { key = *row; val = fn(key); }
                *row = val;
            }
        }
    }
}

#define EXPORT extern "C" __attribute__((visibility("default")))
#define REAL(type, name) static auto real = reinterpret_cast<type>(dlsym(RTLD_NEXT, name))

EXPORT void _ZN13QGraphicsView10paintEventEP11QPaintEvent(QGraphicsView *self, QPaintEvent *ev) {
    REAL(void (*)(QGraphicsView *, QPaintEvent *), "_ZN13QGraphicsView10paintEventEP11QPaintEvent");
    const QRegion region = ev->region();
    real(self, ev);
    if (strcmp(self->metaObject()->className(), "CLogicalWorkspace")) return;
    if (g_bg < 0) {
        const char *e = getenv("PTDARK_BG");
        g_bg = e ? atoi(e) : 155;
    }
    repaint_pixels(self->viewport(), region, canvas_pixel);
}

EXPORT void _ZN11QPushButton10paintEventEP11QPaintEvent(QPushButton *self, QPaintEvent *ev) {
    REAL(void (*)(QPushButton *, QPaintEvent *), "_ZN11QPushButton10paintEventEP11QPaintEvent");
    const QRegion region = ev->region();
    real(self, ev);
    if (!strcmp(self->metaObject()->className(), "CDeviceButton")) repaint_pixels(self, region, tile_pixel);
}

static bool g_dark = false;      // set once the built-in dark stylesheet is in use

static void darken_palette(QPalette &p) {
    const QColor text(200, 200, 200), dim(110, 110, 110), black(0, 0, 0);
    p.setColor(QPalette::Window, black);
    p.setColor(QPalette::Base, black);
    p.setColor(QPalette::Button, QColor(24, 24, 24));
    p.setColor(QPalette::AlternateBase, QColor(16, 16, 16));
    p.setColor(QPalette::ToolTipBase, black);
    p.setColor(QPalette::ToolTipText, text);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        p.setColor(role, text);
        p.setColor(QPalette::Disabled, role, dim);
    }
    p.setColor(QPalette::Highlight, QColor(60, 60, 60));
    p.setColor(QPalette::HighlightedText, QColor(255, 255, 255));
    p.setColor(QPalette::Link, QColor(140, 180, 220));
}

// Outlines that would vanish on black: fields, check boxes, radio buttons, scroll bars.
// Goes in front of the built-in sheet, whose last part Qt does not apply; the
// extra "QWidget" makes these rules win over the built-in ones.
static const char extra_sheet[] = R"(
QWidget QLineEdit, QWidget QAbstractSpinBox, QWidget QComboBox { border: 1px solid #3c3c3c; }
QWidget QLineEdit { padding: 2px 1px; }
QWidget QComboBox QLineEdit, QWidget QAbstractSpinBox QLineEdit { border: none; padding: 0; }
QCheckBox::indicator, QRadioButton::indicator {
    width: 11px; height: 11px; border: 1px solid #6e6e6e; background: #000000; }
QRadioButton::indicator { border-radius: 6px; }
QCheckBox::indicator:checked, QRadioButton::indicator:checked {
    background: #c8c8c8; }
QCheckBox::indicator:disabled, QRadioButton::indicator:disabled { border-color: #333333; }
QWidget QScrollBar { background: #000000; border: none; }
QWidget QScrollBar:vertical { width: 12px; }
QWidget QScrollBar:horizontal { height: 12px; }
QScrollBar::handle { background: #3c3c3c; }
QScrollBar::handle:hover { background: #5a5a5a; }
QScrollBar::handle:vertical { min-height: 24px; margin: 0 2px; }
QScrollBar::handle:horizontal { min-width: 24px; margin: 2px 0; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: #000000; }
)";

EXPORT void _ZN7QWidget13setStyleSheetERK7QString(QWidget *self, const QString &sheet) {
    REAL(void (*)(QWidget *, const QString &), "_ZN7QWidget13setStyleSheetERK7QString");
    static const char *const swaps[][2] = {
        {"2px solid white", "1px solid #3c3c3c"},
        {"border-color: white", "border-color: #3c3c3c"},
        {"color: white", "color: #c8c8c8"},
        {"color:white", "color:#c8c8c8"},
        {"#343a40", "#000000"},   // panels
        {"#212529", "#000000"},   // rack
        {"#495057", "#181818"},   // buttons
        {"#adb5bd", "#333333"},   // hover and pressed
        {"#ced4da", "#444444"},   // pressed menu entries
        {"#0d274d", "#a0a0a0"},   // selected tab
    };
    QString s = sheet;
    if (!sheet.contains(QLatin1String("#343a40"))) {   // not the dark sheet
        if (g_dark) s.replace(QLatin1String("#9C9B99"), QLatin1String("#101010"));   // module and config lists
        return real(self, s);
    }
    if (!g_dark) {
        g_dark = true;
        QPalette p = QApplication::palette();
        darken_palette(p);
        QApplication::setPalette(p);
    }
    for (auto &p : swaps) s.replace(QLatin1String(p[0]), QLatin1String(p[1]));
    real(self, QLatin1String(extra_sheet) + s);
}

static QPixmap light_cursor(const QPixmap &pm) {
    const QImage raw = pm.toImage();
    const QImage in = raw.convertToFormat(QImage::Format_ARGB32);
    QImage out = in.copy();
    auto solid = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < in.width() && y < in.height() && qAlpha(in.pixel(x, y)) > 127;
    };
    for (int y = 0; y < in.height(); ++y)
        for (int x = 0; x < in.width(); ++x) {
            const QRgb p = in.pixel(x, y);
            const int r = qRed(p), g = qGreen(p), b = qBlue(p);
            if (solid(x, y)) {
                if (std::max({r, g, b}) - std::min({r, g, b}) < 30)
                    out.setPixel(x, y, qRgba(255 - r, 255 - g, 255 - b, qAlpha(p)));
            } else if (solid(x - 1, y) || solid(x + 1, y) || solid(x, y - 1) || solid(x, y + 1)) {
                out.setPixel(x, y, qRgba(0, 0, 0, 255));
            }
        }
    return QPixmap::fromImage(out);
}

EXPORT void _ZN7QCursorC1ERK7QPixmapii(QCursor *self, const QPixmap &pm, int hx, int hy) {
    REAL(void (*)(QCursor *, const QPixmap &, int, int), "_ZN7QCursorC1ERK7QPixmapii");
    real(self, pm.isNull() ? pm : light_cursor(pm), hx, hy);
}
