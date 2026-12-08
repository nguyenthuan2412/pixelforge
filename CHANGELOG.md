# Changelog

## 1.0.0 — 2026-12-08

First stable release. The PHP API is the same as 0.1.3 and is now covered by semantic versioning.

- **Rewritten on the plain Zend API.** The PHP classes used to be PHP code compiled to C++ by TypePHP, with its
  ~40,000-line PHPX runtime vendored in `deps/`. They are now ~1,100 lines of C++ in `src/php_pixelforge.cc`; the
  libvips core is unchanged. A script (`tests/api-surface.php`) compared the two builds over ~150 calls: reflection,
  output bytes, info arrays and exception messages are identical, except for the fixes below.
- **Fewer build dependencies:** no more `libgmp` / `libmpfr`, no 64-bit / `__int128` requirement, no code generation.
  Installing needs only libvips. The PECL package went from ~150 files to 22.
- **PHP 8.1 to 8.6** (was 8.4 and 8.5). Ubuntu 24.04's own PHP 8.3 and libvips 8.15 work without a PPA.
- **Thread-safe PHP (ZTS)** support, e.g. the official `php:8.6` and `php:*-zts` Docker images, FrankenPHP and ext-parallel.
  0.1.3 did not load on ZTS (`undefined symbol: _tsrm_ls_cache`), and a ZTS build of the PHPX runtime corrupted the
  heap as soon as a second PHP thread started. libvips initialisation runs once per process and internal caches are
  locked. On ZTS the libvips thread count is fixed (`PixelForge::concurrency()` / `PIXELFORGE_CONCURRENCY`) instead of
  chosen per image, because it is shared by every PHP thread. CI runs 16 PHP threads at once and checks every result
  against a single thread.
- Parameters follow PHP's normal type rules: `resize('200')` works without `strict_types` (it threw a `TypeError`), and
  a non-array where an array is declared (`Image::create('x')`, `['create' => 'x']`) throws the usual `TypeError`.
- `clone $image` makes an independent pipeline, like `$image->clone()` (it used to share the pipeline).
- `Image::create()` with `noise` but no `type` throws instead of silently creating a plain canvas.
- macOS: Homebrew's `pie` runs on its own PHP (`php@8.5`) while `brew install php` is now 8.6, so PIE installed
  pixelforge into the wrong PHP. The README passes `--with-php-config` for the PHP you actually use.
- README rewritten: shorter install steps (PIE installs straight from Packagist, no `pie repository:add`),
  production tuning, FAQ, and troubleshooting for PIE's `Token (hidden):` prompt and "installed but not present".
- New test: lower `quality` gives smaller JPEG/WebP/AVIF/HEIF output, so a quality option that is ignored fails the
  build.
- CI: PHP 8.1 to 8.6 on Linux (system libvips and sharp's libvips), PHP 8.6 on macOS, ZTS on PHP 8.1 and 8.6.

## 0.1.3 — 2026-11-20

Everything from the 0.1.2 review list, plus what the new checks found:

- **No silent defaults:** unknown `position`/`gravity`, `kernel`, `failOn`, `extendWith`, blur `precision`,
  `chromaSubsampling`, TIFF `compression`/`predictor`, HEIF `compression`, raw `depth` and noise `type` now throw
  instead of quietly falling back.
- **Unambiguous inputs** for `composite`/`join`/`joinChannel`/`boolean`: encoded image bytes are never used as a file
  name, and `['file' => …]` / `['buffer' => …]` say explicitly what a value is. Unknown input shapes throw.
- `limitInputPixels` also applies to `create`, `text`, `fromRaw` and `join`.
- Smart crop (`entropy` / `attention`) on animated images: the first frame picks the window, which is then applied to
  every frame. Previously this fell back to centre silently.
- `join()` followed by an operation that needs random access (smart crop, `rotate(90)`, `flip`, `trim`) no longer
  fails with "out of order read". Found with valgrind.
- `PixelForge::format()` probes HEIF/AVIF encoders, so it reports `avif` as unavailable when libheif has no AV1 encoder
  (e.g. Alpine).
- Builds on Alpine (musl). `configure` checks for a 64-bit platform with `__int128`.
- New tests: corrupted/truncated input fuzz, strict options, inputs and limits, animated smart crop.
- New CI: Alpine, valgrind memcheck (pixelforge code is clean; third-party libheif reports on corrupt AVIF are
  suppressed), README snippet for Alpine.

## 0.1.2 — 2026-11-20

- `timeout()` now works below one second (libvips progress only counts whole seconds; a monotonic clock is used instead).
- macOS: errors raised inside libvips are caught reliably. The extension is built with hidden visibility, so libc++ saw
  `vips::VError` as a different type and `catch` blocks (timeout translation, ICC fallback) could miss.
- CI runs the README install steps verbatim on Debian, Ubuntu (PPA), macOS (Homebrew), the Dockerfile snippet and the
  Docker quick try. README troubleshooting covers PIE's GitHub rate limit.

## 0.1.1 — 2026-11-20

Fixes found by a stricter test suite (warnings are now failures, plus a sweep of every public method and invalid input):

- **Crash fix:** an invalid `toColourspace()`, `bandbool()`, `linear()`, `convolve()` or `recomb()` argument aborted the
  PHP process instead of throwing `PixelForgeException`.
- Colours: CSS names (`red`, `navy`, `orange`, …) are supported. Invalid colours throw `InvalidArgumentException`
  instead of silently producing a wrong colour.
- TIFF: `predictor` is only applied to deflate/lzw/zstd, the compressions libtiff accepts it for.
- Builds against libvips 8.15/8.16 (the `mks2013`/`mks2021` kernels need 8.17+ and fall back to lanczos3).
- README rewritten around copy-paste install steps and recipes.

## 0.1.0 — 2026-11-20

First release.

- libvips 8.15+ engine with sharp-style shrink-on-load, per-pipeline thread selection and `malloc_trim` after each output.
- Inputs: file, buffer, raw pixels, blank/noise canvas, text (Pango), join (grid or animation), animated GIF/WebP pages.
- Operations: resize (5 fits, gravity, entropy/attention, 8 kernels), extract, extend, trim, rotate, flip/flop, affine,
  sharpen, blur, median, gamma, negate, normalise, CLAHE, threshold, linear, modulate, tint, greyscale, convolve,
  recomb, dilate/erode, boolean/bandbool, join/extract channels, composite (blend modes, tiling).
- Outputs: JPEG (mozjpeg options), PNG (palette), WebP, AVIF/HEIF, GIF, TIFF, JPEG XL (when available), raw,
  Deep Zoom/Zoomify/Google/IIIF tiles; ICC profile / EXIF writing; timeout.
- Installable with `phpize`, PECL (`package.xml`) and PIE (`composer.json`, type `php-ext`).
