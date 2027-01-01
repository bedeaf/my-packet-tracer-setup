// Faster start for Cisco Packet Tracer 9.0.1, preloaded into PacketTracer.
// Also fixes one bug: the default gateway set with ipconfig was lost (see hook_gateway).
#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QResource>
#include <QtCore/QTextStream>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtGui/QImage>
#include <QtGui/QImageReader>
#include <QtGui/QPixmap>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QSplashScreen>
#include <QtWidgets/QWidget>
#include <QtXml/QDomDocument>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <link.h>
#include <malloc.h>
#include <mutex>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>
#include <vector>

#define EXPORT extern "C" __attribute__((visibility("default")))
#define REAL(type, name) static auto real = reinterpret_cast<type>(dlsym(RTLD_NEXT, name))

#define REAL_DATA(type, name) static auto real_data = reinterpret_cast<type>(dlsym(RTLD_NEXT, name))

static char *g_base = nullptr;   // load address of PacketTracer, set when the build is the known one
static bool g_log = false;

static void say(const char *what) {
    if (!g_log) return;
    timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    fprintf(stderr, "ptfast %ld.%03ld %s\n", long(t.tv_sec), t.tv_nsec / 1000000, what);
}

template <class F> static F at(size_t off) { return reinterpret_cast<F>(g_base + off); }

// ---- waits that guard nothing -------------------------------------------------

EXPORT void _ZN7QThread6msleepEm(unsigned long ms) {
    REAL(void (*)(unsigned long), "_ZN7QThread6msleepEm");
    // 501 ms is only used while waiting for the progress bar helper. The main thread
    // need not wait: messages to the helper are queued. The other user polls a flag.
    if (ms == 501 && g_base) {
        if (syscall(SYS_gettid) == getpid()) return;
        ms = 5;
    }
    real(ms);
}

// QSplashScreen waits a full second inside its own show event. No splash, no wait.
EXPORT void _ZN7QWidget4showEv(QWidget *w) {
    REAL(void (*)(QWidget *), "_ZN7QWidget4showEv");
    if (g_base && !strcmp(w->metaObject()->className(), "QSplashScreen")) return;
    real(w);
}
EXPORT void _ZN13QSplashScreen7repaintEv(QSplashScreen *s) {
    REAL(void (*)(QSplashScreen *), "_ZN13QSplashScreen7repaintEv");
    if (!g_base) real(s);
}
EXPORT void _ZN13QSplashScreen6finishEP7QWidget(QSplashScreen *s, QWidget *w) {
    REAL(void (*)(QSplashScreen *, QWidget *), "_ZN13QSplashScreen6finishEP7QWidget");
    if (!g_base) real(s, w);
}

// ---- cheaper versions of the same work ----------------------------------------

extern "C" unsigned long crc32(unsigned long, const uchar *, unsigned);
extern "C" unsigned long adler32(unsigned long, const uchar *, unsigned);

// PNG without compression: the files are read back at once and live in /tmp.
static bool write_png(const QImage &src, const QString &file) {
    const QImage img = src.convertToFormat(QImage::Format_RGBA8888);
    const unsigned w = img.width(), h = img.height(), line = 4 * w + 1;
    std::vector<uchar> raw(size_t(line) * h), out;
    for (unsigned y = 0; y < h; ++y) memcpy(&raw[size_t(y) * line + 1], img.constScanLine(y), 4 * w);
    auto be = [](std::vector<uchar> &v, unsigned x) { for (int s = 24; s >= 0; s -= 8) v.push_back(uchar(x >> s)); };
    auto chunk = [&](const char *type, const std::vector<uchar> &d) {
        be(out, unsigned(d.size()));
        const size_t at = out.size();
        out.insert(out.end(), type, type + 4);
        out.insert(out.end(), d.begin(), d.end());
        be(out, unsigned(crc32(0, &out[at], unsigned(d.size() + 4))));
    };
    const uchar magic[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    out.assign(magic, magic + 8);
    std::vector<uchar> d;
    be(d, w); be(d, h);
    for (uchar c : {8, 6, 0, 0, 0}) d.push_back(c);
    chunk("IHDR", d);
    d.assign({0x78, 0x01});
    for (size_t i = 0; i < raw.size(); i += 65535) {
        const unsigned n = unsigned(std::min<size_t>(65535, raw.size() - i));
        for (unsigned c : {unsigned(i + n == raw.size()), n & 255, n >> 8, ~n & 255, (~n >> 8) & 255}) d.push_back(uchar(c));
        d.insert(d.end(), raw.begin() + i, raw.begin() + i + n);
    }
    be(d, unsigned(adler32(1, raw.data(), unsigned(raw.size()))));
    chunk("IDAT", d);
    chunk("IEND", {});
    FILE *f = fopen(file.toUtf8().constData(), "wb");
    if (!f) return false;
    const bool ok = fwrite(out.data(), 1, out.size(), f) == out.size();
    return !fclose(f) && ok;
}

// Device icons are written to /tmp on every start; deflate took most of that time.
EXPORT bool _ZNK6QImage4saveERK7QStringPKci(const QImage *img, const QString &file, const char *fmt, int quality) {
    REAL(bool (*)(const QImage *, const QString &, const char *, int), "_ZNK6QImage4saveERK7QStringPKci");
    if (g_base && quality == -1 && !fmt && file.startsWith(QLatin1String("/tmp/")) && file.endsWith(QLatin1String(".png"))
        && !img->isNull() && img->hasAlphaChannel() && write_png(*img, file)) return true;
    return real(img, file, fmt, quality);
}

// Pictures of the device box: decoded by helper threads from the list of the last start.
struct Picture { QImage img; std::atomic<int> state{0}; };   // 0 waiting, 1 taken, 2 ready
static QHash<QString, Picture *> g_pics;
static std::vector<std::pair<QString, Picture *>> g_order;
static std::atomic<size_t> g_next{0};
static QStringList g_used;
static bool g_record = true;

static QString pic_list() { return QDir::homePath() + QLatin1String("/.cache/ptfast.list"); }

static void decode_pictures() {
    QFile f(pic_list());
    if (!f.open(QIODevice::ReadOnly)) return;
    for (const QByteArray &l : f.readAll().split('\n')) {
        const QString n = QString::fromUtf8(l);
        if (!n.startsWith(QLatin1String("../art/")) || g_pics.contains(n)) continue;
        auto *p = new Picture;
        g_pics.insert(n, p);
        g_order.emplace_back(n, p);
    }
    for (int i = 0; i < 2; ++i) std::thread([] {
        for (size_t k; (k = g_next++) < g_order.size();) {
            Picture *p = g_order[k].second;
            int want = 0;
            if (!p->state.compare_exchange_strong(want, 1)) continue;
            QImage img = QImageReader(g_order[k].first).read();
            if (!img.isNull()) img.convertTo(img.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
            p->img = img;
            p->state.store(2, std::memory_order_release);
        }
    }).detach();
}
static void stop_recording() {
    if (!g_record) return;
    g_record = false;
    g_used.removeDuplicates();
    const QByteArray now = g_used.join(QLatin1Char('\n')).toUtf8();
    QFile f(pic_list());
    if (f.open(QIODevice::ReadOnly) && f.readAll() == now) return;
    f.close();
    if (f.open(QIODevice::WriteOnly)) f.write(now);
}

EXPORT QPixmap _ZN7QPixmap15fromImageReaderEP12QImageReader6QFlagsIN2Qt19ImageConversionFlagEE(QImageReader *r, Qt::ImageConversionFlags fl) {
    REAL(QPixmap (*)(QImageReader *, Qt::ImageConversionFlags), "_ZN7QPixmap15fromImageReaderEP12QImageReader6QFlagsIN2Qt19ImageConversionFlagEE");
    if (!g_base || !g_record || syscall(SYS_gettid) != getpid()) return real(r, fl);
    const QString n = r->fileName();
    if (!n.startsWith(QLatin1String("../art/")) || r->scaledSize().isValid() || r->clipRect().isValid()) return real(r, fl);
    g_used << n;
    if (Picture *p = g_pics.value(n)) {
        int want = 0;
        if (!p->state.compare_exchange_strong(want, 1)) {
            while (p->state.load(std::memory_order_acquire) == 1) std::this_thread::yield();
            if (!p->img.isNull()) return QPixmap::fromImage(p->img, fl);
        } else p->state.store(2);
    }
    return real(r, fl);
}

// Built-in fonts: use the bytes inside the program instead of copying them, each once.
EXPORT int _ZN13QFontDatabase18addApplicationFontERK7QString(const QString &file) {
    REAL(int (*)(const QString &), "_ZN13QFontDatabase18addApplicationFontERK7QString");
    REAL_DATA(int (*)(const QByteArray &), "_ZN13QFontDatabase26addApplicationFontFromDataERK10QByteArray");
    if (!g_base || !file.startsWith(QLatin1String(":/"))) return real(file);
    static QHash<QString, int> seen;
    auto it = seen.constFind(file);
    if (it != seen.constEnd()) return *it;
    QResource r(file);
    const bool plain = r.isValid() && r.compressionAlgorithm() == QResource::NoCompression;
    const int id = plain ? real_data(QByteArray::fromRawData(reinterpret_cast<const char *>(r.data()), r.size())) : real(file);
    if (id >= 0) seen.insert(file, id);
    return id;
}

// main() asks for the default web profile only to clear its cache and set six
// attributes, which starts all of Chromium. Note them and apply on first real use.
static char g_fake_profile, g_fake_settings;
static bool g_web_pending = false;
static std::vector<std::pair<int, bool>> g_web_attrs;

static void *real_profile() {
    REAL(void *(*)(), "_ZN17QWebEngineProfile14defaultProfileEv");
    return real();
}
EXPORT void _ZN17QWebEngineProfile14clearHttpCacheEv(void *p) {
    REAL(void (*)(void *), "_ZN17QWebEngineProfile14clearHttpCacheEv");
    if (p != &g_fake_profile) real(p);
}
EXPORT void *_ZNK17QWebEngineProfile8settingsEv(void *p) {
    REAL(void *(*)(void *), "_ZNK17QWebEngineProfile8settingsEv");
    return p == &g_fake_profile ? &g_fake_settings : real(p);
}
EXPORT void _ZN18QWebEngineSettings12setAttributeENS_12WebAttributeEb(void *s, int attr, bool on) {
    REAL(void (*)(void *, int, bool), "_ZN18QWebEngineSettings12setAttributeENS_12WebAttributeEb");
    if (s == &g_fake_settings) g_web_attrs.emplace_back(attr, on);
    else real(s, attr, on);
}
static void web_now() {
    if (!g_web_pending) return;
    g_web_pending = false;
    say("web engine needed");
    void *p = real_profile();
    _ZN17QWebEngineProfile14clearHttpCacheEv(p);
    void *s = _ZNK17QWebEngineProfile8settingsEv(p);
    for (auto &a : g_web_attrs) _ZN18QWebEngineSettings12setAttributeENS_12WebAttributeEb(s, a.first, a.second);
}
EXPORT void *_ZN17QWebEngineProfile14defaultProfileEv() {
    if (g_base && static_cast<char *>(__builtin_return_address(0)) == g_base + 0x42dbae4) {
        g_web_pending = true;
        decode_pictures();
        return &g_fake_profile;
    }
    web_now();
    return real_profile();
}
#define WEB_CTOR(sym, params, args) EXPORT void sym params { REAL(void (*) params, #sym); web_now(); real args; }
WEB_CTOR(_ZN17QWebEngineProfileC1EP7QObject, (void *t, void *o), (t, o))
WEB_CTOR(_ZN17QWebEngineProfileC1ERK7QStringP7QObject, (void *t, const QString &n, void *o), (t, n, o))
WEB_CTOR(_ZN14QWebEngineViewC1EP7QWidget, (void *t, void *a), (t, a))
WEB_CTOR(_ZN14QWebEngineViewC2EP7QWidget, (void *t, void *a), (t, a))
WEB_CTOR(_ZN14QWebEnginePageC1EP7QObject, (void *t, void *a), (t, a))
WEB_CTOR(_ZN14QWebEnginePageC2EP7QObject, (void *t, void *a), (t, a))
WEB_CTOR(_ZN14QWebEnginePageC2EP17QWebEngineProfileP7QObject, (void *t, void *a, void *b), (t, a, b))
EXPORT QByteArray _ZN10QByteArray10fromBase64ERKS_6QFlagsINS_12Base64OptionEE(const QByteArray &in, QByteArray::Base64Options opt) {
    REAL(QByteArray (*)(const QByteArray &, QByteArray::Base64Options), "_ZN10QByteArray10fromBase64ERKS_6QFlagsINS_12Base64OptionEE");
    const qsizetype n = in.size();
    if (!g_base || opt != QByteArray::Base64Options(QByteArray::Base64Encoding) || n < 64 || n % 4) return real(in, opt);
    static const auto table = [] {
        std::vector<unsigned char> t(256, 255);
        const char *a = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i) t[uchar(a[i])] = uchar(i);
        return t;
    }();
    const uchar *s = reinterpret_cast<const uchar *>(in.constData()), *T = table.data();
    const int pad = s[n - 1] == '=' ? (s[n - 2] == '=' ? 2 : 1) : 0;
    QByteArray out(n / 4 * 3 - pad, Qt::Uninitialized);
    uchar *d = reinterpret_cast<uchar *>(out.data());
    unsigned bad = 0;
    for (const uchar *e = s + n - 4; s < e; s += 4, d += 3) {
        const unsigned a = T[s[0]], b = T[s[1]], c = T[s[2]], f = T[s[3]];
        bad |= a | b | c | f;
        const unsigned v = a << 18 | b << 12 | c << 6 | f;
        d[0] = uchar(v >> 16); d[1] = uchar(v >> 8); d[2] = uchar(v);
    }
    const unsigned a = T[s[0]], b = T[s[1]], c = pad > 1 ? 0 : T[s[2]], f = pad ? 0 : T[s[3]];
    bad |= a | b | c | f;
    if (bad & 0x80) return real(in, opt);   // line breaks or other characters: Qt's own decoder
    const unsigned v = a << 18 | b << 12 | c << 6 | f;
    d[0] = uchar(v >> 16);
    if (pad < 2) d[1] = uchar(v >> 8);
    if (pad < 1) d[2] = uchar(v);
    return out;
}

// ---- extension modules: decoded by helper threads while the window is built -----

struct Prepared {
    QByteArray raw, xml;
    QDomDocument doc{};
    qsizetype size = 0;
    bool ok = false, done = false;
    std::mutex m;
    std::condition_variable cv;
};
static std::vector<Prepared *> g_prep;
static thread_local Prepared *t_cur = nullptr;
static thread_local int t_step = 0;

static QByteArray real_uncompress(const uchar *d, qsizetype n) {
    REAL(QByteArray (*)(const uchar *, qsizetype), "_Z11qUncompressPKhx");
    return real(d, n);
}
static QDomDocument::ParseResult real_parse(QDomDocument *doc, const QByteArray &xml, QDomDocument::ParseOptions o) {
    REAL(QDomDocument::ParseResult (*)(QDomDocument *, const QByteArray &, QDomDocument::ParseOptions),
         "_ZN12QDomDocument14setContentImplERK10QByteArray6QFlagsINS_11ParseOptionEE");
    return real(doc, xml, o);
}
static QByteArray (*orig_decryptSM)(const QByteArray &);
static QByteArray (*orig_decryptPTSave)(const QByteArray &);

// Same steps as CScriptModuleManager::readScriptModuleFromFile.
static void prepare(Prepared *p) {
    try {
        QByteArray x = orig_decryptSM(p->raw);
        for (int pass = 0; pass < 2 && !x.isEmpty(); ++pass) {
            const unsigned n = unsigned(x.size());
            char *d = x.data();
            for (unsigned i = 0; i < n; ++i) d[i] ^= char((i & 1) ? n + i : n - i);
            x = real_uncompress(reinterpret_cast<const uchar *>(d), n);
        }
        if (!x.isEmpty()) {
            p->xml = x;
            p->ok = bool(real_parse(&p->doc, p->xml, {}));
        }
    } catch (...) { p->ok = false; }
    std::lock_guard<std::mutex> l(p->m);
    p->done = true;
    p->cv.notify_all();
}

static void start_preparing(std::initializer_list<const char *> files) {
    char exe[1024];
    ssize_t k = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (k <= 0) return;
    exe[k] = 0;
    *strrchr(exe, '/') = 0;
    for (const char *f : files) {
        const std::string path = std::string(exe) + "/../extensions/" + f;
        int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
        struct stat st;
        if (fd < 0 || fstat(fd, &st)) continue;
        auto *p = new Prepared;
        p->size = st.st_size;
        g_prep.push_back(p);
        std::thread([p, fd, n = st.st_size] {
            setpriority(PRIO_PROCESS, syscall(SYS_gettid), 10);   // the window comes first
            p->raw.resize(n);
            if (read(fd, p->raw.data(), n) != n) p->raw.clear();
            close(fd);
            prepare(p);
        }).detach();
    }
}

// ---- custom devices (templates/*.ptd): same idea, 95 small files ----------------

struct Device { QByteArray raw; QDomDocument doc{}; qsizetype size = 0; std::atomic<int> state{0}; std::string path; bool ok = false; };
static std::vector<Device *> g_dev;
static std::atomic<size_t> g_dev_next{0};
static thread_local Device *t_dev = nullptr;

static bool real_set(QDomDocument *d, const QByteArray &x, bool ns, QString *e, int *l, int *c) {
    REAL(bool (*)(QDomDocument *, const QByteArray &, bool, QString *, int *, int *), "_ZN12QDomDocument10setContentERK10QByteArraybP7QStringPiS5_");
    return real(d, x, ns, e, l, c);
}

// Same steps as CNetworkComponentBox::readCustomDevice.
static void prepare_device(Device *d) {
    int fd = open(d->path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    d->raw.resize(d->size);
    const bool whole = read(fd, d->raw.data(), d->size) == d->size;
    close(fd);
    if (!whole) return;
    try {
        QByteArray x = orig_decryptPTSave(d->raw);
        if (x.isEmpty()) return;
        const unsigned n = unsigned(x.size());
        char *b = x.data();
        for (unsigned i = 0; i < n; ++i) b[i] ^= char(n - i);
        x = real_uncompress(reinterpret_cast<const uchar *>(b), n);
        if (x.isEmpty()) return;
        x = at<QByteArray (*)(const QByteArray &)>(0x3aace40)(x);   // Util::sanitizeXmlForXXE
        d->ok = real_set(&d->doc, x, false, nullptr, nullptr, nullptr);
    } catch (...) {}
}
static void start_devices() {
    char exe[1024];
    ssize_t k = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (k <= 0) return;
    exe[k] = 0;
    *strrchr(exe, '/') = 0;
    const std::string base = std::string(exe) + "/../templates/";
    dirent **e;
    const int n = scandir(base.c_str(), &e, [](const dirent *d) { const size_t l = strlen(d->d_name); return int(l > 4 && !strcmp(d->d_name + l - 4, ".ptd")); }, alphasort);
    for (int i = 0; i < n; ++i) {
        auto *d = new Device;
        d->path = base + e[i]->d_name;
        struct stat st;
        if (!stat(d->path.c_str(), &st)) { d->size = st.st_size; g_dev.push_back(d); }
        free(e[i]);
    }
    if (n >= 0) free(e);
    for (int i = 0; i < 3; ++i) std::thread([] {
        for (size_t k; (k = g_dev_next++) < g_dev.size();) {
            int want = 0;
            if (!g_dev[k]->state.compare_exchange_strong(want, 1)) continue;
            prepare_device(g_dev[k]);
            g_dev[k]->state.store(2, std::memory_order_release);
        }
    }).detach();
}
static QByteArray decryptPTSave(const QByteArray &raw) {
    t_dev = nullptr;
    if (syscall(SYS_gettid) != getpid()) return orig_decryptPTSave(raw);
    for (Device *d : g_dev) {
        if (d->size != raw.size()) continue;
        if (d->state.load(std::memory_order_acquire) == 0) continue;   // not begun: no gain in waiting
        while (d->state.load(std::memory_order_acquire) == 1) std::this_thread::yield();
        if (!d->ok || memcmp(d->raw.constData(), raw.constData(), raw.size())) continue;
        t_dev = d;
        return QByteArray(1, '\0');
    }
    return orig_decryptPTSave(raw);
}
EXPORT bool _ZN12QDomDocument10setContentERK10QByteArraybP7QStringPiS5_(QDomDocument *doc, const QByteArray &x, bool ns, QString *e, int *l, int *c) {
    Device *d = t_dev;
    if (!d || x.size() > 1) return real_set(doc, x, ns, e, l, c);
    t_dev = nullptr;
    *doc = d->doc;
    d->doc = QDomDocument(); d->raw.clear(); d->ok = false;
    return true;
}

static QByteArray decryptSM(const QByteArray &raw) {
    t_cur = nullptr;
    for (Prepared *p : g_prep) {
        if (p->size != raw.size()) continue;
        std::unique_lock<std::mutex> l(p->m);
        p->cv.wait(l, [p] { return p->done; });
        if (!p->ok || memcmp(p->raw.constData(), raw.constData(), raw.size())) continue;
        t_cur = p; t_step = 0;
        return QByteArray(1, '\0');   // token: the next two qUncompress calls lead to p->xml
    }
    return orig_decryptSM(raw);
}

EXPORT QByteArray _Z11qUncompressPKhx(const uchar *d, qsizetype n) {
    if (t_dev && n == 1) return QByteArray(1, '\0');
    if (t_cur && n == 1) {
        if (t_step++ == 0) return QByteArray(1, '\0');
        return t_cur->xml;
    }
    return real_uncompress(d, n);
}

EXPORT QDomDocument::ParseResult _ZN12QDomDocument14setContentImplERK10QByteArray6QFlagsINS_11ParseOptionEE(
        QDomDocument *doc, const QByteArray &xml, QDomDocument::ParseOptions o) {
    Prepared *p = t_cur;
    if (!p || xml.constData() != p->xml.constData()) return real_parse(doc, xml, o);
    t_cur = nullptr;
    *doc = p->doc;
    p->doc = QDomDocument(); p->xml.clear(); p->raw.clear(); p->ok = false;
    return {};
}

// ---- modules are loaded once the main window is on screen -----------------------

// The list of modules from PT.conf, kept while loading is pending. g_late holds the
// 15 MB Activity Sequencer alone; it is loaded when the program is idle, or earlier
// when anything asks for a module that is not there yet.
static QDomDocument *g_list = nullptr, *g_late = nullptr;
static void *g_mgr = nullptr;
static const char late_file[] = "ActivitySequencer.pts";

static void (*orig_deserialize)(void *, QDomNode &);
static void (*orig_start_sms)(void *);
static void *(*orig_get)(void *, const QString &);
static QDomDocument (*orig_serialize)(void *);
static QList<QString> orig_ids(void *mgr) { return at<QList<QString> (*)(void *)>(0x3822ee0)(mgr); }

static void log_modules(const char *when) {
    if (!g_log) return;
    say(when);
    for (const QString &i : orig_ids(g_mgr))
        fprintf(stderr, "ptfast   %s started=%d\n", i.toUtf8().constData(), at<bool (*)(void *)>(0x38050b0)(orig_get(g_mgr, i)));
}

static QDomDocument *copy_list(const QDomNode &n) {
    auto *d = new QDomDocument;
    d->appendChild(d->importNode(n, true));
    return d;
}

static void load(QDomDocument *&list) {
    if (!list) return;
    QDomDocument *d = list;
    list = nullptr;
    QDomNode n = d->firstChild();
    orig_deserialize(g_mgr, n);
    delete d;
}

// Load the Activity Sequencer and start it under the same conditions as startOnStartupSms.
static void load_late(const char *who) {
    if (!g_late) return;
    say(who);
    const QList<QString> before = orig_ids(g_mgr);
    load(g_late);
    for (const QString &id : orig_ids(g_mgr)) {
        if (before.contains(id)) continue;
        char *m = static_cast<char *>(orig_get(g_mgr, id));
        at<void (*)(void *, int)>(0x38059d0)(m, 1);                          // setIpcAuthenState
        void *cep = at<void *(*)(void *)>(0x3306c40)(m + 0x10);              // getParentCep
        if (at<int (*)(void *)>(0x3303e90)(cep) == 0) at<void (*)(void *, bool)>(0x37fb0a0)(m, false);   // start
    }
    log_modules("late modules started");
}
static void split_late() {
    QDomNode mods = g_list->firstChild().firstChild();
    for (QDomNode sec = mods; !sec.isNull(); sec = sec.nextSibling())
        for (QDomNode m = sec.firstChild(); !m.isNull(); m = m.nextSibling()) {
            if (!m.hasChildNodes() || !m.firstChild().toElement().text().contains(QLatin1String(late_file))) continue;
            g_late = copy_list(g_list->firstChild());
            QDomNode keep = sec.cloneNode(false);
            for (QDomNode c = sec.firstChild(), n; !c.isNull(); c = n) { n = c.nextSibling(); if (c != m) keep.appendChild(c); }
            sec.parentNode().replaceChild(keep, sec);
            // the copy keeps only the late module in the same section
            for (QDomNode s2 = g_late->firstChild().firstChild(); !s2.isNull(); s2 = s2.nextSibling()) {
                if (s2.nodeName() != keep.nodeName()) continue;
                for (QDomNode c = s2.firstChild(), n; !c.isNull(); c = n) {
                    n = c.nextSibling();
                    if (!c.firstChild().toElement().text().contains(QLatin1String(late_file))) s2.removeChild(c);
                }
            }
            return;
        }
}

// Let the main window appear now instead of after the modules.
static void draw_window() {
    static bool drawn = false;
    if (drawn) return;
    auto window = [](bool exposed) {
        for (QWidget *w : QApplication::topLevelWidgets())
            if (w->isVisible() && w->windowHandle() && (!exposed || w->windowHandle()->isExposed())) return true;
        return false;
    };
    if (!window(false)) return;
    drawn = true;
    QElapsedTimer t; t.start();
    while (!window(true) && t.elapsed() < 150) QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 10);
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    say("painted");
}
EXPORT void _ZN7QWidget13showMaximizedEv(QWidget *w) {
    REAL(void (*)(QWidget *), "_ZN7QWidget13showMaximizedEv");
    real(w);
    if (g_list) draw_window();
}

// Draw the main window, then load every module but the late one.
static void load_list(const char *who) {
    if (!g_list) return;
    say(who);
    draw_window();
    if (!g_list) return;   // an event handler needed the modules
    split_late();
    if (g_late) start_preparing({"ActivitySequencer/ActivitySequencer.pts"});
    load(g_list);
    say("modules loaded");
}
static void load_all(const char *who) { load_list(who); load_late(who); }

static void my_deserialize(void *mgr, QDomNode &node) {
    if (g_mgr) { load_all("second list"); return orig_deserialize(mgr, node); }
    g_mgr = mgr;
    g_list = copy_list(node);
    say("modules deferred");
}
static void *my_get(void *mgr, const QString &id) {
    load_list("getScriptModule");
    void *m = orig_get(mgr, id);
    if (!m && g_late) { load_late("getScriptModule, missing"); m = orig_get(mgr, id); }
    return m;
}
// Settings are saved once during start-up: the untouched list is written back as it is.
static QDomDocument my_serialize(void *mgr) {
    if (g_list) {
        QDomDocument d;
        d.appendChild(d.importNode(g_list->firstChild(), true));
        return d;
    }
    load_late("serialize");
    return orig_serialize(mgr);
}
static QList<QString> my_ids(void *mgr) { load_all("getScriptModuleIDs"); return orig_ids(mgr); }
static int my_count(void *mgr) {
    load_all("getScriptModuleCount");
    char *d = *static_cast<char **>(mgr);
    return d ? *reinterpret_cast<int *>(d + 0x30) : 0;
}

static void late_step() {
    for (Prepared *p : g_prep) {   // wait for the helper thread without blocking
        std::unique_lock<std::mutex> l(p->m);
        if (!p->done) return QTimer::singleShot(15, qApp, [] { late_step(); });
    }
    stop_recording();
    load_late("idle");
    mallopt(M_TRIM_THRESHOLD, 8 << 20);
    mallopt(M_TOP_PAD, 1 << 20);
    malloc_trim(0);
}
static void my_start_sms(void *mgr) {
    load_list("startOnStartupSms");
    orig_start_sms(mgr);
    log_modules("modules started");
    QTimer::singleShot(0, qApp, [] { late_step(); });
}
// main() offers every file of the extensions folder; files that are already known are
// refused with an empty message, and so is the late one while it waits.
static void *(*orig_add)(void *, const QString &);
static void *my_add(void *mgr, const QString &file) {
    load_list("addScriptModuleFromFile");
    if (g_late && file.endsWith(QLatin1String(late_file))) throw static_cast<const char *>("");
    return orig_add(mgr, file);
}

// ---- entry patching -------------------------------------------------------------

// Redirect a function to `to`; returns a trampoline to the original when keep > 0.
static void *patch(size_t off, const void *to, const char *expect, int keep) {
    auto *f = reinterpret_cast<uchar *>(g_base + off);
    const int n = int(strlen(expect)) / 2;
    for (int i = 0; i < n; ++i) { unsigned b; sscanf(expect + 2 * i, "%2x", &b); if (f[i] != b) return nullptr; }
    static uchar *pool = static_cast<uchar *>(mmap(nullptr, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    auto jump = [](uchar *p, const void *t) { const uchar op[6] = {0xff, 0x25, 0, 0, 0, 0}; memcpy(p, op, 6); memcpy(p + 6, &t, 8); };
    uchar *tr = pool;
    if (keep) { memcpy(tr, f, keep); jump(tr + keep, f + keep); pool += 48; }
    const uintptr_t pg = uintptr_t(f) & ~4095ul;
    mprotect(reinterpret_cast<void *>(pg), 8192, PROT_READ | PROT_WRITE | PROT_EXEC);
    jump(f, to);
    mprotect(reinterpret_cast<void *>(pg), 8192, PROT_READ | PROT_EXEC);
    return tr;
}

static bool known_build() {
    static const uchar id[20] = {0x6b, 0x42, 0x5c, 0xb5, 0xab, 0xde, 0x5c, 0xde, 0xed, 0x4a,
                                 0xda, 0xf8, 0x09, 0x65, 0xd2, 0x55, 0x9f, 0x85, 0x64, 0xd0};
    auto *m = static_cast<link_map *>(dlopen(nullptr, RTLD_LAZY | RTLD_NOLOAD));
    if (!m) return false;
    char exe[1024];
    ssize_t k = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (k < 13 || strncmp(exe + k - 13, "/PacketTracer", 13)) return false;
    g_base = reinterpret_cast<char *>(m->l_addr);
    if (memcmp(g_base + 0x358 + 16, id, 20)) g_base = nullptr;
    return g_base;
}

static QPixmap (*orig_splash)();
static QPixmap no_splash() {   // the splash is never shown, later calls are for the About window
    static bool first = true;
    if (!first) return orig_splash();
    first = false;
    return QPixmap();
}

static void hook_modules() {
    orig_splash = reinterpret_cast<decltype(orig_splash)>(patch(0x3cc1490, (void *)no_splash, "554157415641554154534881ec", 17));   // CAppWindowUtil::makeSplashScreenPixmap
    orig_decryptSM = reinterpret_cast<decltype(orig_decryptSM)>(patch(0x3a9bc30, (void *)decryptSM, "534889fbba", 14));
    orig_decryptPTSave = reinterpret_cast<decltype(orig_decryptPTSave)>(patch(0x3a9bb70, (void *)decryptPTSave, "534889fbba", 14));
    orig_get = reinterpret_cast<decltype(orig_get)>(patch(0x381f060, (void *)my_get, "4157415641554154534883ec204889fb", 16));
    orig_serialize = reinterpret_cast<decltype(orig_serialize)>(patch(0x3821980, (void *)my_serialize, "554157415641554154534881ece8000000", 17));
    orig_start_sms = reinterpret_cast<decltype(orig_start_sms)>(patch(0x38212d0, (void *)my_start_sms, "4157415641554154534883ec20488b37", 16));
    orig_add = reinterpret_cast<decltype(orig_add)>(patch(0x381fc40, (void *)my_add, "554157415641554154534883ec78", 14));
    void *keys = patch(0x3821130, (void *)my_ids, "534889fbe8a71d00004889d85bc3", 0);
    void *count = patch(0x3821140, (void *)my_count, "488b074885c074048b4030c331c0c3", 0);
    if (orig_add && orig_get && orig_serialize && orig_start_sms && keys && count)
        orig_deserialize = reinterpret_cast<decltype(orig_deserialize)>(patch(0x3822450, (void *)my_deserialize, "554157415641554154534883ec78", 14));
}

// ---- bug fix: a gateway set with ipconfig was lost when the PC window closed -----

// ipconfig and ipv6config change the gateway but not the field in the Config tab. When the
// window closes, CWorkstationDialog compares the two and writes the old field back.
// Now it does so only for text that was typed into the field and not yet applied.
static QLineEdit *gateway_field(char *dialog, size_t field) {
    char *global = *reinterpret_cast<char **>(dialog + 0x1a8);   // CUniversalGlobal
    return global ? *reinterpret_cast<QLineEdit **>(global + field) : nullptr;
}
template <size_t Field> struct Gateway {
    static inline void (*orig_check)(char *);
    static inline bool (*orig_apply)(char *);
    static void check(char *dialog) {
        QLineEdit *e = gateway_field(dialog, Field);
        if (!e || e->isModified()) orig_check(dialog);
    }
    static bool apply(char *dialog) {
        const bool ok = orig_apply(dialog);
        if (QLineEdit *e = gateway_field(dialog, Field)) e->setModified(false);
        return ok;
    }
    static void hook(size_t check_at, const char *check_code, int check_keep, size_t apply_at, const char *apply_code) {
        orig_apply = reinterpret_cast<bool (*)(char *)>(patch(apply_at, (void *)apply, apply_code, 17));
        if (orig_apply) orig_check = reinterpret_cast<void (*)(char *)>(patch(check_at, (void *)check, check_code, check_keep));
    }
};
static void hook_gateway() {
    Gateway<0x1c8>::hook(0x40f7eb0, "554157415641554154534883ec68", 14,         // checkGatewayChanged
                         0x41095a0, "4156534883ec184889fb488b87a8010000");      // gateChanged
    Gateway<0x1f8>::hook(0x40f8300, "4157415641554154534883ec604989fd", 16,     // checkIpv6GatewayChanged
                         0x4109630, "4156534883ec184889fb488b87a8010000");      // gateIPv6Changed
}

static int (*real_main)(int, char **, char **);
static int my_main(int c, char **v, char **e) {
    g_log = getenv("PTFAST_LOG");
    bool helper = false;
    for (int i = 1; i < c; ++i) helper |= !strcmp(v[i], "--progress-bar-server");
    if (!helper && known_build()) {
        mallopt(M_MMAP_THRESHOLD, 64 << 20);   // keep freed memory: no page faults for the same pages again
        mallopt(M_TRIM_THRESHOLD, 256 << 20);
        mallopt(M_TOP_PAD, 32 << 20);
        say("main");
        hook_modules();
        hook_gateway();
        start_devices();
        start_preparing({"PTINTERNAL/PTINTERNAL.pts", "Marvel/Marvel.pts"});
    }
    return real_main(c, v, e);
}
EXPORT int __libc_start_main(int (*m)(int, char **, char **), int c, char **v, void (*i)(), void (*f)(), void (*r)(), void *s) {
    REAL(int (*)(int (*)(int, char **, char **), int, char **, void (*)(), void (*)(), void (*)(), void *), "__libc_start_main");
    real_main = m;
    return real(my_main, c, v, i, f, r, s);
}
