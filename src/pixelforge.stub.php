<?php
/**
 * pixelforge public API (implemented in C++ in php_pixelforge.cc; this file is documentation for IDEs and readers,
 * it is not compiled or loaded). Method bodies are intentionally empty.
 */

namespace PixelForge;

class PixelForgeException extends \RuntimeException
{
}

/**
 * Fluent, lazy image pipeline (API modelled on Node's sharp).
 *
 *   Image::fromFile('in.jpg')->resize(800, 600)->webp(['quality' => 80])->toFile('out.webp');
 *
 * Nothing is decoded until an output method (toFile/toBuffer/stats) runs.
 */
class Image
{
    public const KEEP_NONE = 0;
    public const KEEP_EXIF = 1;
    public const KEEP_XMP = 2;
    public const KEEP_IPTC = 4;
    public const KEEP_ICC = 8;
    public const KEEP_OTHER = 16;
    public const KEEP_ALL = 31;


    // ------------------------------------------------------------ inputs

    /**
     * @param array{failOn?:string,limitInputPixels?:int|false,autoOrient?:bool,animated?:bool,pages?:int,
     *              page?:int,density?:float,unlimited?:bool,ignoreIcc?:bool} $options
     */
    public static function fromFile(string $path, array $options = []): Image {}

    /** Encoded bytes (or raw pixels with ['raw' => ['width','height','channels','depth'?]]). */
    public static function fromBuffer(string $data, array $options = []): Image {}

    /** Uncompressed pixel data. @param array{width:int,height:int,channels:int,depth?:string,premultiplied?:bool} $raw */
    public static function fromRaw(string $data, array $raw): Image {}

    /**
     * New canvas. @param array{width:int,height:int,channels?:int,background?:mixed,
     *                          noise?:array{type:string,mean?:float,sigma?:float}} $options
     */
    public static function create(array $options): Image {}

    /**
     * Render text (Pango markup supported).
     * @param array{text:string,font?:string,fontfile?:string,width?:int,height?:int,align?:string,
     *              justify?:bool,dpi?:int,rgba?:bool,spacing?:int,wrap?:string} $options
     */
    public static function text(array $options): Image {}

    /**
     * Join several inputs into one image: a grid, or the frames of an animation.
     * @param array<int, Image|string> $inputs
     * @param array{animated?:bool,across?:int,shim?:int,background?:mixed,halign?:string,valign?:string} $options
     */
    public static function join(array $inputs, array $options = []): Image {}

    /**
     * Resolve an input for composite / join / joinChannel / boolean.
     *
     * - Image                         used as is
     * - ['file' => path]              always a file path
     * - ['buffer' => bytes]           always encoded image bytes
     * - ['create' => [...]], ['text' => [...]], ['raw' => [...], 'input' => pixels]
     * - string                        encoded image bytes if they look like an image, otherwise a file path
     *                                 (image bytes are never used as a file name)
     */



    /** Independent copy of the pipeline (source is shared, not copied). */
    public function clone(): Image {}

    /** Opaque handle of the pipeline (the Image itself). */
    public function handle(): mixed {}

    // ------------------------------------------------------------ geometry

    /**
     * @param array{fit?:string,position?:string,gravity?:string,background?:mixed,
     *              withoutEnlargement?:bool,withoutReduction?:bool,width?:int,height?:int} $options
     */
    public function resize(?int $width = null, ?int $height = null, array $options = []): Image {}

    /** Crop. @param array{left:int,top:int,width:int,height:int} $region */
    public function extract(array $region): Image {}

    /** @param int|array{top?:int,bottom?:int,left?:int,right?:int,extendWith?:string,background?:mixed} $extend */
    public function extend(int|array $extend): Image {}

    /** @param array{threshold?:float,background?:mixed,lineArt?:bool} $options */
    public function trim(array $options = []): Image {}

    /** rotate() with no angle = auto-orient from EXIF (like sharp). */
    public function rotate(?float $angle = null, array $options = []): Image {}

    public function autoOrient(): Image {}

    public function flip(): Image {}

    public function flop(): Image {}

    /** @param array{0:float,1:float,2:float,3:float} $matrix 2x2 matrix [a,b,c,d] */
    public function affine(array $matrix, array $options = []): Image {}

    // ------------------------------------------------------------ operations

    /** @param array{sigma?:float,m1?:float,m2?:float,x1?:float,y2?:float,y3?:float} $options */
    public function sharpen(array $options = []): Image {}

    public function median(int $size = 3): Image {}

    /** @param float|array{sigma:float,precision?:string,minAmplitude?:float} $sigma */
    public function blur(float|array $sigma = 0.0): Image {}

    public function flatten(array $options = []): Image {}

    public function unflatten(): Image {}

    public function gamma(float $gamma = 2.2, ?float $gammaOut = null): Image {}

    public function negate(array $options = []): Image {}

    public function normalise(array $options = []): Image {}

    public function normalize(array $options = []): Image {}

    /** @param array{width:int,height:int,maxSlope?:int} $options */
    public function clahe(array $options): Image {}

    public function threshold(int $threshold = 128, array $options = []): Image {}

    /** @param float|float[] $a @param float|float[] $b */
    public function linear(float|array $a = 1.0, float|array $b = 0.0): Image {}

    /** @param array{brightness?:float,saturation?:float,hue?:float,lightness?:float} $options */
    public function modulate(array $options): Image {}

    public function tint(mixed $color): Image {}

    public function greyscale(bool $grey = true): Image {}

    public function grayscale(bool $grey = true): Image {}

    public function toColourspace(string $space): Image {}

    public function toColorspace(string $space): Image {}

    public function removeAlpha(): Image {}

    public function ensureAlpha(float $alpha = 1.0): Image {}

    public function extractChannel(int|string $channel): Image {}

    /** Append channels from another image (Image, path or bytes). */
    public function joinChannel(mixed $images): Image {}

    /** Reduce all channels to one with a bitwise op: and | or | eor. */
    public function bandbool(string $op): Image {}

    /** Bitwise op with another image: and | or | eor. */
    public function boolean(mixed $operand, string $op): Image {}

    public function dilate(int $width = 1): Image {}

    public function erode(int $width = 1): Image {}

    /** @param array{width:int,height:int,kernel:float[],scale?:float,offset?:float} $kernel */
    public function convolve(array $kernel): Image {}

    /** @param float[][] $matrix 3x3 or 4x4 */
    public function recomb(array $matrix): Image {}

    /**
     * Overlay one or more images.
     * @param array<int, array{input:mixed,gravity?:string,left?:int,top?:int,blend?:string,tile?:bool,premultiplied?:bool}> $layers
     *        `input`: Image, file path, encoded bytes, ['create' => [...]], ['text' => [...]].
     */
    public function composite(array $layers): Image {}

    // ------------------------------------------------------------ output format

    public function jpeg(array $o = []): Image {}

    public function png(array $o = []): Image {}

    public function webp(array $o = []): Image {}

    public function avif(array $o = []): Image {}

    public function heif(array $o = []): Image {}

    public function gif(array $o = []): Image {}

    public function tiff(array $o = []): Image {}

    public function jxl(array $o = []): Image {}

    public function raw(): Image {}

    public function toFormat(string $format, array $o = []): Image {}


    /**
     * Deep Zoom / Zoomify / Google / IIIF tile pyramid (toFile('out.dz' | 'out.zip')).
     * @param array{size?:int,overlap?:int,angle?:int,layout?:string,container?:string,depth?:string,
     *              skipBlanks?:int|bool,centre?:bool,basename?:string,id?:string,background?:mixed} $o
     */
    public function tile(array $o = []): Image {}

    /** Abort processing after $seconds (throws PixelForgeException). */
    public function timeout(array $o): Image {}

    // ------------------------------------------------------------ metadata retention

    /** Keep all metadata (EXIF, XMP, IPTC, ICC). Default strips everything, like sharp. */
    public function keepMetadata(): Image {}

    public function withMetadata(): Image {}

    public function keepExif(): Image {}

    public function keepIccProfile(): Image {}

    /** Convert to and embed an output ICC profile: 'srgb', 'p3', 'cmyk' or a file path. */
    public function withIccProfile(string $profile): Image {}

    /** Replace EXIF. @param array<string, array<string,string>> $exif e.g. ['IFD0' => ['Copyright' => 'me']] */
    public function withExif(array $exif): Image {}

    /** Merge into existing EXIF. */
    public function withExifMerge(array $exif): Image {}


    public function keepXmp(): Image {}


    // ------------------------------------------------------------ sinks

    /** @return array{format:string,width:int,height:int,channels:int,size:int} */
    public function toFile(string $path): array {}

    /** Encoded bytes. Format defaults to the configured output format, else the input format. */
    public function toBuffer(?string $format = null): string {}

    /** @return array{data:string,info:array} */
    public function toBufferWithInfo(?string $format = null): array {}

    /** Header-only metadata of the input (does not decode pixels). */
    public function metadata(): array {}

    /** Per-channel statistics of the processed image. */
    public function stats(): array {}

    // ------------------------------------------------------------ helpers

}

final class Gravity
{
    public static function normalise(string $g): string {}
}

final class Color
{
    /**
     * Accepts '#rgb', '#rgba', '#rrggbb', '#rrggbbaa', 'transparent', common CSS names ('red', 'navy', ...),
     * [r,g,b] or [r,g,b,alpha 0..1] or ['r'=>..,'g'=>..,'b'=>..,'alpha'=>..].
     * @return float[] r,g,b,a in 0..255
     */
    public static function parse(mixed $c): array {}
}

final class PixelForge
{
    /** Number of libvips worker threads per image (0 = number of CPU cores). */
    public static function concurrency(?int $n = null): int {}

    /** libvips operation cache. Disabled by default for the lowest memory footprint. */
    public static function cache(int $memoryMb = 50, int $files = 20, int $items = 100): void {}

    public static function versions(): array {}

    public static function format(): array {}

    /** libvips tracked memory counters (bytes). */
    public static function memory(): array {}
}
