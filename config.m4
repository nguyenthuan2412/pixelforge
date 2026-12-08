dnl config.m4 for pixelforge — buildable with phpize (PECL / PIE).
dnl Sources: src/php_pixelforge.cc (PHP classes, Zend API) and src/pixelforge.cc (libvips core). C++17.

PHP_ARG_ENABLE([pixelforge],
  [whether to enable pixelforge],
  [AS_HELP_STRING([--disable-pixelforge], [Disable pixelforge image processing])],
  [yes])

PHP_ARG_WITH([pixelforge-vips],
  [for libvips],
  [AS_HELP_STRING([[--with-pixelforge-vips[=DIR]]],
    [Prefix of the libvips (vips-cpp) installation, e.g. the sharp-libvips bundle. Default: pkg-config])],
  [no],
  [no])

if test "$PHP_PIXELFORGE" != "no"; then
  PHP_REQUIRE_CXX()
  PHP_CXX_COMPILE_STDCXX([17], [mandatory], [PIXELFORGE_STDCXX])

  dnl ---------------------------------------------------------------- PHP version
  AC_MSG_CHECKING([for PHP 8.1 to 8.6])
  pf_php_version=`$PHP_CONFIG --vernum`
  if test "$pf_php_version" -lt 80100 || test "$pf_php_version" -ge 80700; then
    AC_MSG_RESULT([no ($pf_php_version)])
    AC_MSG_ERROR([pixelforge requires PHP 8.1 to 8.6])
  fi
  AC_MSG_RESULT([yes ($pf_php_version)])

  dnl ---------------------------------------------------------------- libvips
  if test "$PHP_PIXELFORGE_VIPS" != "no" && test "$PHP_PIXELFORGE_VIPS" != "yes"; then
    export PKG_CONFIG_PATH="$PHP_PIXELFORGE_VIPS/lib/pkgconfig:$PHP_PIXELFORGE_VIPS/lib64/pkgconfig:$PKG_CONFIG_PATH"
  fi
  dnl Homebrew: vips.pc requires keg-only packages (libarchive, expat, libffi, zlib) that pkg-config can't see
  if test "`uname -s`" = "Darwin" && command -v brew >/dev/null 2>&1; then
    pf_brew=`brew --prefix`
    for keg in libarchive expat libffi zlib; do
      if test -d "$pf_brew/opt/$keg/lib/pkgconfig"; then
        export PKG_CONFIG_PATH="$PKG_CONFIG_PATH:$pf_brew/opt/$keg/lib/pkgconfig"
      fi
    done
  fi
  PKG_CHECK_MODULES([VIPS], [vips-cpp >= 8.15],, [
    AC_MSG_ERROR([libvips (vips-cpp >= 8.15) not found. Install libvips-dev / vips, or use --with-pixelforge-vips=DIR])
  ])
  PHP_EVAL_INCLINE([$VIPS_CFLAGS])
  PHP_EVAL_LIBLINE([$VIPS_LIBS], [PIXELFORGE_SHARED_LIBADD])

  dnl ---------------------------------------------------------------- sources
  dnl Hidden visibility keeps the .so's exports to get_module; ZEND_ENABLE_STATIC_TSRMLS_CACHE is the standard
  dnl per-thread executor-globals cache under ZTS (defined in php_pixelforge.cc, refreshed in RINIT).
  pf_cxxflags="$PIXELFORGE_STDCXX -fvisibility=hidden -fvisibility-inlines-hidden -DZEND_ENABLE_STATIC_TSRMLS_CACHE=1 -Wno-unused-parameter"
  PHP_NEW_EXTENSION([pixelforge], [src/php_pixelforge.cc src/pixelforge.cc], [$ext_shared],, [$pf_cxxflags], [cxx])
  PHP_ADD_BUILD_DIR([$ext_builddir/src], [1])
  PHP_SUBST([PIXELFORGE_SHARED_LIBADD])
fi
