# pixelforge

[![CI](https://github.com/nguyenthuan2412/pixelforge/actions/workflows/ci.yml/badge.svg)](https://github.com/nguyenthuan2412/pixelforge/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/nguyenthuan2412/pixelforge)](https://github.com/nguyenthuan2412/pixelforge/releases)
![PHP](https://img.shields.io/badge/PHP-8.1%20to%208.6-777bb4)
[![License](https://img.shields.io/badge/license-Apache--2.0-blue)](LICENSE)

**Fast, low-memory image processing for PHP.** Resize, crop, convert and watermark images with a chainable API
modelled on Node.js [sharp](https://sharp.pixelplumbing.com/), powered by [libvips](https://www.libvips.org/).

```php
use PixelForge\Image;

Image::fromFile('photo.jpg')->resize(800)->webp(['quality' => 80])->toFile('photo.webp');
```

- ⚡ **As fast as sharp**, about **3× faster than GD** and **20× faster than Imagick**, using 2–4× less memory ([benchmarks](#performance))
- 🖼️ Reads and writes JPEG, PNG, WebP, AVIF, HEIF, GIF and TIFF, including animated GIF/WebP. Also reads SVG
- 🧵 Works on PHP 8.1 to 8.6, both standard (NTS) and thread-safe (ZTS) builds such as FrankenPHP
- 📦 Installs with **PIE** or **Docker** on Linux and macOS

**Contents:** [Install](#install) · [Quick start](#quick-start) · [Recipes](#recipes) · [Options](#options) ·
[API](#api-reference) · [Performance](#performance) · [FAQ](#faq) · [Troubleshooting](#troubleshooting)

---

## Install

**Requirements:** PHP 8.1 to 8.6 and libvips 8.15 or newer, on Linux or macOS.

| I want to… | Use |
|---|---|
| Try it without installing anything | [Docker: try it in 1 minute](#docker-try-it-in-1-minute) |
| Install on a server or a laptop | [Ubuntu / Debian](#ubuntu--debian) or [macOS](#macos-homebrew) |
| Add it to my app's Docker image | [In your own Dockerfile](#in-your-own-dockerfile) |

### Docker: try it in 1 minute

```bash
git clone https://github.com/nguyenthuan2412/pixelforge && cd pixelforge
docker build -t pixelforge .
docker run --rm -v "$PWD":/work -w /work pixelforge php -r '
  PixelForge\Image::fromFile("/app/fixtures/large.jpg")->resize(400)->toFile("thumb.jpg");
  echo "done\n";'
```

This creates `thumb.jpg` in the current folder.

### Ubuntu / Debian

Works out of the box on **Ubuntu 24.04+** and **Debian 13+**.

```bash
# 1. PHP headers and libvips
sudo apt update && sudo apt install php-dev libvips-dev pkg-config git unzip

# 2. PIE, the official PHP extension installer
curl -fsSL -o pie.phar https://github.com/php/pie/releases/latest/download/pie.phar
sudo install pie.phar /usr/local/bin/pie

# 3. pixelforge: PIE downloads it from Packagist, compiles it and enables it in php.ini
pie install nguyenthuan2412/pixelforge
```

- **Ubuntu 22.04, Debian 12 or older:** their libvips is older than 8.15. Use
  [the faster libvips build](#optional-the-faster-libvips-build) instead of `libvips-dev`, or Docker.
- **PHP you compiled yourself or that came with the machine** (GitHub Codespaces, phpenv, asdf): leave out `php-dev`
  in step 1. If `pie` picks the wrong PHP, see [Troubleshooting](#troubleshooting).

### macOS (Homebrew)

```bash
brew install php vips pkg-config pie
pie install nguyenthuan2412/pixelforge --with-php-config="$(brew --prefix php)/bin/php-config"
```

`--with-php-config` makes sure pixelforge is installed into Homebrew's `php`, not into the PHP that `pie` itself runs on.

### In your own Dockerfile

```dockerfile
FROM php:8.5-fpm
ARG PIXELFORGE_VERSION=1.0.0
RUN apt-get update && apt-get install -y --no-install-recommends libvips-dev pkg-config \
 && curl -fsSLO https://github.com/nguyenthuan2412/pixelforge/releases/download/v${PIXELFORGE_VERSION}/pixelforge-${PIXELFORGE_VERSION}.tgz \
 && printf "\n" | pecl install pixelforge-${PIXELFORGE_VERSION}.tgz \
 && docker-php-ext-enable pixelforge \
 && rm pixelforge-${PIXELFORGE_VERSION}.tgz && rm -rf /var/lib/apt/lists/*
```

The same works with `php:*-cli`, `php:*-zts` and FrankenPHP images.

### In your own Dockerfile (Alpine)

```dockerfile
FROM php:8.5-cli-alpine
ARG PIXELFORGE_VERSION=1.0.0
RUN apk add --no-cache --virtual .build vips-dev build-base autoconf pkgconf linux-headers curl \
 && curl -fsSLO https://github.com/nguyenthuan2412/pixelforge/releases/download/v${PIXELFORGE_VERSION}/pixelforge-${PIXELFORGE_VERSION}.tgz \
 && printf "\n" | pecl install pixelforge-${PIXELFORGE_VERSION}.tgz \
 && docker-php-ext-enable pixelforge \
 && runDeps="$(scanelf --needed --nobanner --format '%n#p' --recursive /usr/local/lib/php/extensions \
      | tr ',' '\n' | sort -u | awk 'system("[ -e /usr/local/lib/" $1 " ]") == 0 { next } { print "so:" $1 }')" \
 && apk add --no-cache --virtual .pixelforge-rundeps $runDeps \
 && rm pixelforge-${PIXELFORGE_VERSION}.tgz && apk del .build
```

Alpine's libheif can't encode AV1, so `avif()` isn't available there.

### Check it works

```bash
php --ri pixelforge
php -r 'print_r(PixelForge\PixelForge::versions());'
```

`PixelForge\PixelForge::format()` lists the formats your machine can read and write.

### Optional: the faster libvips build

Your distro's libvips works fine. For the best speed (the numbers in [Performance](#performance)), install the libvips
build that sharp ships. It is compiled with mozjpeg, zlib-ng and SIMD:

```bash
git clone https://github.com/nguyenthuan2412/pixelforge && cd pixelforge
sudo scripts/install-libvips.sh /opt/sharp-libvips          # Linux x64/arm64 (glibc or musl), macOS
pie install nguyenthuan2412/pixelforge --with-pixelforge-vips=/opt/sharp-libvips
```

---

## Quick start

```php
use PixelForge\Image;

Image::fromFile('photo.jpg')          // 1. open: or Image::fromBuffer($bytes)
    ->rotate()                        // 2. operations: fix orientation from EXIF…
    ->resize(300, 300)                //    …then crop to fill 300×300
    ->jpeg(['quality' => 85])         // 3. format: optional, otherwise taken from the file name
    ->toFile('thumb.jpg');            // 4. run: or ->toBuffer() to get the bytes
```

Nothing is decoded until `toFile()` or `toBuffer()`. When you shrink a JPEG or WebP, it is decoded at a smaller size
from the start, so even very large photos are fast and use little memory.

## Recipes

**Convert format**

```php
Image::fromFile('photo.jpg')->webp(['quality' => 80])->toFile('photo.webp');
Image::fromFile('photo.jpg')->avif()->toFile('photo.avif');
Image::fromFile('photo.png')->toFile('photo.jpg');           // format from the file extension
```

**Make responsive sizes from an upload**

```php
$bytes = file_get_contents($_FILES['image']['tmp_name']);
foreach ([480, 960, 1920] as $w) {
    Image::fromBuffer($bytes)
        ->rotate()
        ->resize($w, null, ['withoutEnlargement' => true])   // keep aspect ratio, never upscale
        ->webp(['quality' => 78])
        ->toFile("uploads/photo-$w.webp");
}
```

**Serve an image over HTTP**

```php
$jpeg = Image::fromFile('photo.jpg')->resize(800)->jpeg(['quality' => 82, 'progressive' => true])->toBuffer();
header('Content-Type: image/jpeg');
echo $jpeg;
```

**Fit inside a box, or crop to the interesting part**

```php
Image::fromFile('photo.jpg')->resize(400, 400, ['fit' => 'contain', 'background' => 'white'])->toFile('boxed.png');
Image::fromFile('photo.jpg')->resize(400, 400, ['position' => 'attention'])->toFile('smart-crop.jpg');
```

**Add a watermark**

```php
Image::fromFile('photo.jpg')->resize(1200)
    ->composite([['input' => 'logo.png', 'gravity' => 'southeast']])
    ->toFile('watermarked.jpg');
```

**Read size and format** (reads only the file header, so it is instant)

```php
$m = Image::fromFile('photo.jpg')->metadata();
echo "{$m['width']}x{$m['height']} {$m['format']}";   // 6000x4000 jpeg
```

**Animated GIF → animated WebP**

```php
Image::fromFile('anim.gif', ['animated' => true])->resize(200)->webp()->toFile('anim.webp');
```

**Text and blank canvases**

```php
Image::text(['text' => '<b>Hello</b> world', 'dpi' => 200, 'rgba' => true])->toFile('text.png');
Image::create(['width' => 300, 'height' => 200, 'channels' => 3, 'background' => 'navy'])->toFile('blank.png');
```

**Handle errors**

```php
use PixelForge\PixelForgeException;

try {
    Image::fromFile('missing.jpg')->toBuffer();
} catch (PixelForgeException $e) {
    echo $e->getMessage();   // Input file is missing: missing.jpg
}
```

A bad argument, such as an unknown colour, fit, position or format, throws straight away. pixelforge never quietly
swaps an invalid value for a default.

**Images you can pass to `composite()`, `join()`, `joinChannel()` and `boolean()`**

```php
Image::fromFile('logo.png')                    // an Image
'logo.png'                                     // a file path
file_get_contents('logo.png')                  // the bytes of an encoded image
['file' => $path]  /  ['buffer' => $bytes]     // say explicitly which one it is
['create' => ['width' => 10, 'height' => 10, 'channels' => 4, 'background' => 'red']]
['text' => ['text' => 'Hello', 'rgba' => true]]
```

Image bytes are never mistaken for a file name. If the value comes from a user, still prefer `['file' => …]` or
`['buffer' => …]`, so there is only one way to read it.

## Options

### `resize(width, height, options)`

Pass `null` as width or height to keep the aspect ratio.

| `fit` | Result |
|---|---|
| `cover` *(default)* | Fill the box and crop what sticks out |
| `contain` | Fit inside the box and pad with `background` |
| `fill` | Stretch to exactly width × height |
| `inside` | Fit inside the box without padding (can come out smaller) |
| `outside` | Cover the box without cropping (can come out larger) |

| Option | Values |
|---|---|
| `position` / `gravity` | `centre`, `north`, `northeast`, … `northwest`, `top`, `right bottom`, …, or `entropy` / `attention` for a smart crop |
| `background` | `'white'`, `'#ff0000'`, `'#ff000080'`, `[255, 0, 0, 0.5]`, `'transparent'` |
| `withoutEnlargement` / `withoutReduction` | `true` to never upscale / never downscale |
| `kernel` | `lanczos3` *(default)*, `lanczos2`, `nearest`, `linear`, `cubic`, `mitchell`, `mks2013`, `mks2021` |

### Output formats

| Method | Common options (default) |
|---|---|
| `jpeg()` | `quality` (80), `progressive`, `chromaSubsampling` (`'4:4:4'`), `mozjpeg` |
| `png()` | `compressionLevel` (6), `palette`, `colours`, `quality`, `progressive` |
| `webp()` | `quality` (80), `lossless`, `nearLossless`, `alphaQuality`, `effort` (4) |
| `avif()` / `heif()` | `quality` (50), `lossless`, `effort` (4), `chromaSubsampling` |
| `gif()` | `colours` (256), `effort`, `dither`, `loop`, `delay` |
| `tiff()` | `quality`, `compression` (`jpeg`, `deflate`, `lzw`, `webp`, …), `tile`, `pyramid` |
| `jxl()` | `quality`, `lossless`, `effort` (only if your libvips has JPEG XL) |
| `raw()` | uncompressed pixels |

Like sharp, pixelforge **removes metadata (EXIF, ICC, XMP) by default**. Keep it with `keepMetadata()`, or write your own
with `withExif([...])` and `withIccProfile('p3')`.

## API reference

Everything lives in the `PixelForge` namespace. Method names and options follow
[sharp's documentation](https://sharp.pixelplumbing.com/api-constructor), so most sharp examples translate line by line:
JS `{ fit: 'contain' }` becomes PHP `['fit' => 'contain']`.

| Area | Methods |
|---|---|
| **Open** | `Image::fromFile($path, $o)`, `Image::fromBuffer($bytes, $o)`, `Image::fromRaw($pixels, [width, height, channels])`, `Image::create([...])`, `Image::text([...])`, `Image::join([...], [animated, across])` |
| **Open options** | `animated`, `page`, `pages`, `autoOrient`, `failOn`, `limitInputPixels` (default 268 MP, `false` for no limit), `density` (SVG/PDF DPI), `ignoreIcc` |
| **Resize & crop** | `resize`, `extract(['left','top','width','height'])`, `extend(int\|[top, bottom, left, right, background, extendWith])`, `trim()` |
| **Rotate & flip** | `rotate(?angle)` *(no angle = auto-orient from EXIF)*, `autoOrient`, `flip`, `flop`, `affine` |
| **Adjust** | `sharpen`, `blur`, `median`, `gamma`, `negate`, `normalise`, `clahe`, `threshold`, `linear`, `modulate(['brightness','saturation','hue'])`, `tint`, `greyscale` |
| **Advanced** | `convolve`, `recomb`, `dilate`, `erode`, `boolean`, `bandbool`, `flatten`, `unflatten` |
| **Colour & channels** | `toColourspace`, `removeAlpha`, `ensureAlpha`, `extractChannel`, `joinChannel`, `withIccProfile` |
| **Combine** | `composite([[input, gravity \| left+top, blend, tile]])` |
| **Output** | `jpeg`, `png`, `webp`, `avif`, `heif`, `gif`, `tiff`, `jxl`, `raw`, `toFormat`, `tile` (Deep Zoom, Google Maps, IIIF) |
| **Metadata** | `keepMetadata`, `keepExif`, `keepIccProfile`, `withExif`, `withExifMerge` |
| **Run** | `toFile($path)`, `toBuffer(?$format)`, `toBufferWithInfo()`, `metadata()`, `stats()`, `clone()`, `timeout(['seconds' => n])` |
| **Global** | `PixelForge::versions()`, `PixelForge::format()`, `PixelForge::concurrency(?n)`, `PixelForge::cache()`, `PixelForge::memory()` |

Every method with its parameters and docblocks: [src/pixelforge.stub.php](src/pixelforge.stub.php) (also handy for IDE
autocompletion).

## Performance

Against Node.js sharp 0.35.5 on the same libvips build (24 MP JPEG, 4 CPUs, median of 7 rounds):

| Task | sharp | pixelforge | Peak memory: sharp → pixelforge |
|---|---|---|---|
| JPEG → 800px JPEG | 43.6 ms | **43.3 ms** | 130 → **51 MB** |
| JPEG → 800px AVIF | 75.3 ms | **73.3 ms** | 137 → **73 MB** |
| Resize + watermark | 62.3 ms | **54.7 ms** | 148 → **55 MB** |
| Re-encode full 24 MP | 149.1 ms | **136.7 ms** | 454 → **226 MB** |

Against PHP's built-in options (24 MP JPEG → 800px JPEG, 4 CPUs):

| | Time | Peak memory |
|---|---|---|
| **pixelforge** | **40–68 ms** | **58 MB** |
| GD | 130–224 ms (about 3× slower) | 137 MB |
| Imagick | 835–1231 ms (about 20× slower) | 205 MB |

Run them yourself: `./compare/run.sh` (against sharp) and `compare/bench.Dockerfile` (against GD and Imagick).

### Tuning for production

- **PHP-FPM:** the workers already run side by side, so set `PIXELFORGE_CONCURRENCY=1` to give each image one thread.
- **Thread-safe PHP** (FrankenPHP, ext-parallel, `php:*-zts` images): the libvips thread count is shared by the whole
  process. Set `PIXELFORGE_CONCURRENCY` to about *CPU cores ÷ PHP threads busy with images*.
- **Memory:** pixelforge gives freed memory back to the operating system after every image. `PIXELFORGE_TRIM=0` turns
  this off. `PixelForge::cache()` controls libvips' operation cache.

## FAQ

**How is this different from GD or Imagick?** It is much faster and uses less memory (see above), because libvips
processes the image in small pieces across several threads instead of loading the whole picture at once.

**How is this different from [php-vips](https://github.com/libvips/php-vips)?** Both use libvips. php-vips exposes the
full libvips API through PHP's FFI extension. pixelforge is a regular compiled extension, so FFI isn't needed, and it
gives you sharp's higher-level API with sharp's tuned defaults, such as shrink-on-load and automatic thread selection.

**I know sharp. What's different?** The API is the same with PHP arrays instead of JS objects, and methods return
results directly instead of Promises. Node-style streams aren't supported: use `fromBuffer(stream_get_contents($fp))`.

## Troubleshooting

| Problem | Fix |
|---|---|
| `E: Unable to locate package libvips-dev` | The apt package list is empty or outdated: run `sudo apt update` first |
| `libvips (vips-cpp >= 8.15) not found` | Install `libvips-dev` (Debian/Ubuntu) or `vips` (Homebrew), or use [the faster libvips build](#optional-the-faster-libvips-build) |
| `pixelforge requires PHP 8.1 to 8.6` | Install the dev headers of a supported PHP (`php-dev` or `php8.x-dev`). Check with `php-config --version` |
| PIE stops at `Token (hidden):`, or fails with `Could not read from remote repository` | GitHub limits anonymous downloads. Press Ctrl+C, run `export GITHUB_TOKEN=<a GitHub token, no scopes needed>` (in Codespaces: `export GITHUB_TOKEN=$(gh auth token)`) and try again |
| PIE succeeds but `php --ri pixelforge` says "not present" | PIE built it for a different PHP than your `php`. Add `--with-php-config="$(dirname "$(realpath "$(which php)")")/php-config"` to `pie install` |
| `Class "PixelForge\Image" not found` | The extension isn't loaded: run `php --ri pixelforge` and check for an `extension=pixelforge` line in `php.ini` |
| `Output format not available: jxl` or `heifsave: Unsupported compression` | Your libvips or libheif was built without that codec. `PixelForge::format()` shows what's available. See [Limitations](#limitations) |
| `Fontconfig error` from `Image::text()` | Install fonts: `sudo apt install fontconfig-config fonts-dejavu-core` |

## Limitations

The available formats depend on how libvips was built. With sharp's libvips build you get exactly what Node's sharp has:

| Feature | sharp (Node) | pixelforge + sharp's libvips | pixelforge + Debian libvips |
|---|---|---|---|
| TIFF with zstd | ❌ | ❌ | ✅ |
| JPEG XL | ❌ | ❌ | ✅ |
| HEIF with HEVC | ❌ | ❌ | ✅ (with the x265 plugin) |
| JPEG 2000, PDF input | ❌ | ❌ | needs a libvips built with OpenJPEG / poppler |

Not available yet: streams, `pipelineColourspace` and gain maps. `stats()` describes the processed image, while sharp's
describes the input.

## Development

```
src/        php_pixelforge.cc   PHP classes (Zend API)
            pixelforge.cc       image processing (libvips)
            pixelforge.stub.php the public API with docblocks
tests/      *.phpt (make test), run.php (full suite), zts-threads.php (many threads at once, needs ZTS + ext-parallel)
compare/    benchmarks against sharp (run.sh), GD and Imagick (bench.Dockerfile)
```

```bash
phpize && ./configure && make && make test TESTS=tests/                              # build and quick tests
docker build -t pixelforge . && docker run --rm pixelforge php /app/tests/run.php   # full suite
```

To release: set `PHP_PIXELFORGE_VERSION` in `src/php_pixelforge.h`, then push a matching `vX.Y.Z` tag. CI builds the
PECL package and publishes the GitHub release.

## License

Apache-2.0. See [LICENSE](LICENSE) and [NOTICE](NOTICE).
