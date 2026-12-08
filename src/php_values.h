/**
 * Small RAII wrappers over Zend values for the libvips core (pixelforge.cc).
 *
 * They only ever run on the PHP thread that owns the request: libvips worker threads read the bytes of a String
 * (the zero-copy input buffer) but never create, copy or release one. No global state, so they are the same under
 * NTS and ZTS.
 */
#ifndef PIXELFORGE_PHP_VALUES_H
#define PIXELFORGE_PHP_VALUES_H

extern "C" {
#include "php.h"
}

// ZTS: every translation unit reads the thread's executor globals through this per-thread cache
// (defined in php_pixelforge.cc, refreshed in RINIT for each PHP thread).
#if defined(ZTS) && defined(COMPILE_DL_PIXELFORGE)
extern "C" {
ZEND_TSRMLS_CACHE_EXTERN()
}
#endif

#include <cstring>
#include <string>
#include <utility>

namespace pixelforge {

using Int = zend_long;
using Float = double;
using Bool = bool;

/** Reference-counted zend_string. Copying shares the string (no byte copy). */
class String {
  public:
    String() = default;
    String(const char *p, size_t n) : s_(zend_string_init(p, n, 0)) {}
    String(const char *p) : String(p, std::strlen(p)) {}
    String(const std::string &v) : String(v.data(), v.size()) {}
    /** Shares an existing PHP string (adds a reference). */
    explicit String(zend_string *s) : s_(s ? zend_string_copy(s) : nullptr) {}
    String(const String &o) : s_(o.s_ ? zend_string_copy(o.s_) : nullptr) {}
    String(String &&o) noexcept : s_(o.s_) { o.s_ = nullptr; }
    String &operator=(String o) noexcept {
        std::swap(s_, o.s_);
        return *this;
    }
    ~String() {
        if (s_) zend_string_release(s_);
    }

    const char *data() const { return s_ ? ZSTR_VAL(s_) : ""; }
    size_t length() const { return s_ ? ZSTR_LEN(s_) : 0; }
    /** New reference for a zval (the String keeps its own). */
    zend_string *share() const { return s_ ? zend_string_copy(s_) : ZSTR_EMPTY_ALLOC(); }

  private:
    zend_string *s_ = nullptr;
};

/** Scalar zval (int, float, bool). */
class Variant {
  public:
    Variant(zend_long v) { ZVAL_LONG(&z_, v); }
    Variant(double v) { ZVAL_DOUBLE(&z_, v); }
    Variant(bool v) { ZVAL_BOOL(&z_, v); }
    const zval *zv() const { return &z_; }

  private:
    zval z_;
};

/** PHP array being built. Copies share the HashTable; writes separate it first (copy on write, like PHP). */
class Array {
  public:
    Array() { array_init(&z_); }
    Array(const Array &o) { ZVAL_COPY(&z_, &o.z_); }
    Array(Array &&o) noexcept {
        ZVAL_COPY_VALUE(&z_, &o.z_);
        ZVAL_UNDEF(&o.z_);
    }
    Array &operator=(const Array &) = delete;
    ~Array() { zval_ptr_dtor(&z_); }

    void set(const char *key, const String &v) {
        zval t;
        ZVAL_STR(&t, v.share());
        put(key, &t);
    }
    void set(const char *key, const Variant &v) {
        zval t;
        ZVAL_COPY_VALUE(&t, v.zv());
        put(key, &t);
    }
    void set(const char *key, const Array &v) {
        zval t;
        ZVAL_COPY(&t, &v.z_);
        put(key, &t);
    }
    void append(const Variant &v) {
        zval t;
        ZVAL_COPY_VALUE(&t, v.zv());
        SEPARATE_ARRAY(&z_);
        zend_hash_next_index_insert(Z_ARRVAL(z_), &t);
    }
    void append(const Array &v) {
        zval t;
        ZVAL_COPY(&t, &v.z_);
        SEPARATE_ARRAY(&z_);
        zend_hash_next_index_insert(Z_ARRVAL(z_), &t);
    }
    /** Hand the array to PHP (e.g. return_value); this object becomes empty. */
    void moveTo(zval *dst) {
        ZVAL_COPY_VALUE(dst, &z_);
        ZVAL_UNDEF(&z_);
    }

  private:
    void put(const char *key, zval *v) {
        SEPARATE_ARRAY(&z_);
        zend_symtable_str_update(Z_ARRVAL(z_), key, std::strlen(key), v);
    }
    zval z_;
};

}  // namespace pixelforge

#endif
