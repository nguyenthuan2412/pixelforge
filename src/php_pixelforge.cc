/**
 * pixelforge PHP module: the classes of the public API (PixelForge\Image, Gravity, Color, PixelForge and
 * PixelForgeException), written against the Zend API. The image work itself is in pixelforge.cc.
 *
 * Every method mirrors the PHP reference implementation it replaces (the API is documented in pixelforge.stub.php):
 * the same option names and defaults, `??` / isset() semantics (a null option counts as absent), casts, and
 * exception classes and messages. tests/api-surface.php checks this against the previous build.
 *
 * Thread safety (ZTS): no mutable global state here. Class entries and handlers are written once in MINIT; an
 * Image object and everything it owns belong to the PHP thread that created it.
 */
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "php_pixelforge.h"
#include "pixelforge_core.h"

extern "C" {
#include "ext/spl/spl_exceptions.h"
#include "ext/standard/info.h"
#include "zend_exceptions.h"
}

#include <array>
#include <cstddef>
#include <cstdio>
#include <string>

// ---------------------------------------------------------------- PHP 8.1 – 8.3 compatibility
#if PHP_VERSION_ID < 80300
#define zend_zval_value_name(zv) zend_zval_type_name(zv)
#endif
#if PHP_VERSION_ID < 80400
static zend_class_entry *zend_register_internal_class_with_flags(zend_class_entry *ce, zend_class_entry *parent,
                                                                 uint32_t flags) {
    zend_class_entry *r = zend_register_internal_class_ex(ce, parent);
    r->ce_flags |= flags;
    return r;
}
#endif

#if defined(ZTS) && defined(COMPILE_DL_PIXELFORGE)
extern "C" {
ZEND_TSRMLS_CACHE_DEFINE()
}
#endif

namespace pixelforge {
zend_class_entry *pf_exception_ce = nullptr;
}
using pixelforge::pf_exception_ce;

static zend_class_entry *pf_image_ce = nullptr;
static zend_class_entry *pf_gravity_ce = nullptr;
static zend_class_entry *pf_color_ce = nullptr;
static zend_class_entry *pf_pixelforge_ce = nullptr;
static zend_object_handlers pf_image_handlers;

static constexpr zend_long KEEP_EXIF = 1, KEEP_XMP = 2, KEEP_IPTC = 4, KEEP_ICC = 8, KEEP_OTHER = 16, KEEP_ALL = 31;
static constexpr zend_long DEFAULT_LIMIT = 268402689;  // 0x3FFF * 0x3FFF, as in sharp
static constexpr zend_long NO_POSITION = -2147483648LL;

// ================================================================ Image object
struct pf_image {
    ImageBox *box;
    zend_long keep;
    zend_object zobj;
};

static inline pf_image *pf_from(zend_object *obj) {
    return reinterpret_cast<pf_image *>(reinterpret_cast<char *>(obj) - offsetof(pf_image, zobj));
}

static zend_object *pf_image_create(zend_class_entry *ce) {
    auto *o = static_cast<pf_image *>(zend_object_alloc(sizeof(pf_image), ce));
    o->box = nullptr;
    o->keep = 0;
    zend_object_std_init(&o->zobj, ce);
    object_properties_init(&o->zobj, ce);
    o->zobj.handlers = &pf_image_handlers;
    return &o->zobj;
}

static void pf_image_free(zend_object *obj) {
    pf_image *o = pf_from(obj);
    if (o->box) pixelforge::pf_box_free(o->box);
    o->box = nullptr;
    zend_object_std_dtor(obj);
}

/** `clone $image` is an independent pipeline, like $image->clone(). */
static zend_object *pf_image_clone(zend_object *old) {
    zend_object *obj = pf_image_create(old->ce);
    pf_image *src = pf_from(old), *dst = pf_from(obj);
    dst->keep = src->keep;
    if (src->box) dst->box = php_pixelforge_clone(src->box);
    zend_objects_clone_members(obj, old);
    return obj;
}

/** Wraps a new pipeline in a PHP Image (takes ownership). */
static void pf_wrap(zval *rv, ImageBox *box, zend_long keep = 0) {
    object_init_ex(rv, pf_image_ce);
    pf_image *o = pf_from(Z_OBJ_P(rv));
    o->box = box;
    o->keep = keep;
}

// ================================================================ errors
/** A PHP exception has been thrown; unwind to the method boundary (PF_TRY / PF_CATCH). */
struct Thrown {};

#define PF_TRY try {
#define PF_CATCH                                                                                                       \
    }                                                                                                                  \
    catch (const Thrown &) {                                                                                           \
        RETURN_THROWS();                                                                                               \
    }

static inline void chk() {
    if (UNEXPECTED(EG(exception))) throw Thrown{};
}

[[noreturn]] static void invalidArg(const std::string &msg) {
    zend_throw_exception(spl_ce_InvalidArgumentException, msg.c_str(), 0);
    throw Thrown{};
}

/** TypeError worded like the engine's own for a parameter declared as `array`. */
[[noreturn]] static void notArray(const char *func, uint32_t arg, const char *name, zval *given) {
    zend_type_error("%s(): Argument #%u ($%s) must be of type array, %s given", func, arg, name, zend_zval_value_name(given));
    throw Thrown{};
}

static pf_image *self(zval *this_ptr) {
    pf_image *o = pf_from(Z_OBJ_P(this_ptr));
    if (UNEXPECTED(!o->box)) {
        zend_throw_exception(pf_exception_ce, "Image is not initialised: create it with a PixelForge\\Image factory", 0);
        throw Thrown{};
    }
    return o;
}

// ================================================================ PHP value helpers
static std::string toStr(zval *v) {
    zend_string *s = zval_get_string(v);
    std::string r(ZSTR_VAL(s), ZSTR_LEN(s));
    zend_string_release(s);
    chk();
    return r;
}

/** Options array: get() is `$o[$key] ?? null`, so a null value counts as absent, like `??` and isset(). */
class Opts {
  public:
    explicit Opts(HashTable *ht) : ht_(ht) {}
    explicit Opts(zval *z) : ht_(z && Z_TYPE_P(z) == IS_ARRAY ? Z_ARRVAL_P(z) : nullptr) {}

    zval *get(const char *key) const {
        if (!ht_) return nullptr;
        zval *v = zend_symtable_str_find(ht_, key, strlen(key));
        return nonNull(v);
    }
    zval *at(zend_ulong i) const {
        if (!ht_) return nullptr;
        return nonNull(zend_hash_index_find(ht_, i));
    }
    bool has(const char *key) const { return get(key) != nullptr; }
    zend_long l(const char *key, zend_long def) const {
        zval *v = get(key);
        return v ? zval_get_long(v) : def;
    }
    double d(const char *key, double def) const {
        zval *v = get(key);
        return v ? zval_get_double(v) : def;
    }
    bool b(const char *key, bool def) const {
        zval *v = get(key);
        return v ? zend_is_true(v) : def;
    }
    std::string s(const char *key, const char *def) const {
        zval *v = get(key);
        return v ? toStr(v) : std::string(def);
    }
    HashTable *ht() const { return ht_; }

  private:
    static zval *nonNull(zval *v) {
        if (!v) return nullptr;
        ZVAL_DEREF(v);
        return Z_TYPE_P(v) == IS_NULL ? nullptr : v;
    }
    HashTable *ht_;
};

/** limitInputPixels: default sharp's limit, false = unlimited (0). */
static zend_long limitOf(const Opts &o) {
    zval *v = o.get("limitInputPixels");
    if (!v) return DEFAULT_LIMIT;
    if (Z_TYPE_P(v) == IS_FALSE) return 0;
    return zval_get_long(v);
}

static zend_long pagesOf(const Opts &o) {
    zval *a = o.get("animated");
    if (a && zend_is_true(a)) return -1;
    return o.l("pages", 1);
}

/** Number or list of numbers -> "1.5,2,3" for the core (exact round trip). */
static std::string csv(zval *v) {
    auto num = [](zval *x) {
        char buf[64];
        snprintf(buf, sizeof buf, "%.17g", zval_get_double(x));
        return std::string(buf);
    };
    if (v && Z_TYPE_P(v) == IS_ARRAY) {
        std::string out;
        zval *x;
        bool first = true;
        ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(v), x) {
            if (!first) out += ',';
            out += num(x);
            first = false;
        }
        ZEND_HASH_FOREACH_END();
        return out;
    }
    zval zero;
    ZVAL_LONG(&zero, 0);
    return num(v ? v : &zero);
}

// ================================================================ Color / Gravity
using Rgba = std::array<double, 4>;

static std::string asciiLower(std::string s) {
    for (auto &c : s)
        if (c >= 'A' && c <= 'Z') c = (char) (c - 'A' + 'a');
    return s;
}

static std::string phpTrim(const std::string &s) {
    const char *ws = " \t\n\r\v";
    size_t b = 0, e = s.size();
    while (b < e && (strchr(ws, s[b]) || s[b] == '\0')) b++;
    while (e > b && (strchr(ws, s[e - 1]) || s[e - 1] == '\0')) e--;
    return s.substr(b, e - b);
}

/** Color::parse(): r,g,b 0..255 and alpha 0..255. */
static Rgba parseColor(zval *c) {
    if (c && Z_TYPE_P(c) == IS_ARRAY) {
        Opts o(c);
        auto pick = [&](const char *key, zend_ulong i, double def) {
            zval *v = o.get(key);
            if (!v) v = o.at(i);
            return v ? zval_get_double(v) : def;
        };
        double r = pick("r", 0, 0), g = pick("g", 1, 0), b = pick("b", 2, 0), a = pick("alpha", 3, 1);
        return {r, g, b, a * 255.0};
    }
    zval null;
    ZVAL_NULL(&null);
    std::string orig = toStr(c ? c : &null);
    std::string s = asciiLower(phpTrim(orig));
    if (s == "transparent") return {0, 0, 0, 0};
    static const struct {
        const char *name, *hex;
    } named[] = {
        {"white", "ffffff"},  {"black", "000000"},     {"red", "ff0000"},       {"lime", "00ff00"},     {"green", "008000"},
        {"blue", "0000ff"},   {"yellow", "ffff00"},    {"cyan", "00ffff"},      {"aqua", "00ffff"},     {"magenta", "ff00ff"},
        {"fuchsia", "ff00ff"}, {"gray", "808080"},     {"grey", "808080"},      {"silver", "c0c0c0"},   {"maroon", "800000"},
        {"olive", "808000"},  {"navy", "000080"},      {"teal", "008080"},      {"purple", "800080"},   {"orange", "ffa500"},
        {"pink", "ffc0cb"},   {"brown", "a52a2a"},     {"gold", "ffd700"},      {"indigo", "4b0082"},   {"violet", "ee82ee"},
        {"lightgray", "d3d3d3"}, {"lightgrey", "d3d3d3"}, {"darkgray", "a9a9a9"}, {"darkgrey", "a9a9a9"},
    };
    for (const auto &n : named) {
        if (s == n.name) {
            s = n.hex;
            break;
        }
    }
    if (!s.empty() && s[0] == '#') s = s.substr(1);
    if (s.size() == 3 || s.size() == 4) {
        std::string e;
        for (char ch : s) e += std::string(2, ch);
        s = e;
    }
    bool hex = !s.empty();
    for (char ch : s) hex = hex && ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'));
    if ((s.size() != 6 && s.size() != 8) || !hex) invalidArg("Invalid colour: " + orig);
    auto byte = [&](size_t i) { return (double) std::stoi(s.substr(i, 2), nullptr, 16); };
    return {byte(0), byte(2), byte(4), s.size() == 8 ? byte(6) : 255.0};
}

static Rgba colorOr(const Opts &o, const char *key, const Rgba &def) {
    zval *v = o.get(key);
    return v ? parseColor(v) : def;
}

static const Rgba kBlack = {0, 0, 0, 255};
static const Rgba kWhite = {255, 255, 255, 255};

static std::string normaliseGravity(const std::string &g) {
    static const struct {
        const char *alias, *name;
    } aliases[] = {
        {"center", "centre"},         {"centre", "centre"},         {"top", "north"},
        {"right top", "northeast"},   {"top right", "northeast"},   {"right", "east"},
        {"right bottom", "southeast"}, {"bottom right", "southeast"}, {"bottom", "south"},
        {"left bottom", "southwest"}, {"bottom left", "southwest"}, {"left", "west"},
        {"left top", "northwest"},    {"top left", "northwest"},    {"north", "north"},
        {"northeast", "northeast"},   {"east", "east"},             {"southeast", "southeast"},
        {"south", "south"},           {"southwest", "southwest"},   {"west", "west"},
        {"northwest", "northwest"},   {"entropy", "entropy"},       {"attention", "attention"},
    };
    std::string key = asciiLower(phpTrim(g));
    for (const auto &a : aliases) {
        if (key == a.alias) return a.name;
    }
    invalidArg("Invalid position/gravity: " + g);
}

// ================================================================ inputs
/** A pipeline used as an operand: either borrowed from an Image or created for the call (then freed). */
struct Operand {
    ImageBox *box = nullptr;
    bool owned = false;
    Operand() = default;
    Operand(ImageBox *b, bool o) : box(b), owned(o) {}
    Operand(Operand &&x) noexcept : box(x.box), owned(x.owned) { x.box = nullptr; }
    Operand(const Operand &) = delete;
    ~Operand() {
        if (owned && box) pixelforge::pf_box_free(box);
    }
};

static ImageBox *made(ImageBox *b) {
    chk();
    if (!b) {  // the core reports every failure as an exception; this is only a safety net
        zend_throw_exception(pf_exception_ce, "pixelforge: could not create the image", 0);
        throw Thrown{};
    }
    return b;
}

static ImageBox *newFromFile(const std::string &path, const Opts &o) {
    std::string failOn = o.s("failOn", "warning");
    zend_long limit = limitOf(o);
    bool autoOrient = o.b("autoOrient", false);
    zend_long pages = pagesOf(o), page = o.l("page", 0);
    double density = o.d("density", 0);
    bool unlimited = o.b("unlimited", false), ignoreIcc = o.b("ignoreIcc", false);
    return made(php_pixelforge_from_file(path, failOn, limit, autoOrient, pages, page, density, unlimited, ignoreIcc));
}

static ImageBox *newFromRaw(zend_string *data, const Opts &raw) {
    zend_long w = raw.l("width", 0), h = raw.l("height", 0), ch = raw.l("channels", 0);
    std::string depth = raw.s("depth", "uchar");
    bool pre = raw.b("premultiplied", false);
    return made(php_pixelforge_from_raw(String(data), w, h, ch, depth, pre, limitOf(raw)));
}

static ImageBox *newFromBuffer(zend_string *data, const Opts &o) {
    if (zval *raw = o.get("raw")) {
        if (Z_TYPE_P(raw) != IS_ARRAY) notArray("PixelForge\\Image::fromRaw", 2, "raw", raw);
        return newFromRaw(data, Opts(raw));
    }
    std::string failOn = o.s("failOn", "warning");
    zend_long limit = limitOf(o);
    bool autoOrient = o.b("autoOrient", false);
    zend_long pages = pagesOf(o), page = o.l("page", 0);
    double density = o.d("density", 0);
    bool unlimited = o.b("unlimited", false), ignoreIcc = o.b("ignoreIcc", false);
    return made(php_pixelforge_from_buffer(String(data), failOn, limit, autoOrient, pages, page, density, unlimited, ignoreIcc));
}

static ImageBox *newCreate(const Opts &o) {
    Rgba c = colorOr(o, "background", {0, 0, 0, 255});
    zval *noise = o.get("noise");
    Opts n(noise);
    bool emptyNoise = !noise || (Z_TYPE_P(noise) == IS_ARRAY && zend_hash_num_elements(Z_ARRVAL_P(noise)) == 0);
    if (!emptyNoise && !n.has("type")) invalidArg("Invalid noise: 'type' is required (e.g. 'gaussian')");
    zend_long w = o.l("width", 0), h = o.l("height", 0), ch = o.l("channels", 4);
    std::string type = n.s("type", "");
    double mean = n.d("mean", 128), sigma = n.d("sigma", 30);
    return made(php_pixelforge_create(w, h, ch, c[0], c[1], c[2], c[3], type, mean, sigma, limitOf(o)));
}

static ImageBox *newText(const Opts &o) {
    std::string text = o.s("text", ""), font = o.s("font", ""), fontfile = o.s("fontfile", "");
    zend_long w = o.l("width", 0), h = o.l("height", 0);
    std::string align = o.s("align", "left");
    bool justify = o.b("justify", false);
    zend_long dpi = o.l("dpi", 0);
    bool rgba = o.b("rgba", false);
    zend_long spacing = o.l("spacing", 0);
    std::string wrap = o.s("wrap", "word");
    return made(php_pixelforge_text(text, font, fontfile, w, h, align, justify, dpi, rgba, spacing, wrap, limitOf(o)));
}

static ImageBox *newFromString(zval *v, bool buffer) {
    zend_string *s = zval_get_string(v);
    chk();
    ImageBox *b = nullptr;
    try {
        Opts none(static_cast<HashTable *>(nullptr));
        b = buffer ? newFromBuffer(s, none) : newFromFile(std::string(ZSTR_VAL(s), ZSTR_LEN(s)), none);
    } catch (...) {
        zend_string_release(s);
        throw;
    }
    zend_string_release(s);
    return b;
}

/**
 * Operand of composite / join / joinChannel / boolean:
 *   Image | ['file' => path] | ['buffer' => bytes] | ['create' => [...]] | ['text' => [...]] | ['raw' => [...], 'input' => pixels]
 *   | string (image bytes if they look like an image, otherwise a file path; bytes are never used as a file name).
 */
static Operand operandOf(zval *in) {
    if (in) ZVAL_DEREF(in);
    if (in && Z_TYPE_P(in) == IS_OBJECT && instanceof_function(Z_OBJCE_P(in), pf_image_ce)) {
        pf_image *o = pf_from(Z_OBJ_P(in));
        if (!o->box) {
            zend_throw_exception(pf_exception_ce, "Image is not initialised: create it with a PixelForge\\Image factory", 0);
            throw Thrown{};
        }
        return Operand(o->box, false);
    }
    if (in && Z_TYPE_P(in) == IS_ARRAY) {
        Opts o(in);
        if (zval *f = o.get("file")) return Operand(newFromString(f, false), true);
        if (zval *b = o.get("buffer")) return Operand(newFromString(b, true), true);
        if (zval *c = o.get("create")) {
            if (Z_TYPE_P(c) != IS_ARRAY) notArray("PixelForge\\Image::create", 1, "options", c);
            return Operand(newCreate(Opts(c)), true);
        }
        if (zval *t = o.get("text")) {
            if (Z_TYPE_P(t) != IS_ARRAY) notArray("PixelForge\\Image::text", 1, "options", t);
            return Operand(newText(Opts(t)), true);
        }
        if (zval *r = o.get("raw")) {
            if (Z_TYPE_P(r) != IS_ARRAY) notArray("PixelForge\\Image::fromRaw", 2, "raw", r);
            zval *px = o.get("input");
            zend_string *s = px ? zval_get_string(px) : ZSTR_EMPTY_ALLOC();
            chk();
            ImageBox *box = nullptr;
            try {
                box = newFromRaw(s, Opts(r));
            } catch (...) {
                zend_string_release(s);
                throw;
            }
            zend_string_release(s);
            return Operand(box, true);
        }
        invalidArg("Invalid input array: expected one of file, buffer, create, text, raw");
    }
    if (in && Z_TYPE_P(in) == IS_STRING && Z_STRLEN_P(in) > 0) {
        bool isImage = php_pixelforge_is_image(String(Z_STR_P(in)));
        chk();
        return Operand(isImage ? newFromString(in, true) : newFromString(in, false), true);
    }
    invalidArg("Invalid input: expected an Image, a file path, image bytes or an input array");
}

// ================================================================ arginfo
#define PF_RET_IMAGE(name, req) ZEND_BEGIN_ARG_WITH_RETURN_OBJ_INFO_EX(name, 0, req, PixelForge\\Image, 0)
#define PF_OPTS(name) ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, name, IS_ARRAY, 0, "[]")

PF_RET_IMAGE(arginfo_from_file, 1)
ZEND_ARG_TYPE_INFO(0, path, IS_STRING, 0)
PF_OPTS(options)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_from_buffer, 1)
ZEND_ARG_TYPE_INFO(0, data, IS_STRING, 0)
PF_OPTS(options)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_from_raw, 2)
ZEND_ARG_TYPE_INFO(0, data, IS_STRING, 0)
ZEND_ARG_TYPE_INFO(0, raw, IS_ARRAY, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_options_req, 1)
ZEND_ARG_TYPE_INFO(0, options, IS_ARRAY, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_join, 1)
ZEND_ARG_TYPE_INFO(0, inputs, IS_ARRAY, 0)
PF_OPTS(options)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_none, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_handle, 0, 0, IS_MIXED, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_resize, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, width, IS_LONG, 1, "null")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, height, IS_LONG, 1, "null")
PF_OPTS(options)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_extract, 1)
ZEND_ARG_TYPE_INFO(0, region, IS_ARRAY, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_extend, 1)
ZEND_ARG_TYPE_MASK(0, extend, MAY_BE_LONG | MAY_BE_ARRAY, NULL)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_options_opt, 0)
PF_OPTS(options)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_rotate, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, angle, IS_DOUBLE, 1, "null")
PF_OPTS(options)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_affine, 1)
ZEND_ARG_TYPE_INFO(0, matrix, IS_ARRAY, 0)
PF_OPTS(options)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_median, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, size, IS_LONG, 0, "3")
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_blur, 0)
ZEND_ARG_TYPE_MASK(0, sigma, MAY_BE_DOUBLE | MAY_BE_ARRAY, "0.0")
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_gamma, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, gamma, IS_DOUBLE, 0, "2.2")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, gammaOut, IS_DOUBLE, 1, "null")
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_threshold, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, threshold, IS_LONG, 0, "128")
PF_OPTS(options)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_linear, 0)
ZEND_ARG_TYPE_MASK(0, a, MAY_BE_DOUBLE | MAY_BE_ARRAY, "1.0")
ZEND_ARG_TYPE_MASK(0, b, MAY_BE_DOUBLE | MAY_BE_ARRAY, "0.0")
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_tint, 1)
ZEND_ARG_TYPE_INFO(0, color, IS_MIXED, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_grey, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, grey, _IS_BOOL, 0, "true")
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_space, 1)
ZEND_ARG_TYPE_INFO(0, space, IS_STRING, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_ensure_alpha, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, alpha, IS_DOUBLE, 0, "1.0")
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_extract_channel, 1)
ZEND_ARG_TYPE_MASK(0, channel, MAY_BE_LONG | MAY_BE_STRING, NULL)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_join_channel, 1)
ZEND_ARG_TYPE_INFO(0, images, IS_MIXED, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_bandbool, 1)
ZEND_ARG_TYPE_INFO(0, op, IS_STRING, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_boolean, 2)
ZEND_ARG_TYPE_INFO(0, operand, IS_MIXED, 0)
ZEND_ARG_TYPE_INFO(0, op, IS_STRING, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_morph, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, width, IS_LONG, 0, "1")
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_convolve, 1)
ZEND_ARG_TYPE_INFO(0, kernel, IS_ARRAY, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_recomb, 1)
ZEND_ARG_TYPE_INFO(0, matrix, IS_ARRAY, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_composite, 1)
ZEND_ARG_TYPE_INFO(0, layers, IS_ARRAY, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_format_opts, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, o, IS_ARRAY, 0, "[]")
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_to_format, 1)
ZEND_ARG_TYPE_INFO(0, format, IS_STRING, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, o, IS_ARRAY, 0, "[]")
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_timeout, 1)
ZEND_ARG_TYPE_INFO(0, o, IS_ARRAY, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_icc, 1)
ZEND_ARG_TYPE_INFO(0, profile, IS_STRING, 0)
ZEND_END_ARG_INFO()

PF_RET_IMAGE(arginfo_exif, 1)
ZEND_ARG_TYPE_INFO(0, exif, IS_ARRAY, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_to_file, 0, 1, IS_ARRAY, 0)
ZEND_ARG_TYPE_INFO(0, path, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_to_buffer, 0, 0, IS_STRING, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, format, IS_STRING, 1, "null")
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_to_buffer_info, 0, 0, IS_ARRAY, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, format, IS_STRING, 1, "null")
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_array_none, 0, 0, IS_ARRAY, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_INFO_EX(arginfo_ctor, 0, 0, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_gravity_normalise, 0, 1, IS_STRING, 0)
ZEND_ARG_TYPE_INFO(0, g, IS_STRING, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_color_parse, 0, 1, IS_ARRAY, 0)
ZEND_ARG_TYPE_INFO(0, c, IS_MIXED, 0)
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_concurrency, 0, 0, IS_LONG, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, n, IS_LONG, 1, "null")
ZEND_END_ARG_INFO()

ZEND_BEGIN_ARG_WITH_RETURN_TYPE_INFO_EX(arginfo_cache, 0, 0, IS_VOID, 0)
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, memoryMb, IS_LONG, 0, "50")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, files, IS_LONG, 0, "20")
ZEND_ARG_TYPE_INFO_WITH_DEFAULT_VALUE(0, items, IS_LONG, 0, "100")
ZEND_END_ARG_INFO()

// ================================================================ Image: inputs
#define RETURN_THIS() RETURN_OBJ_COPY(Z_OBJ_P(ZEND_THIS))

PHP_METHOD(PixelForge_Image, __construct) {
    ZEND_PARSE_PARAMETERS_NONE();
}

PHP_METHOD(PixelForge_Image, fromFile) {
    zend_string *path;
    HashTable *options = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 2)
    Z_PARAM_STR(path)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_wrap(return_value, newFromFile(std::string(ZSTR_VAL(path), ZSTR_LEN(path)), Opts(options)));
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, fromBuffer) {
    zend_string *data;
    HashTable *options = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 2)
    Z_PARAM_STR(data)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_wrap(return_value, newFromBuffer(data, Opts(options)));
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, fromRaw) {
    zend_string *data;
    HashTable *raw;
    ZEND_PARSE_PARAMETERS_START(2, 2)
    Z_PARAM_STR(data)
    Z_PARAM_ARRAY_HT(raw)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_wrap(return_value, newFromRaw(data, Opts(raw)));
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, create) {
    HashTable *options;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_wrap(return_value, newCreate(Opts(options)));
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, text) {
    HashTable *options;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_wrap(return_value, newText(Opts(options)));
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, join) {
    HashTable *inputs, *options = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 2)
    Z_PARAM_ARRAY_HT(inputs)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY Opts o(options);
    Rgba bg = colorOr(o, "background", kBlack);
    bool animated = o.b("animated", false);
    zend_long across = o.l("across", 1), shim = o.l("shim", 0);
    std::string halign = o.s("halign", "left"), valign = o.s("valign", "top");
    ImageBox *box = made(php_pixelforge_join_new(animated, across, shim, bg[0], bg[1], bg[2], bg[3], halign, valign, limitOf(o)));
    pf_wrap(return_value, box);  // owned by the PHP object from here on, also if an input fails
    zval *in;
    ZEND_HASH_FOREACH_VAL(inputs, in) {
        Operand op = operandOf(in);
        php_pixelforge_join_add(box, op.box);
        chk();
    }
    ZEND_HASH_FOREACH_END();
    } catch (const Thrown &) {
        zval_ptr_dtor(return_value);
        ZVAL_UNDEF(return_value);
        RETURN_THROWS();
    }
}

PHP_METHOD(PixelForge_Image, clone) {
    ZEND_PARSE_PARAMETERS_NONE();
    PF_TRY pf_image *o = self(ZEND_THIS);
    pf_wrap(return_value, made(php_pixelforge_clone(o->box)), o->keep);
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, handle) {
    ZEND_PARSE_PARAMETERS_NONE();
    RETURN_THIS();
}

// ================================================================ Image: geometry
/** Runs a core step and returns $this, or rethrows its exception. */
#define PF_STEP(call)                                                                                                  \
    do {                                                                                                               \
        call;                                                                                                          \
        chk();                                                                                                         \
    } while (0)

PHP_METHOD(PixelForge_Image, resize) {
    zend_long width = 0, height = 0;
    bool wNull = true, hNull = true;
    HashTable *options = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 3)
    Z_PARAM_OPTIONAL
    Z_PARAM_LONG_OR_NULL(width, wNull)
    Z_PARAM_LONG_OR_NULL(height, hNull)
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    Opts o(options);
    zend_long w = wNull ? o.l("width", 0) : width;
    zend_long h = hNull ? o.l("height", 0) : height;
    Rgba bg = colorOr(o, "background", kBlack);
    zval *pos = o.get("position");
    if (!pos) pos = o.get("gravity");
    std::string position = normaliseGravity(pos ? toStr(pos) : "centre");
    std::string fit = o.s("fit", "cover");
    bool noEnlarge = o.b("withoutEnlargement", false), noReduce = o.b("withoutReduction", false);
    std::string kernel = o.s("kernel", "lanczos3");
    bool fast = o.b("fastShrinkOnLoad", true);
    PF_STEP(php_pixelforge_resize(img->box, w, h, fit, position, bg[0], bg[1], bg[2], bg[3], noEnlarge, noReduce, kernel, fast));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, extract) {
    HashTable *region;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ARRAY_HT(region)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    Opts r(region);
    PF_STEP(php_pixelforge_extract(img->box, r.l("left", 0), r.l("top", 0), r.l("width", 0), r.l("height", 0)));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, extend) {
    HashTable *ht = nullptr;
    zend_long all = 0;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ARRAY_HT_OR_LONG(ht, all)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    zend_long top = all, bottom = all, left = all, right = all;
    std::string with = "background";
    Rgba bg = kBlack;
    if (ht) {
        Opts e(ht);
        bg = colorOr(e, "background", kBlack);
        top = e.l("top", 0), bottom = e.l("bottom", 0), left = e.l("left", 0), right = e.l("right", 0);
        with = e.s("extendWith", "background");
    }
    PF_STEP(php_pixelforge_extend(img->box, top, bottom, left, right, with, bg[0], bg[1], bg[2], bg[3]));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, trim) {
    HashTable *options = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    Opts o(options);
    bool useBg = o.has("background");
    Rgba bg = colorOr(o, "background", kBlack);
    PF_STEP(php_pixelforge_trim(img->box, o.d("threshold", 10), useBg, bg[0], bg[1], bg[2], o.b("lineArt", false)));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, autoOrient) {
    ZEND_PARSE_PARAMETERS_NONE();
    PF_TRY PF_STEP(php_pixelforge_auto_orient(self(ZEND_THIS)->box));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, rotate) {
    double angle = 0;
    bool angleNull = true;
    HashTable *options = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 2)
    Z_PARAM_OPTIONAL
    Z_PARAM_DOUBLE_OR_NULL(angle, angleNull)
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    if (angleNull) {
        PF_STEP(php_pixelforge_auto_orient(img->box));  // rotate() without an angle = auto-orient (sharp)
    } else {
        Rgba bg = colorOr(Opts(options), "background", kBlack);
        PF_STEP(php_pixelforge_rotate(img->box, angle, bg[0], bg[1], bg[2], bg[3]));
    }
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, flip) {
    ZEND_PARSE_PARAMETERS_NONE();
    PF_TRY PF_STEP(php_pixelforge_flip(self(ZEND_THIS)->box));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, flop) {
    ZEND_PARSE_PARAMETERS_NONE();
    PF_TRY PF_STEP(php_pixelforge_flop(self(ZEND_THIS)->box));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, affine) {
    HashTable *matrix, *options = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 2)
    Z_PARAM_ARRAY_HT(matrix)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    Opts o(options), m(matrix);
    Rgba bg = colorOr(o, "background", kBlack);
    auto cell = [&](zend_ulong i) {
        zval *v = m.at(i);
        return v ? zval_get_double(v) : 0.0;
    };
    std::string interp = o.s("interpolator", "bicubic");
    PF_STEP(php_pixelforge_affine(img->box, cell(0), cell(1), cell(2), cell(3), bg[0], bg[1], bg[2], bg[3], interp,
                                  o.d("idx", 0), o.d("idy", 0), o.d("odx", 0), o.d("ody", 0)));
    RETURN_THIS();
    PF_CATCH
}

// ================================================================ Image: operations
PHP_METHOD(PixelForge_Image, sharpen) {
    HashTable *options = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY Opts o(options);
    PF_STEP(php_pixelforge_sharpen(self(ZEND_THIS)->box, o.d("sigma", 0), o.d("m1", 1.0), o.d("m2", 2.0), o.d("x1", 2.0),
                                   o.d("y2", 10.0), o.d("y3", 20.0)));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, median) {
    zend_long size = 3;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_LONG(size)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY PF_STEP(php_pixelforge_median(self(ZEND_THIS)->box, size));
    RETURN_THIS();
    PF_CATCH
}

/** float|array parameter: an array, or a number coerced like any float parameter (weak or strict mode). */
static bool floatOrArray(zval *arg, uint32_t num, double &d, HashTable *&ht) {
    ht = nullptr;
    if (Z_TYPE_P(arg) == IS_ARRAY) {
        ht = Z_ARRVAL_P(arg);
        return true;
    }
    if (zend_parse_arg_double(arg, &d, nullptr, false, num)) return true;
    zend_argument_type_error(num, "must be of type array|float, %s given", zend_zval_value_name(arg));
    return false;
}

PHP_METHOD(PixelForge_Image, blur) {
    zval *arg = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_ZVAL(arg)
    ZEND_PARSE_PARAMETERS_END();
    double sigma = 0;
    HashTable *ht = nullptr;
    if (arg && !floatOrArray(arg, 1, sigma, ht)) RETURN_THROWS();
    PF_TRY pf_image *img = self(ZEND_THIS);
    if (ht) {
        Opts o(ht);
        sigma = o.d("sigma", 0);
        std::string precision = o.s("precision", "integer");
        PF_STEP(php_pixelforge_blur(img->box, sigma, precision, o.d("minAmplitude", 0.2)));
    } else {
        PF_STEP(php_pixelforge_blur(img->box, sigma, "integer", 0.2));
    }
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, flatten) {
    HashTable *options = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    Rgba bg = colorOr(Opts(options), "background", kBlack);
    PF_STEP(php_pixelforge_flatten(img->box, bg[0], bg[1], bg[2]));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, unflatten) {
    ZEND_PARSE_PARAMETERS_NONE();
    PF_TRY PF_STEP(php_pixelforge_unflatten(self(ZEND_THIS)->box));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, gamma) {
    double gamma = 2.2, out = 0;
    bool outNull = true;
    ZEND_PARSE_PARAMETERS_START(0, 2)
    Z_PARAM_OPTIONAL
    Z_PARAM_DOUBLE(gamma)
    Z_PARAM_DOUBLE_OR_NULL(out, outNull)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY PF_STEP(php_pixelforge_gamma(self(ZEND_THIS)->box, gamma, outNull ? gamma : out));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, negate) {
    HashTable *options = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY PF_STEP(php_pixelforge_negate(self(ZEND_THIS)->box, Opts(options).b("alpha", true)));
    RETURN_THIS();
    PF_CATCH
}

static void normaliseImpl(INTERNAL_FUNCTION_PARAMETERS) {
    HashTable *options = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY Opts o(options);
    PF_STEP(php_pixelforge_normalise(self(ZEND_THIS)->box, o.d("lower", 1), o.d("upper", 99)));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, normalise) {
    normaliseImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU);
}

PHP_METHOD(PixelForge_Image, normalize) {
    normaliseImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU);
}

PHP_METHOD(PixelForge_Image, clahe) {
    HashTable *options;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY Opts o(options);
    PF_STEP(php_pixelforge_clahe(self(ZEND_THIS)->box, o.l("width", 0), o.l("height", 0), o.l("maxSlope", 3)));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, threshold) {
    zend_long threshold = 128;
    HashTable *options = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 2)
    Z_PARAM_OPTIONAL
    Z_PARAM_LONG(threshold)
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY Opts o(options);
    zval *g = o.get("greyscale");
    if (!g) g = o.get("grayscale");
    bool grey = g ? zend_is_true(g) : true;
    PF_STEP(php_pixelforge_threshold(self(ZEND_THIS)->box, threshold, grey));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, linear) {
    zval *a = nullptr, *b = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 2)
    Z_PARAM_OPTIONAL
    Z_PARAM_ZVAL(a)
    Z_PARAM_ZVAL(b)
    ZEND_PARSE_PARAMETERS_END();
    double da = 1.0, db = 0.0;
    HashTable *ha = nullptr, *hb = nullptr;
    if (a && !floatOrArray(a, 1, da, ha)) RETURN_THROWS();
    if (b && !floatOrArray(b, 2, db, hb)) RETURN_THROWS();
    PF_TRY pf_image *img = self(ZEND_THIS);
    zval za, zb;
    if (ha) ZVAL_ARR(&za, ha); else ZVAL_DOUBLE(&za, da);
    if (hb) ZVAL_ARR(&zb, hb); else ZVAL_DOUBLE(&zb, db);
    PF_STEP(php_pixelforge_linear(img->box, csv(&za), csv(&zb)));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, modulate) {
    HashTable *options;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY Opts o(options);
    PF_STEP(php_pixelforge_modulate(self(ZEND_THIS)->box, o.d("brightness", 1), o.d("saturation", 1), o.d("hue", 0),
                                    o.d("lightness", 0)));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, tint) {
    zval *color;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ZVAL(color)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    Rgba c = parseColor(color);
    PF_STEP(php_pixelforge_tint(img->box, c[0], c[1], c[2]));
    RETURN_THIS();
    PF_CATCH
}

static void greyscaleImpl(INTERNAL_FUNCTION_PARAMETERS) {
    bool grey = true;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_BOOL(grey)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    if (grey) PF_STEP(php_pixelforge_colourspace(img->box, "b-w"));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, greyscale) {
    greyscaleImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU);
}

PHP_METHOD(PixelForge_Image, grayscale) {
    greyscaleImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU);
}

static void colourspaceImpl(INTERNAL_FUNCTION_PARAMETERS) {
    zend_string *space;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_STR(space)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY PF_STEP(php_pixelforge_colourspace(self(ZEND_THIS)->box, String(space)));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, toColourspace) {
    colourspaceImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU);
}

PHP_METHOD(PixelForge_Image, toColorspace) {
    colourspaceImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU);
}

PHP_METHOD(PixelForge_Image, removeAlpha) {
    ZEND_PARSE_PARAMETERS_NONE();
    PF_TRY PF_STEP(php_pixelforge_remove_alpha(self(ZEND_THIS)->box));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, ensureAlpha) {
    double alpha = 1.0;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_DOUBLE(alpha)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY PF_STEP(php_pixelforge_ensure_alpha(self(ZEND_THIS)->box, alpha));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, extractChannel) {
    zend_string *name = nullptr;
    zend_long channel = 0;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_STR_OR_LONG(name, channel)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    if (name) {
        std::string n(ZSTR_VAL(name), ZSTR_LEN(name));
        if (n == "red") channel = 0;
        else if (n == "green") channel = 1;
        else if (n == "blue") channel = 2;
        else if (n == "alpha") channel = 3;
        else invalidArg("Invalid channel: " + n);
    }
    PF_STEP(php_pixelforge_extract_channel(img->box, channel));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, joinChannel) {
    zval *images;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ZVAL(images)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    bool isArray = Z_TYPE_P(images) == IS_ARRAY;
    Opts o(images);
    bool single = isArray && (o.has("file") || o.has("buffer") || o.has("create") || o.has("text") || o.has("raw"));
    if (isArray && !single) {
        zval *in;
        ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(images), in) {
            Operand op = operandOf(in);
            PF_STEP(php_pixelforge_join_channel(img->box, op.box));
        }
        ZEND_HASH_FOREACH_END();
    } else {
        Operand op = operandOf(images);
        PF_STEP(php_pixelforge_join_channel(img->box, op.box));
    }
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, bandbool) {
    zend_string *op;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_STR(op)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY PF_STEP(php_pixelforge_bandbool(self(ZEND_THIS)->box, String(op)));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, boolean) {
    zval *operand;
    zend_string *op;
    ZEND_PARSE_PARAMETERS_START(2, 2)
    Z_PARAM_ZVAL(operand)
    Z_PARAM_STR(op)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    Operand other = operandOf(operand);
    PF_STEP(php_pixelforge_boolean(img->box, other.box, String(op)));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, dilate) {
    zend_long width = 1;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_LONG(width)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY PF_STEP(php_pixelforge_dilate(self(ZEND_THIS)->box, width));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, erode) {
    zend_long width = 1;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_LONG(width)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY PF_STEP(php_pixelforge_erode(self(ZEND_THIS)->box, width));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, convolve) {
    HashTable *kernel;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ARRAY_HT(kernel)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    Opts k(kernel);
    zend_long w = k.l("width", 0), h = k.l("height", 0);
    std::string values = csv(k.get("kernel"));
    PF_STEP(php_pixelforge_convolve(img->box, w, h, values, k.d("scale", 0), k.d("offset", 0)));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, recomb) {
    HashTable *matrix;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ARRAY_HT(matrix)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    std::string flat;
    zval *row, *v;
    ZEND_HASH_FOREACH_VAL(matrix, row) {
        ZVAL_DEREF(row);
        if (Z_TYPE_P(row) != IS_ARRAY) continue;
        ZEND_HASH_FOREACH_VAL(Z_ARRVAL_P(row), v) {
            if (!flat.empty()) flat += ',';
            flat += csv(v);
        }
        ZEND_HASH_FOREACH_END();
    }
    ZEND_HASH_FOREACH_END();
    PF_STEP(php_pixelforge_recomb(img->box, flat));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, composite) {
    HashTable *layers;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ARRAY_HT(layers)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    zval *layer;
    ZEND_HASH_FOREACH_VAL(layers, layer) {
        ZVAL_DEREF(layer);
        Opts l(layer);
        zval *input = l.get("input");
        zval *buffer = l.get("buffer");
        Operand over = buffer && zend_is_true(buffer) && input && Z_TYPE_P(input) == IS_STRING
                           ? Operand(newFromString(input, true), true)
                           : operandOf(input);
        bool hasPos = l.has("left") && l.has("top");
        std::string gravity = normaliseGravity(l.s("gravity", "centre"));
        zend_long left = hasPos ? l.l("left", 0) : NO_POSITION, top = hasPos ? l.l("top", 0) : NO_POSITION;
        std::string blend = l.s("blend", "over");
        PF_STEP(php_pixelforge_composite(img->box, over.box, gravity, left, top, blend, l.b("tile", false),
                                         l.b("premultiplied", false)));
    }
    ZEND_HASH_FOREACH_END();
    RETURN_THIS();
    PF_CATCH
}

// ================================================================ Image: output format
static void setOutput(pf_image *img, const std::string &format, const Opts &o) {
    zval *nl = o.get("nearLossless");
    zend_long nearLossless = !nl ? -1 : Z_TYPE_P(nl) == IS_TRUE ? 60 : zval_get_long(nl);
    zval *prog = o.get("progressive");
    if (!prog) prog = o.get("interlace");
    zval *pal = o.get("palette");
    bool palette = pal ? zend_is_true(pal) : (o.has("colours") || o.has("colors"));
    zval *col = o.get("colours");
    if (!col) col = o.get("colors");
    zval *opt = o.get("optimiseCoding");
    if (!opt) opt = o.get("optimizeCoding");
    zval *delay = o.get("delay");
    zval emptyList;
    ZVAL_EMPTY_ARRAY(&emptyList);
    std::string delays = csv(delay ? delay : &emptyList);
    std::string chroma = o.s("chromaSubsampling", ""), compression = o.s("compression", ""), predictor = o.s("predictor", "");
    PF_STEP(php_pixelforge_output(
        img->box, format, o.l("quality", -1), o.b("lossless", false), o.l("effort", -1), prog ? zend_is_true(prog) : false,
        chroma, o.b("mozjpeg", false), o.l("compressionLevel", 6), palette, col ? zval_get_long(col) : 256,
        o.d("dither", 1.0), o.b("adaptiveFiltering", false), nearLossless, o.b("smartSubsample", false),
        o.l("alphaQuality", 100), o.l("bitdepth", 8), compression, predictor, o.b("tile", false), o.l("tileWidth", 256),
        o.l("tileHeight", 256), o.b("pyramid", false), o.l("loop", -1), delays, o.b("minSize", false), o.b("mixed", false),
        o.d("interFrameMaxError", 0), o.d("interPaletteMaxError", 3), o.b("reuse", false), opt ? zend_is_true(opt) : true));
}

static void formatImpl(INTERNAL_FUNCTION_PARAMETERS, const char *format) {
    HashTable *o = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY_HT(o)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY setOutput(self(ZEND_THIS), format, Opts(o));
    RETURN_THIS();
    PF_CATCH
}

#define PF_FORMAT(name)                                                                                                \
    PHP_METHOD(PixelForge_Image, name) {                                                                               \
        formatImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU, #name);                                                           \
    }
PF_FORMAT(jpeg)
PF_FORMAT(png)
PF_FORMAT(webp)
PF_FORMAT(avif)
PF_FORMAT(heif)
PF_FORMAT(gif)
PF_FORMAT(tiff)
PF_FORMAT(jxl)

PHP_METHOD(PixelForge_Image, raw) {
    ZEND_PARSE_PARAMETERS_NONE();
    PF_TRY setOutput(self(ZEND_THIS), "raw", Opts(static_cast<HashTable *>(nullptr)));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, toFormat) {
    zend_string *format;
    HashTable *o = nullptr;
    ZEND_PARSE_PARAMETERS_START(1, 2)
    Z_PARAM_STR(format)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY_HT(o)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY setOutput(self(ZEND_THIS), std::string(ZSTR_VAL(format), ZSTR_LEN(format)), Opts(o));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, tile) {
    HashTable *options = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    Opts o(options);
    Rgba bg = colorOr(o, "background", kWhite);
    zval *centre = o.get("centre");
    if (!centre) centre = o.get("center");
    std::string layout = o.s("layout", "dz"), container = o.s("container", "fs"), depth = o.s("depth", "");
    std::string basename = o.s("basename", ""), id = o.s("id", "");
    PF_STEP(php_pixelforge_tile(img->box, o.l("size", 256), o.l("overlap", 0), o.l("angle", 0), layout, container, depth,
                                o.b("skipBlanks", false), centre ? zend_is_true(centre) : false, basename, id, bg[0], bg[1],
                                bg[2], bg[3]));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, timeout) {
    HashTable *options;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ARRAY_HT(options)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY PF_STEP(php_pixelforge_timeout(self(ZEND_THIS)->box, Opts(options).d("seconds", 0)));
    RETURN_THIS();
    PF_CATCH
}

// ================================================================ Image: metadata retention
static void keepImpl(INTERNAL_FUNCTION_PARAMETERS, zend_long add, bool replace) {
    ZEND_PARSE_PARAMETERS_NONE();
    PF_TRY pf_image *img = self(ZEND_THIS);
    img->keep = replace ? add : (img->keep | add);
    PF_STEP(php_pixelforge_keep(img->box, img->keep));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, keepMetadata) {
    keepImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU, KEEP_ALL, true);
}

PHP_METHOD(PixelForge_Image, withMetadata) {
    keepImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU, KEEP_ALL, true);
}

PHP_METHOD(PixelForge_Image, keepExif) {
    keepImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU, KEEP_EXIF, false);
}

PHP_METHOD(PixelForge_Image, keepIccProfile) {
    keepImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU, KEEP_ICC, false);
}

PHP_METHOD(PixelForge_Image, keepXmp) {
    keepImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU, KEEP_XMP, false);
}

PHP_METHOD(PixelForge_Image, withIccProfile) {
    zend_string *profile;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_STR(profile)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY PF_STEP(php_pixelforge_icc(self(ZEND_THIS)->box, String(profile)));
    RETURN_THIS();
    PF_CATCH
}

/** ['IFD0' => ['Copyright' => 'me']] -> "IFD0\x1fCopyright\x1fme" records joined by \x1e. */
static std::string flattenExif(HashTable *exif) {
    std::string out;
    zend_string *ifdKey, *tagKey;
    zend_ulong ifdIdx, tagIdx;
    zval *tags, *value;
    ZEND_HASH_FOREACH_KEY_VAL(exif, ifdIdx, ifdKey, tags) {
        std::string ifd = ifdKey ? std::string(ZSTR_VAL(ifdKey), ZSTR_LEN(ifdKey)) : std::to_string(ifdIdx);
        ZVAL_DEREF(tags);
        if (Z_TYPE_P(tags) != IS_ARRAY) continue;
        ZEND_HASH_FOREACH_KEY_VAL(Z_ARRVAL_P(tags), tagIdx, tagKey, value) {
            std::string tag = tagKey ? std::string(ZSTR_VAL(tagKey), ZSTR_LEN(tagKey)) : std::to_string(tagIdx);
            if (!out.empty()) out += '\x1e';
            out += ifd + '\x1f' + tag + '\x1f' + toStr(value);
        }
        ZEND_HASH_FOREACH_END();
    }
    ZEND_HASH_FOREACH_END();
    return out;
}

static void exifImpl(INTERNAL_FUNCTION_PARAMETERS, bool merge) {
    HashTable *exif;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ARRAY_HT(exif)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY pf_image *img = self(ZEND_THIS);
    PF_STEP(php_pixelforge_exif(img->box, flattenExif(exif), merge));
    RETURN_THIS();
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, withExif) {
    exifImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU, false);
}

PHP_METHOD(PixelForge_Image, withExifMerge) {
    exifImpl(INTERNAL_FUNCTION_PARAM_PASSTHRU, true);
}

// ================================================================ Image: sinks
static void returnArray(zval *rv, Array a) {
    chk();
    a.moveTo(rv);
}

PHP_METHOD(PixelForge_Image, toFile) {
    zend_string *path;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_STR(path)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY returnArray(return_value, php_pixelforge_to_file(self(ZEND_THIS)->box, String(path)));
    PF_CATCH
}

static Array encodeTo(zval *this_ptr, zend_string *format) {
    Array r = php_pixelforge_to_buffer(self(this_ptr)->box, format ? String(format) : String(""));
    chk();
    return r;
}

PHP_METHOD(PixelForge_Image, toBuffer) {
    zend_string *format = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_STR_OR_NULL(format)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY zval r;
    encodeTo(ZEND_THIS, format).moveTo(&r);
    zval *data = zend_hash_str_find(Z_ARRVAL(r), "data", sizeof("data") - 1);
    if (data) ZVAL_COPY(return_value, data); else ZVAL_EMPTY_STRING(return_value);
    zval_ptr_dtor(&r);
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, toBufferWithInfo) {
    zend_string *format = nullptr;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_STR_OR_NULL(format)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY encodeTo(ZEND_THIS, format).moveTo(return_value);
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, metadata) {
    ZEND_PARSE_PARAMETERS_NONE();
    PF_TRY returnArray(return_value, php_pixelforge_metadata(self(ZEND_THIS)->box));
    PF_CATCH
}

PHP_METHOD(PixelForge_Image, stats) {
    ZEND_PARSE_PARAMETERS_NONE();
    PF_TRY returnArray(return_value, php_pixelforge_stats(self(ZEND_THIS)->box));
    PF_CATCH
}

// ================================================================ Gravity, Color, PixelForge
PHP_METHOD(PixelForge_Gravity, normalise) {
    zend_string *g;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_STR(g)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY std::string n = normaliseGravity(std::string(ZSTR_VAL(g), ZSTR_LEN(g)));
    RETURN_STRINGL(n.data(), n.size());
    PF_CATCH
}

PHP_METHOD(PixelForge_Color, parse) {
    zval *c;
    ZEND_PARSE_PARAMETERS_START(1, 1)
    Z_PARAM_ZVAL(c)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY Rgba v = parseColor(c);
    array_init_size(return_value, 4);
    for (double x : v) add_next_index_double(return_value, x);
    PF_CATCH
}

PHP_METHOD(PixelForge_PixelForge, concurrency) {
    zend_long n = 0;
    bool isNull = true;
    ZEND_PARSE_PARAMETERS_START(0, 1)
    Z_PARAM_OPTIONAL
    Z_PARAM_LONG_OR_NULL(n, isNull)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY if (!isNull) PF_STEP(php_pixelforge_concurrency(n));
    zend_long current = php_pixelforge_get_concurrency();
    chk();
    RETURN_LONG(current);
    PF_CATCH
}

PHP_METHOD(PixelForge_PixelForge, cache) {
    zend_long memoryMb = 50, files = 20, items = 100;
    ZEND_PARSE_PARAMETERS_START(0, 3)
    Z_PARAM_OPTIONAL
    Z_PARAM_LONG(memoryMb)
    Z_PARAM_LONG(files)
    Z_PARAM_LONG(items)
    ZEND_PARSE_PARAMETERS_END();
    PF_TRY PF_STEP(php_pixelforge_cache(memoryMb, files, items));
    PF_CATCH
}

PHP_METHOD(PixelForge_PixelForge, versions) {
    ZEND_PARSE_PARAMETERS_NONE();
    PF_TRY returnArray(return_value, php_pixelforge_versions());
    PF_CATCH
}

PHP_METHOD(PixelForge_PixelForge, format) {
    ZEND_PARSE_PARAMETERS_NONE();
    PF_TRY returnArray(return_value, php_pixelforge_formats());
    PF_CATCH
}

PHP_METHOD(PixelForge_PixelForge, memory) {
    ZEND_PARSE_PARAMETERS_NONE();
    PF_TRY returnArray(return_value, php_pixelforge_memory());
    PF_CATCH
}

// ================================================================ method tables
#define PF_ME(name, info) PHP_ME(PixelForge_Image, name, info, ZEND_ACC_PUBLIC)
#define PF_STATIC(name, info) PHP_ME(PixelForge_Image, name, info, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC)

static const zend_function_entry pf_image_methods[] = {
    PHP_ME(PixelForge_Image, __construct, arginfo_ctor, ZEND_ACC_PRIVATE)
    PF_STATIC(fromFile, arginfo_from_file)
    PF_STATIC(fromBuffer, arginfo_from_buffer)
    PF_STATIC(fromRaw, arginfo_from_raw)
    PF_STATIC(create, arginfo_options_req)
    PF_STATIC(text, arginfo_options_req)
    PF_STATIC(join, arginfo_join)
    PF_ME(clone, arginfo_none)
    PF_ME(handle, arginfo_handle)
    PF_ME(resize, arginfo_resize)
    PF_ME(extract, arginfo_extract)
    PF_ME(extend, arginfo_extend)
    PF_ME(trim, arginfo_options_opt)
    PF_ME(rotate, arginfo_rotate)
    PF_ME(autoOrient, arginfo_none)
    PF_ME(flip, arginfo_none)
    PF_ME(flop, arginfo_none)
    PF_ME(affine, arginfo_affine)
    PF_ME(sharpen, arginfo_options_opt)
    PF_ME(median, arginfo_median)
    PF_ME(blur, arginfo_blur)
    PF_ME(flatten, arginfo_options_opt)
    PF_ME(unflatten, arginfo_none)
    PF_ME(gamma, arginfo_gamma)
    PF_ME(negate, arginfo_options_opt)
    PF_ME(normalise, arginfo_options_opt)
    PF_ME(normalize, arginfo_options_opt)
    PF_ME(clahe, arginfo_options_req)
    PF_ME(threshold, arginfo_threshold)
    PF_ME(linear, arginfo_linear)
    PF_ME(modulate, arginfo_options_req)
    PF_ME(tint, arginfo_tint)
    PF_ME(greyscale, arginfo_grey)
    PF_ME(grayscale, arginfo_grey)
    PF_ME(toColourspace, arginfo_space)
    PF_ME(toColorspace, arginfo_space)
    PF_ME(removeAlpha, arginfo_none)
    PF_ME(ensureAlpha, arginfo_ensure_alpha)
    PF_ME(extractChannel, arginfo_extract_channel)
    PF_ME(joinChannel, arginfo_join_channel)
    PF_ME(bandbool, arginfo_bandbool)
    PF_ME(boolean, arginfo_boolean)
    PF_ME(dilate, arginfo_morph)
    PF_ME(erode, arginfo_morph)
    PF_ME(convolve, arginfo_convolve)
    PF_ME(recomb, arginfo_recomb)
    PF_ME(composite, arginfo_composite)
    PF_ME(jpeg, arginfo_format_opts)
    PF_ME(png, arginfo_format_opts)
    PF_ME(webp, arginfo_format_opts)
    PF_ME(avif, arginfo_format_opts)
    PF_ME(heif, arginfo_format_opts)
    PF_ME(gif, arginfo_format_opts)
    PF_ME(tiff, arginfo_format_opts)
    PF_ME(jxl, arginfo_format_opts)
    PF_ME(raw, arginfo_none)
    PF_ME(toFormat, arginfo_to_format)
    PF_ME(tile, arginfo_format_opts)
    PF_ME(timeout, arginfo_timeout)
    PF_ME(keepMetadata, arginfo_none)
    PF_ME(withMetadata, arginfo_none)
    PF_ME(keepExif, arginfo_none)
    PF_ME(keepIccProfile, arginfo_none)
    PF_ME(keepXmp, arginfo_none)
    PF_ME(withIccProfile, arginfo_icc)
    PF_ME(withExif, arginfo_exif)
    PF_ME(withExifMerge, arginfo_exif)
    PF_ME(toFile, arginfo_to_file)
    PF_ME(toBuffer, arginfo_to_buffer)
    PF_ME(toBufferWithInfo, arginfo_to_buffer_info)
    PF_ME(metadata, arginfo_array_none)
    PF_ME(stats, arginfo_array_none)
    PHP_FE_END
};

static const zend_function_entry pf_gravity_methods[] = {
    PHP_ME(PixelForge_Gravity, normalise, arginfo_gravity_normalise, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC)
    PHP_FE_END
};

static const zend_function_entry pf_color_methods[] = {
    PHP_ME(PixelForge_Color, parse, arginfo_color_parse, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC)
    PHP_FE_END
};

static const zend_function_entry pf_pixelforge_methods[] = {
    PHP_ME(PixelForge_PixelForge, concurrency, arginfo_concurrency, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC)
    PHP_ME(PixelForge_PixelForge, cache, arginfo_cache, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC)
    PHP_ME(PixelForge_PixelForge, versions, arginfo_array_none, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC)
    PHP_ME(PixelForge_PixelForge, format, arginfo_array_none, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC)
    PHP_ME(PixelForge_PixelForge, memory, arginfo_array_none, ZEND_ACC_PUBLIC | ZEND_ACC_STATIC)
    PHP_FE_END
};

// ================================================================ module
PHP_MINIT_FUNCTION(pixelforge) {
    zend_class_entry ce;

    INIT_NS_CLASS_ENTRY(ce, "PixelForge", "PixelForgeException", nullptr);
    pf_exception_ce = zend_register_internal_class_with_flags(&ce, spl_ce_RuntimeException, 0);

    INIT_NS_CLASS_ENTRY(ce, "PixelForge", "Image", pf_image_methods);
    pf_image_ce = zend_register_internal_class_with_flags(&ce, nullptr, ZEND_ACC_NOT_SERIALIZABLE);
    pf_image_ce->create_object = pf_image_create;
    memcpy(&pf_image_handlers, zend_get_std_object_handlers(), sizeof(zend_object_handlers));
    pf_image_handlers.offset = offsetof(pf_image, zobj);
    pf_image_handlers.free_obj = pf_image_free;
    pf_image_handlers.clone_obj = pf_image_clone;
    zend_declare_class_constant_long(pf_image_ce, ZEND_STRL("KEEP_NONE"), 0);
    zend_declare_class_constant_long(pf_image_ce, ZEND_STRL("KEEP_EXIF"), KEEP_EXIF);
    zend_declare_class_constant_long(pf_image_ce, ZEND_STRL("KEEP_XMP"), KEEP_XMP);
    zend_declare_class_constant_long(pf_image_ce, ZEND_STRL("KEEP_IPTC"), KEEP_IPTC);
    zend_declare_class_constant_long(pf_image_ce, ZEND_STRL("KEEP_ICC"), KEEP_ICC);
    zend_declare_class_constant_long(pf_image_ce, ZEND_STRL("KEEP_OTHER"), KEEP_OTHER);
    zend_declare_class_constant_long(pf_image_ce, ZEND_STRL("KEEP_ALL"), KEEP_ALL);

    INIT_NS_CLASS_ENTRY(ce, "PixelForge", "Gravity", pf_gravity_methods);
    pf_gravity_ce = zend_register_internal_class_with_flags(&ce, nullptr, ZEND_ACC_FINAL);

    INIT_NS_CLASS_ENTRY(ce, "PixelForge", "Color", pf_color_methods);
    pf_color_ce = zend_register_internal_class_with_flags(&ce, nullptr, ZEND_ACC_FINAL);

    INIT_NS_CLASS_ENTRY(ce, "PixelForge", "PixelForge", pf_pixelforge_methods);
    pf_pixelforge_ce = zend_register_internal_class_with_flags(&ce, nullptr, ZEND_ACC_FINAL);
    return SUCCESS;
}

PHP_RINIT_FUNCTION(pixelforge) {
#if defined(ZTS) && defined(COMPILE_DL_PIXELFORGE)
    ZEND_TSRMLS_CACHE_UPDATE();
#endif
    return SUCCESS;
}

PHP_MINFO_FUNCTION(pixelforge) {
    php_info_print_table_start();
    php_info_print_table_header(2, "pixelforge support", "enabled");
    php_info_print_table_row(2, "Version", PHP_PIXELFORGE_VERSION);
#ifdef ZTS
    php_info_print_table_row(2, "Thread safety", "ZTS");
#else
    php_info_print_table_row(2, "Thread safety", "NTS");
#endif
    php_info_print_table_end();
}

zend_module_entry pixelforge_module_entry = {
    STANDARD_MODULE_HEADER,
    "pixelforge",
    nullptr,
    PHP_MINIT(pixelforge),
    nullptr,
    PHP_RINIT(pixelforge),
    nullptr,
    PHP_MINFO(pixelforge),
    PHP_PIXELFORGE_VERSION,
    STANDARD_MODULE_PROPERTIES,
};

#ifdef COMPILE_DL_PIXELFORGE
extern "C" {
ZEND_GET_MODULE(pixelforge)
}
#endif
