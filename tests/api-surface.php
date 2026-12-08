<?php
/**
 * Prints the public API (reflection) and the observable behaviour of a battery of calls: output hashes, info arrays,
 * exception classes and messages, warnings. Two builds that print the same text behave the same.
 *   php tests/api-surface.php > before.txt   (old build)   ...   diff before.txt after.txt
 */
use PixelForge\Image;

set_error_handler(function (int $no, string $msg) {
    echo "    [warning] $msg\n";
    return true;
});

// ------------------------------------------------------------------ reflection
foreach (['PixelForge\\PixelForgeException', 'PixelForge\\Image', 'PixelForge\\Gravity', 'PixelForge\\Color', 'PixelForge\\PixelForge'] as $cls) {
    $rc = new ReflectionClass($cls);
    echo ($rc->isFinal() ? 'final ' : ''), 'class ', $cls, $rc->getParentClass() ? ' extends ' . $rc->getParentClass()->getName() : '', "\n";
    foreach ($rc->getReflectionConstants() as $c) {
        if ($c->getDeclaringClass()->getName() !== $cls || !$c->isPublic()) continue;
        echo '  const ', $c->getName(), ' = ', var_export($c->getValue(), true), "\n";
    }
    $methods = $rc->getMethods();
    usort($methods, fn ($a, $b) => strcmp($a->getName(), $b->getName()));
    foreach ($methods as $m) {
        if ($m->getDeclaringClass()->getName() !== $cls || !$m->isPublic()) continue;
        $params = [];
        foreach ($m->getParameters() as $p) {
            $s = ($p->hasType() ? $p->getType() . ' ' : '') . '$' . $p->getName();
            if ($p->isDefaultValueAvailable()) $s .= ' = ' . str_replace("\n", '', var_export($p->getDefaultValue(), true));
            $params[] = $s;
        }
        echo '  ', $m->isStatic() ? 'static ' : '', 'function ', $m->getName(), '(', implode(', ', $params), ')',
            $m->hasReturnType() ? ': ' . $m->getReturnType() : '', "\n";
    }
}

// ------------------------------------------------------------------ behaviour
$src = Image::create(['width' => 96, 'height' => 64, 'channels' => 4, 'background' => '#3366cc80'])->png()->toBuffer();
// deterministic "noise" (libvips gaussnoise is random per run)
mt_srand(42);
$px = '';
for ($i = 0; $i < 96 * 64 * 3; $i++) $px .= chr(mt_rand(0, 255));
$noise = Image::fromRaw($px, ['width' => 96, 'height' => 64, 'channels' => 3])->blur(0.8)->png()->toBuffer();
$img = fn () => Image::fromBuffer($src);
$cases = [
    'create png' => fn () => $src,
    'resize cover' => fn () => $img()->resize(40, 40)->toBuffer(),
    'resize contain bg' => fn () => $img()->resize(40, 40, ['fit' => 'contain', 'background' => 'red'])->toBuffer(),
    'resize options width' => fn () => $img()->resize(null, null, ['width' => 30])->toBufferWithInfo()['info'],
    'resize position' => fn () => $img()->resize(30, 50, ['position' => 'top left'])->toBuffer(),
    'resize bad fit' => fn () => $img()->resize(10, 10, ['fit' => 'nope']),
    'resize bad pos' => fn () => $img()->resize(10, 10, ['position' => 'topp']),
    'resize string width' => fn () => $img()->resize('20')->toBufferWithInfo()['info'],
    'extract' => fn () => $img()->extract(['left' => 1, 'top' => 2, 'width' => 10, 'height' => 12])->toBuffer(),
    'extract missing key' => fn () => $img()->extract(['left' => 1, 'top' => 2, 'width' => 10])->toBuffer(),
    'extract outside' => fn () => $img()->extract(['left' => 90, 'top' => 0, 'width' => 10, 'height' => 10])->toBuffer(),
    'extend int' => fn () => $img()->extend(3)->toBuffer(),
    'extend array' => fn () => $img()->extend(['left' => 2, 'extendWith' => 'mirror'])->toBuffer(),
    'extend bad' => fn () => $img()->extend(['left' => 2, 'extendWith' => 'wrap']),
    'trim' => fn () => Image::fromBuffer($noise)->extend(['top' => 5, 'background' => 'white'])->trim(['background' => 'white'])->toBufferWithInfo()['info'],
    'rotate null' => fn () => $img()->rotate()->toBuffer(),
    'rotate 90' => fn () => $img()->rotate(90)->toBuffer(),
    'rotate 33 bg' => fn () => $img()->rotate(33, ['background' => [10, 20, 30, 0.5]])->toBuffer(),
    'flip flop' => fn () => $img()->flip()->flop()->toBuffer(),
    'affine' => fn () => $img()->affine([1, 0.2, 0, 1], ['background' => 'white', 'interpolator' => 'nohalo'])->toBuffer(),
    'sharpen' => fn () => $img()->sharpen()->toBuffer(),
    'sharpen sigma' => fn () => Image::fromBuffer($noise)->sharpen(['sigma' => 1.5, 'm2' => 3])->toBuffer(),
    'median' => fn () => Image::fromBuffer($noise)->median(5)->toBuffer(),
    'blur float' => fn () => Image::fromBuffer($noise)->blur(2)->toBuffer(),
    'blur array' => fn () => Image::fromBuffer($noise)->blur(['sigma' => 1, 'precision' => 'float'])->toBuffer(),
    'blur bad' => fn () => $img()->blur(['sigma' => 1, 'precision' => 'double']),
    'flatten' => fn () => $img()->flatten(['background' => '#fff'])->toBuffer(),
    'unflatten' => fn () => $img()->unflatten()->toBuffer(),
    'gamma' => fn () => $img()->gamma(2.0)->toBuffer(),
    'gamma out' => fn () => $img()->gamma(2.2, 3.0)->toBuffer(),
    'negate' => fn () => $img()->negate(['alpha' => false])->toBuffer(),
    'normalise' => fn () => Image::fromBuffer($noise)->normalize(['lower' => 2])->toBuffer(),
    'clahe' => fn () => Image::fromBuffer($noise)->clahe(['width' => 8, 'height' => 8])->toBuffer(),
    'threshold' => fn () => Image::fromBuffer($noise)->threshold(100, ['grayscale' => false])->toBuffer(),
    'linear' => fn () => Image::fromBuffer($noise)->linear([1.1, 0.9, 1], [5, 0, -5])->toBuffer(),
    'linear scalar' => fn () => Image::fromBuffer($noise)->linear(0.5, 10)->toBuffer(),
    'modulate' => fn () => Image::fromBuffer($noise)->modulate(['brightness' => 1.2, 'saturation' => 0.5, 'hue' => 90])->toBuffer(),
    'tint' => fn () => Image::fromBuffer($noise)->tint('#ff8800')->toBuffer(),
    'greyscale' => fn () => $img()->grayscale()->toBuffer(),
    'greyscale false' => fn () => $img()->greyscale(false)->toBuffer(),
    'colourspace' => fn () => $img()->toColorspace('b-w')->toBuffer(),
    'colourspace bad' => fn () => $img()->toColourspace('nope')->toBuffer(),
    'removeAlpha' => fn () => $img()->removeAlpha()->toBuffer(),
    'ensureAlpha' => fn () => Image::fromBuffer($noise)->ensureAlpha(0.5)->toBuffer(),
    'extractChannel' => fn () => $img()->extractChannel('green')->toBuffer(),
    'extractChannel bad' => fn () => $img()->extractChannel('purple'),
    'extractChannel range' => fn () => $img()->extractChannel(7)->toBuffer(),
    'joinChannel' => fn () => Image::fromBuffer($noise)->joinChannel(Image::create(['width' => 96, 'height' => 64, 'channels' => 1, 'background' => 'white']))->toBufferWithInfo()['info'],
    'joinChannel list' => fn () => Image::fromBuffer($noise)->extractChannel(0)->joinChannel([['buffer' => $noise], ['create' => ['width' => 96, 'height' => 64, 'channels' => 1]]])->toBufferWithInfo()['info'],
    'bandbool' => fn () => Image::fromBuffer($noise)->bandbool('and')->toBuffer(),
    'boolean' => fn () => Image::fromBuffer($noise)->boolean(['buffer' => $noise], 'eor')->toBuffer(),
    'boolean bad' => fn () => Image::fromBuffer($noise)->boolean($noise, 'xor'),
    'dilate erode' => fn () => Image::fromBuffer($noise)->dilate(2)->erode()->toBuffer(),
    'convolve' => fn () => Image::fromBuffer($noise)->convolve(['width' => 3, 'height' => 3, 'kernel' => [0, -1, 0, -1, 5, -1, 0, -1, 0]])->toBuffer(),
    'convolve bad' => fn () => Image::fromBuffer($noise)->convolve(['width' => 3, 'height' => 3, 'kernel' => [1, 2]]),
    'recomb' => fn () => Image::fromBuffer($noise)->recomb([[0.3, 0.6, 0.1], [0.2, 0.7, 0.1], [0.2, 0.2, 0.6]])->toBuffer(),
    'recomb bad' => fn () => Image::fromBuffer($noise)->recomb([[1, 2], [3]]),
    'composite gravity' => fn () => Image::fromBuffer($noise)->composite([['input' => $src, 'gravity' => 'southeast']])->toBuffer(),
    'composite pos blend' => fn () => Image::fromBuffer($noise)->composite([['input' => ['create' => ['width' => 10, 'height' => 10, 'channels' => 4, 'background' => 'red']], 'left' => 3, 'top' => 4, 'blend' => 'multiply']])->toBuffer(),
    'composite tile' => fn () => Image::fromBuffer($noise)->composite([['input' => Image::create(['width' => 7, 'height' => 5, 'channels' => 4, 'background' => 'navy']), 'tile' => true, 'blend' => 'overlay']])->toBuffer(),
    'composite text' => fn () => Image::fromBuffer($noise)->composite([['input' => ['text' => ['text' => 'Hi', 'rgba' => true, 'dpi' => 72]]]])->toBufferWithInfo()['info'],
    'composite buffer flag' => fn () => Image::fromBuffer($noise)->composite([['input' => $src, 'buffer' => true]])->toBuffer(),
    'composite bad input' => fn () => Image::fromBuffer($noise)->composite([['input' => 42]]),
    'composite bad array' => fn () => Image::fromBuffer($noise)->composite([['input' => ['url' => 'x']]]),
    'composite missing file' => fn () => Image::fromBuffer($noise)->composite([['input' => '/nonexistent.png']])->toBuffer(),
    'jpeg opts' => fn () => Image::fromBuffer($noise)->jpeg(['quality' => 50, 'progressive' => true, 'chromaSubsampling' => '4:4:4', 'mozjpeg' => true])->toBuffer(),
    'jpeg interlace' => fn () => Image::fromBuffer($noise)->jpeg(['interlace' => true, 'optimizeCoding' => false])->toBuffer(),
    'png palette colors' => fn () => $img()->png(['colors' => 8, 'dither' => 0.5, 'effort' => 1])->toBuffer(),
    'png level filter' => fn () => $img()->png(['compressionLevel' => 9, 'adaptiveFiltering' => true])->toBuffer(),
    'webp' => fn () => Image::fromBuffer($noise)->webp(['quality' => 30, 'effort' => 0])->toBuffer(),
    'webp nearLossless true' => fn () => Image::fromBuffer($noise)->webp(['nearLossless' => true, 'effort' => 0])->toBuffer(),
    'webp nearLossless 40' => fn () => Image::fromBuffer($noise)->webp(['nearLossless' => 40, 'effort' => 0])->toBuffer(),
    'webp lossless alpha' => fn () => $img()->webp(['lossless' => true, 'alphaQuality' => 50, 'effort' => 0])->toBuffer(),
    'gif' => fn () => $img()->gif(['colours' => 16, 'effort' => 1])->toBuffer(),
    'tiff' => fn () => $img()->tiff(['compression' => 'lzw', 'predictor' => 'horizontal'])->toBuffer(),
    'tiff tile' => fn () => Image::fromBuffer($noise)->tiff(['tile' => true, 'tileWidth' => 32, 'tileHeight' => 32, 'compression' => 'deflate'])->toBuffer(),
    'tiff bad' => fn () => $img()->tiff(['compression' => 'zip']),
    'jpg alias' => fn () => $img()->toFormat('jpg')->toBufferWithInfo()['info'],
    'format bad' => fn () => $img()->toFormat('bmp'),
    'chroma bad' => fn () => $img()->jpeg(['chromaSubsampling' => '4:1:1']),
    'raw out' => fn () => $img()->raw()->toBufferWithInfo()['info'],
    'raw in' => fn () => Image::fromRaw(str_repeat("\x10\x20\x30", 12), ['width' => 4, 'height' => 3, 'channels' => 3])->png()->toBuffer(),
    'raw in via buffer' => fn () => Image::fromBuffer(str_repeat("\x10\x20\x30", 12), ['raw' => ['width' => 4, 'height' => 3, 'channels' => 3]])->png()->toBuffer(),
    'raw in depth bad' => fn () => Image::fromRaw(str_repeat("\0", 300), ['width' => 10, 'height' => 10, 'channels' => 3, 'depth' => 'int8']),
    'raw too small' => fn () => Image::fromRaw("abc", ['width' => 10, 'height' => 10, 'channels' => 3])->toBuffer(),
    'toBuffer format' => fn () => $img()->toBuffer('webp') !== '' ? 'ok' : 'empty',
    'toBuffer default' => fn () => Image::fromBuffer($img()->jpeg()->toBuffer())->toBufferWithInfo()['info']['format'],
    'metadata' => fn () => array_diff_key(Image::fromBuffer($img()->jpeg(['quality' => 90])->keepMetadata()->toBuffer())->metadata(), ['exif' => 1, 'icc' => 1, 'xmp' => 1]),
    'metadata create' => fn () => $img()->metadata(),
    'stats' => fn () => Image::fromBuffer($noise)->stats()['dominant'],
    'stats opaque' => fn () => $img()->stats()['isOpaque'],
    'clone independent' => fn () => [($a = $img()->resize(20))->clone()->resize(10)->toBufferWithInfo()['info']['width'], $a->toBufferWithInfo()['info']['width']],
    'keep flags' => fn () => strlen($img()->keepExif()->keepIccProfile()->keepXmp()->png()->toBuffer()) > 0,
    'withMetadata' => fn () => $img()->withMetadata()->png()->toBuffer() !== '',
    'withIccProfile' => fn () => Image::fromBuffer($noise)->withIccProfile('p3')->jpeg()->toBufferWithInfo()['info'],
    'withExif' => fn () => isset(Image::fromBuffer(Image::fromBuffer($noise)->withExif(['IFD0' => ['Copyright' => 'pf test']])->jpeg()->toBuffer())->metadata()['exif']),
    'withExifMerge' => fn () => isset(Image::fromBuffer(Image::fromBuffer($noise)->withExifMerge(['IFD0' => ['Artist' => 'me']])->jpeg()->toBuffer())->metadata()['exif']),
    'timeout ok' => fn () => $img()->timeout(['seconds' => 5])->toBuffer() !== '',
    'tile zip' => fn () => strlen(Image::fromBuffer($noise)->resize(300)->tile(['size' => 64, 'layout' => 'google'])->toBuffer()) > 100,
    'join grid' => fn () => Image::join([$src, $src, Image::fromBuffer($noise)], ['across' => 2, 'shim' => 2, 'background' => 'white'])->toBufferWithInfo()['info'],
    'join animated' => fn () => Image::join([$src, $src], ['animated' => true])->gif(['delay' => [100, 200], 'loop' => 2])->toBufferWithInfo()['info'],
    'join anim metadata' => fn () => array_intersect_key(Image::fromBuffer(Image::join([$src, $src], ['animated' => true])->gif(['delay' => [100, 200], 'loop' => 2])->toBuffer(), ['animated' => true])->metadata(), ['pages' => 1, 'loop' => 1, 'delay' => 1, 'pageHeight' => 1]),
    'text' => fn () => Image::text(['text' => '<b>Hi</b>', 'dpi' => 100, 'align' => 'center'])->toBufferWithInfo()['info']['channels'],
    'text missing' => fn () => Image::text([]),
    'create missing' => fn () => Image::create(['width' => 4]),
    'create bad channels' => fn () => Image::create(['width' => 4, 'height' => 4, 'channels' => 9]),
    'create noise no type' => fn () => Image::create(['width' => 4, 'height' => 4, 'noise' => ['sigma' => 4]]),
    'create limit' => fn () => Image::create(['width' => 100, 'height' => 100, 'limitInputPixels' => 50]),
    'create limit false' => fn () => Image::create(['width' => 10, 'height' => 10, 'limitInputPixels' => false])->toBufferWithInfo()['info']['width'],
    'fromBuffer empty' => fn () => Image::fromBuffer(''),
    'fromBuffer junk' => fn () => Image::fromBuffer('not an image')->toBuffer(),
    'fromBuffer failOn bad' => fn () => Image::fromBuffer($src, ['failOn' => 'sometimes']),
    'fromFile missing' => fn () => Image::fromFile('/nonexistent/x.jpg')->toBuffer(),
    'fromFile limit' => fn () => (function () use ($src) { $f = tempnam(sys_get_temp_dir(), 'pf'); file_put_contents($f, $src); return Image::fromFile($f, ['limitInputPixels' => 10])->toBuffer(); })(),
    'toFile' => fn () => (function () use ($img) { $f = sys_get_temp_dir() . '/pf-api.webp'; $r = $img()->toFile($f); return [$r, filesize($f) === $r['size']]; })(),
    'toFile bad ext' => fn () => $img()->toFile(sys_get_temp_dir() . '/pf-api.bmp'),
    'colour formats' => fn () => [PixelForge\Color::parse('#abc'), PixelForge\Color::parse('#abcd'), PixelForge\Color::parse(' Navy '), PixelForge\Color::parse('transparent'), PixelForge\Color::parse(['r' => 1, 'g' => 2, 'b' => 3, 'alpha' => 0.5]), PixelForge\Color::parse([4, 5, 6])],
    'colour bad' => fn () => PixelForge\Color::parse('#ggg'),
    'colour int' => fn () => PixelForge\Color::parse(255),
    'gravity' => fn () => [PixelForge\Gravity::normalise(' Top Right '), PixelForge\Gravity::normalise('center'), PixelForge\Gravity::normalise('attention')],
    'gravity bad' => fn () => PixelForge\Gravity::normalise('up'),
    'versions' => fn () => array_keys(PixelForge\PixelForge::versions()),
    'formats' => fn () => array_keys(PixelForge\PixelForge::format()),
    'memory' => fn () => array_keys(PixelForge\PixelForge::memory()),
    'concurrency' => fn () => [PixelForge\PixelForge::concurrency(2), PixelForge\PixelForge::concurrency(0) > 0],
    'cache' => fn () => PixelForge\PixelForge::cache(10, 5, 50),
    'type error resize' => fn () => $img()->resize('abc'),
    'type error create' => fn () => Image::create('x'),
    'join input create not array' => fn () => Image::join([['create' => 'x']]),
    'private constructor' => fn () => new Image(null),
];
foreach ($cases as $name => $fn) {
    echo "case $name\n";
    try {
        $r = $fn();
        if (is_string($r) && strlen($r) > 64) $r = 'bytes ' . strlen($r) . ' ' . md5($r);
        echo '    => ', str_replace("\n", "\n       ", var_export($r, true)), "\n";
    } catch (Throwable $e) {
        echo '    !! ', get_class($e), ': ', $e->getMessage(), "\n";
    }
}
