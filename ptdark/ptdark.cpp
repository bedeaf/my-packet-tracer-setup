// Black theme for Cisco Packet Tracer, preloaded into PacketTracer.
// Canvas: colours are swapped while the items are drawn, so text stays clean. Grey turns
// black, black lines and text turn white, notes get light text on a dark box, colours stay.
// Interface: colours of the built-in dark stylesheet are swapped while it is applied.
// Cursors: black ones turn white with a black outline.
// Device buttons: their white tiles are inverted after painting, icons keep their colour.
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtGui/QBackingStore>
#include <QtGui/QCursor>
#include <QtGui/QImage>
#include <QtGui/QPaintEvent>
#include <QtGui/QPainter>
#include <QtGui/QPalette>
#include <QtGui/QPixmap>
#include <QtWidgets/QApplication>
#include <QtWidgets/QGraphicsTextItem>
#include <QtWidgets/QGraphicsView>
#include <QtWidgets/QPushButton>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>

static bool g_dark = false;      // set once the built-in dark stylesheet is in use

// Set while the logical workspace is being painted.
static QWidget *g_canvas = nullptr;
static const QRegion *g_region = nullptr;

static int spread(const QColor &c) { return std::max({c.red(), c.green(), c.blue()}) - std::min({c.red(), c.green(), c.blue()}); }
static bool is_dark(const QColor &c) { return c.alpha() && spread(c) < 40 && qGray(c.rgb()) < 110; }
static bool is_light(const QColor &c) { return c.alpha() > 200 && spread(c) < 40 && qGray(c.rgb()) > 160; }
static QColor ink(const QColor &c) {   // dark grey to light grey, everything else unchanged
    if (!is_dark(c)) return c;
    const int v = 255 - qGray(c.rgb());
    return QColor(v, v, v, c.alpha());
}

// Note box: lightness is turned over, hue and the smooth edges of the letters are kept.
static QRgb note_pixel(QRgb p) {
    const int r = qRed(p), g = qGreen(p), b = qBlue(p);
    const int hi = std::max({r, g, b}), lo = std::min({r, g, b}), s = 255 - hi - lo;
    if (hi - lo < 16) { const int v = 22 + (255 - hi) * 210 / 255; return qRgb(v, v, v); }
    auto f = [&](int c) { return 22 + (c + s) * 210 / 255; };
    return qRgb(f(r), f(g), f(b));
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
    if (strcmp(self->metaObject()->className(), "CLogicalWorkspace")) return real(self, ev);
    g_canvas = self->viewport();
    const QRegion region = ev->region();
    g_region = &region;
    real(self, ev);
    g_canvas = nullptr;
}

static void real_pen(QPainter *p, const QPen &pen) {
    REAL(void (*)(QPainter *, const QPen &), "_ZN8QPainter6setPenERK4QPen");
    real(p, pen);
}
EXPORT void _ZN8QPainter6setPenERK4QPen(QPainter *p, const QPen &pen) {
    if (!g_canvas || !is_dark(pen.color())) return real_pen(p, pen);
    QPen q(pen);
    q.setColor(ink(pen.color()));
    real_pen(p, q);
}
EXPORT void _ZN8QPainter6setPenERK6QColor(QPainter *p, const QColor &c) {
    REAL(void (*)(QPainter *, const QColor &), "_ZN8QPainter6setPenERK6QColor");
    real(p, g_canvas ? ink(c) : c);
}
EXPORT void _ZN8QPainter6setPenEN2Qt8PenStyleE(QPainter *p, Qt::PenStyle style) {
    REAL(void (*)(QPainter *, Qt::PenStyle), "_ZN8QPainter6setPenEN2Qt8PenStyleE");
    if (g_canvas && style != Qt::NoPen) return real_pen(p, QPen(QBrush(Qt::white), 1, style));
    real(p, style);
}

// The last box an item has filled, in widget coordinates. Every item starts with setWorldTransform.
static QRect g_box;
static QColor g_box_color;

EXPORT void _ZN8QPainter17setWorldTransformERK10QTransformb(QPainter *p, const QTransform &t, bool combine) {
    REAL(void (*)(QPainter *, const QTransform &, bool), "_ZN8QPainter17setWorldTransformERK10QTransformb");
    g_box = QRect();
    real(p, t, combine);
}
EXPORT void _ZN8QPainter8fillRectERK6QRectFRK6QBrush(QPainter *p, const QRectF &r, const QBrush &b) {
    REAL(void (*)(QPainter *, const QRectF &, const QBrush &), "_ZN8QPainter8fillRectERK6QRectFRK6QBrush");
    real(p, r, b);
    if (g_canvas) { g_box = p->combinedTransform().mapRect(r).toRect(); g_box_color = b.color(); }
}
EXPORT void _ZN8QPainter8fillRectERK6QRectFRK6QColor(QPainter *p, const QRectF &r, const QColor &c) {   // the canvas itself
    REAL(void (*)(QPainter *, const QRectF &, const QColor &), "_ZN8QPainter8fillRectERK6QRectFRK6QColor");
    real(p, r, g_canvas && spread(c) < 14 ? QColor(0, 0, 0) : c);
}
EXPORT void _ZN8QPainter8fillRectERK5QRectRK6QBrush(QPainter *p, const QRect &r, const QBrush &b) {   // resize handles
    REAL(void (*)(QPainter *, const QRect &, const QBrush &), "_ZN8QPainter8fillRectERK5QRectRK6QBrush");
    if (g_canvas && b.style() == Qt::SolidPattern) return real(p, r, QBrush(ink(b.color())));
    real(p, r, b);
}

// Light text gets a black edge, so that lines and coloured areas behind it do not blur it.
template <class F> static void edged(QPainter *p, F draw) {
    const QPen pen = p->pen();
    const QColor c = ink(pen.color());
    if (is_light(c)) {
        const qreal scale = p->combinedTransform().m11(), d = scale > 0.05 ? 1 / scale : 1;
        real_pen(p, QPen(QColor(0, 0, 0)));
        static const int around[][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2},
                                        {2, 1}, {2, -1}, {-2, 1}, {-2, -1}, {1, 2}, {1, -2}, {-1, 2}, {-1, -2}};
        for (auto &o : around) { p->translate(o[0] * d, o[1] * d); draw(); p->translate(-o[0] * d, -o[1] * d); }
    }
    real_pen(p, QPen(is_light(c) ? QColor(235, 235, 235) : c));
    draw();
    real_pen(p, pen);
}
EXPORT void _ZN8QPainter8drawTextERK5QRectiRK7QStringPS0_(QPainter *p, const QRect &r, int flags, const QString &text, QRect *br) {
    REAL(void (*)(QPainter *, const QRect &, int, const QString &, QRect *), "_ZN8QPainter8drawTextERK5QRectiRK7QStringPS0_");
    if (!g_canvas) return real(p, r, flags, text, br);
    edged(p, [&] { real(p, r, flags, text, br); });
}
EXPORT void _ZN8QPainter8drawTextERK7QPointFRK7QString(QPainter *p, const QPointF &at, const QString &text) {
    REAL(void (*)(QPainter *, const QPointF &, const QString &), "_ZN8QPainter8drawTextERK7QPointFRK7QString");
    if (!g_canvas) return real(p, at, text);
    edged(p, [&] { real(p, at, text); });
}

// Notes. With a white box the finished note is turned over; without one only its letters are.
EXPORT void _ZN17QGraphicsTextItem5paintEP8QPainterPK24QStyleOptionGraphicsItemP7QWidget(
        QGraphicsTextItem *self, QPainter *p, const QStyleOptionGraphicsItem *opt, QWidget *w) {
    REAL(void (*)(QGraphicsTextItem *, QPainter *, const QStyleOptionGraphicsItem *, QWidget *),
         "_ZN17QGraphicsTextItem5paintEP8QPainterPK24QStyleOptionGraphicsItemP7QWidget");
    if (!g_canvas) {   // labels of the physical view sit on light maps: back to their stock black
        if (g_dark && self->defaultTextColor() == QColor(200, 200, 200)) self->setDefaultTextColor(QColor(0, 0, 0));
        return real(self, p, opt, w);
    }
    if (!g_box.isNull()) {
        const QRect box = g_box;
        g_box = QRect();
        real(self, p, opt, w);
        if (is_light(g_box_color)) repaint_pixels(g_canvas, *g_region & box, note_pixel);
        return;
    }
    const QTransform t = p->combinedTransform();
    const QRect r = t.mapRect(self->boundingRect()).toAlignedRect() & g_region->boundingRect();
    if (r.isEmpty()) return;
    const qreal s = g_canvas->devicePixelRatioF();
    QImage img((QSizeF(r.size()) * s).toSize(), QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(s);
    img.fill(0);
    {
        QPainter q(&img);
        q.setRenderHints(p->renderHints());
        q.setTransform(t * QTransform::fromTranslate(-r.x(), -r.y()));
        real(self, &q, opt, w);
    }
    for (int y = 0; y < img.height(); ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x)
            if (const int a = qAlpha(row[x])) {
                const QColor c(qRed(row[x]) * 255 / a, qGreen(row[x]) * 255 / a, qBlue(row[x]) * 255 / a, a);
                row[x] = qPremultiply(ink(c).rgba());
            }
    }
    p->save();
    p->resetTransform();
    p->drawImage(r.topLeft(), img);
    p->restore();
}

// Items that do not override paint() come in through this second entry, 16 bytes further in.
EXPORT void _ZThn16_N17QGraphicsTextItem5paintEP8QPainterPK24QStyleOptionGraphicsItemP7QWidget(
        char *item, QPainter *p, const QStyleOptionGraphicsItem *opt, QWidget *w) {
    _ZN17QGraphicsTextItem5paintEP8QPainterPK24QStyleOptionGraphicsItemP7QWidget(
        reinterpret_cast<QGraphicsTextItem *>(item - 16), p, opt, w);
}

EXPORT void _ZN11QPushButton10paintEventEP11QPaintEvent(QPushButton *self, QPaintEvent *ev) {
    REAL(void (*)(QPushButton *, QPaintEvent *), "_ZN11QPushButton10paintEventEP11QPaintEvent");
    const QRegion region = ev->region();
    real(self, ev);
    if (!strcmp(self->metaObject()->className(), "CDeviceButton")) repaint_pixels(self, region, tile_pixel);
}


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
