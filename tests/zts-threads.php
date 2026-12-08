<?php
/**
 * ZTS stress test: many PHP threads (ext-parallel) run pipelines at the same time and must produce exactly what a
 * single thread produces. Needs a ZTS PHP with parallel and pixelforge loaded.
 *   php tests/zts-threads.php [threads=8] [rounds=40]
 */
if (!PHP_ZTS || !extension_loaded('parallel')) {
    fwrite(STDERR, "needs a ZTS PHP with ext-parallel\n");
    exit(2);
}
$threads = (int) ($argv[1] ?? 8);
$rounds = (int) ($argv[2] ?? 40);

$work = static function (int $rounds, int $seed): array {
    $results = [];
    // deterministic detailed source (libvips gaussnoise is random per call, so it can't be compared)
    mt_srand(7);
    $px = '';
    for ($i = 0; $i < 640 * 480 * 3; $i++) $px .= chr(mt_rand(0, 255));
    $src = PixelForge\Image::fromRaw($px, ['width' => 640, 'height' => 480, 'channels' => 3])->blur(1)->png()->toBuffer();
    $formats = PixelForge\PixelForge::format();
    for ($i = 0; $i < $rounds; $i++) {
        $k = ($i + $seed) % 6;
        try {
            switch ($k) {
                case 0: $out = PixelForge\Image::fromBuffer($src)->resize(200, 150)->jpeg(['quality' => 70])->toBuffer(); break;
                case 1: $out = PixelForge\Image::fromBuffer($src)->rotate(90)->webp(['quality' => 60])->toBuffer(); break;
                case 2: $out = $formats['avif']['output']
                        ? PixelForge\Image::fromBuffer($src)->resize(160)->avif(['effort' => 0])->toBuffer() : 'no-avif'; break;
                case 3: $out = json_encode(PixelForge\Image::fromBuffer($src)->metadata()); break;
                case 4: $out = PixelForge\Image::fromBuffer('not an image at all')->toBuffer(); break;
                case 5: $out = PixelForge\Image::fromBuffer($src)->resize(320, 240, ['fit' => 'cover', 'position' => 'attention'])
                        ->png()->toBuffer(); break;
            }
            $results[] = [$k, md5($out)];
        } catch (Throwable $e) {
            $results[] = [$k, get_class($e)];
        }
    }
    return $results;
};

// reference: the same work on the main thread
$expected = [];
for ($t = 0; $t < $threads; $t++) $expected[$t] = $work($rounds, $t);

$t0 = microtime(true);
$futures = [];
for ($t = 0; $t < $threads; $t++) {
    $futures[$t] = (new parallel\Runtime())->run($work, [$rounds, $t]);
}
$fail = 0;
foreach ($futures as $t => $f) {
    $got = $f->value();
    if ($got !== $expected[$t]) {
        $fail++;
        foreach ($got as $i => $r) {
            if ($r !== $expected[$t][$i]) { echo "thread $t round $i: got ", json_encode($r), ' expected ', json_encode($expected[$t][$i]), "\n"; break; }
        }
    }
}
printf("%d threads x %d rounds in %.1fs: %s\n", $threads, $rounds, microtime(true) - $t0, $fail ? "$fail threads differ" : 'all identical');
exit($fail ? 1 : 0);
