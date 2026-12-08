<?php
// One image pipeline per request; the response is its width and the md5 of the encoded bytes.
use PixelForge\Image;

$w = (int) ($_GET['w'] ?? 300);
mt_srand(7);   // deterministic source (libvips gaussnoise is random per call)
$px = '';
for ($i = 0; $i < 400 * 300 * 3; $i++) $px .= chr(mt_rand(0, 255));
$out = Image::fromRaw($px, ['width' => 400, 'height' => 300, 'channels' => 3])
    ->blur(1)->resize($w)->webp(['quality' => 70])->toBuffer();
header('Content-Type: text/plain');
echo $w, ' ', md5($out), "\n";
