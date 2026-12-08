--TEST--
pixelforge: lower quality gives smaller output (quality is not silently ignored)
--EXTENSIONS--
pixelforge
--FILE--
<?php
use PixelForge\Image;
use PixelForge\PixelForge;

// Noisy, detailed source: quality differences show up clearly in the encoded size.
$src = Image::create(['width' => 512, 'height' => 384, 'channels' => 3, 'noise' => ['type' => 'gaussian', 'mean' => 128, 'sigma' => 40]])
    ->png()->toBuffer();
$fmts = PixelForge::format();
foreach (['jpeg', 'webp', 'avif', 'heif'] as $f) {
    if (!$fmts[$f]['output']) { echo "$f ok\n"; continue; }
    $size = fn (int $q) => strlen(Image::fromBuffer($src)->toFormat($f, ['quality' => $q, 'effort' => 0])->toBuffer());
    [$lo, $hi] = [$size(5), $size(95)];
    echo $f, ' ', $lo < $hi * 0.7 ? 'ok' : "FAIL q5=$lo q95=$hi", "\n";
}
?>
--EXPECT--
jpeg ok
webp ok
avif ok
heif ok
