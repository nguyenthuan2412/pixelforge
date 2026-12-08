/** libvips core of pixelforge (pixelforge.cc), called by the PHP classes in php_pixelforge.cc.
 * On failure a function throws a PHP exception (PixelForgeException) and returns false / nullptr / an empty array. */
#ifndef PIXELFORGE_CORE_H
#define PIXELFORGE_CORE_H

#include "php_values.h"

namespace pixelforge {
class ImageBox;
void pf_box_free(ImageBox *b);
extern zend_class_entry *pf_exception_ce;
}  // namespace pixelforge

using pixelforge::Array;
using pixelforge::Bool;
using pixelforge::Float;
using pixelforge::ImageBox;
using pixelforge::Int;
using pixelforge::String;

ImageBox *php_pixelforge_from_file(String path, String failOn, Int limitPixels, Bool autoOrient, Int pages, Int page, Float density, Bool unlimited, Bool ignoreIcc);
ImageBox *php_pixelforge_from_buffer(String data, String failOn, Int limitPixels, Bool autoOrient, Int pages, Int page, Float density, Bool unlimited, Bool ignoreIcc);
Bool php_pixelforge_is_image(String data);
ImageBox *php_pixelforge_from_raw(String data, Int width, Int height, Int channels, String depth, Bool premultiplied, Int limitPixels);
ImageBox *php_pixelforge_create(Int width, Int height, Int channels, Float r, Float g, Float bl, Float a, String noise, Float mean, Float sigma, Int limitPixels);
ImageBox *php_pixelforge_text(String text, String font, String fontfile, Int width, Int height, String align, Bool justify, Int dpi, Bool rgba, Int spacing, String wrap, Int limitPixels);
ImageBox *php_pixelforge_join_new(Bool animated, Int across, Int shim, Float r, Float g, Float bl, Float a, String halign, String valign, Int limitPixels);
Bool php_pixelforge_join_add(ImageBox *h, ImageBox *input);
ImageBox *php_pixelforge_clone(ImageBox *h);
Bool php_pixelforge_resize(ImageBox *h, Int width, Int height, String fit, String position, Float r, Float g, Float bl, Float a, Bool withoutEnlargement, Bool withoutReduction, String kernel, Bool fastShrinkOnLoad);
Bool php_pixelforge_extract(ImageBox *h, Int left, Int top, Int width, Int height);
Bool php_pixelforge_extend(ImageBox *h, Int top, Int bottom, Int left, Int right, String with, Float r, Float g, Float bl, Float a);
Bool php_pixelforge_trim(ImageBox *h, Float threshold, Bool useBackground, Float r, Float g, Float bl, Bool lineArt);
Bool php_pixelforge_rotate(ImageBox *h, Float angle, Float r, Float g, Float bl, Float a);
Bool php_pixelforge_auto_orient(ImageBox *h);
Bool php_pixelforge_flip(ImageBox *h);
Bool php_pixelforge_flop(ImageBox *h);
Bool php_pixelforge_affine(ImageBox *h, Float a, Float b2, Float c, Float d, Float r, Float g, Float bl, Float al, String interp, Float idx, Float idy, Float odx, Float ody);
Bool php_pixelforge_sharpen(ImageBox *h, Float sigma, Float m1, Float m2, Float x1, Float y2, Float y3);
Bool php_pixelforge_median(ImageBox *h, Int size);
Bool php_pixelforge_blur(ImageBox *h, Float sigma, String precision, Float minAmplitude);
Bool php_pixelforge_flatten(ImageBox *h, Float r, Float g, Float bl);
Bool php_pixelforge_unflatten(ImageBox *h);
Bool php_pixelforge_gamma(ImageBox *h, Float gamma, Float gammaOut);
Bool php_pixelforge_negate(ImageBox *h, Bool alpha);
Bool php_pixelforge_normalise(ImageBox *h, Float lowerPct, Float upperPct);
Bool php_pixelforge_clahe(ImageBox *h, Int width, Int height, Int maxSlope);
Bool php_pixelforge_threshold(ImageBox *h, Int threshold, Bool greyscale);
Bool php_pixelforge_linear(ImageBox *h, String a, String b2);
Bool php_pixelforge_modulate(ImageBox *h, Float brightness, Float saturation, Float hue, Float lightness);
Bool php_pixelforge_tint(ImageBox *h, Float r, Float g, Float bl);
Bool php_pixelforge_colourspace(ImageBox *h, String space);
Bool php_pixelforge_remove_alpha(ImageBox *h);
Bool php_pixelforge_ensure_alpha(ImageBox *h, Float alpha);
Bool php_pixelforge_extract_channel(ImageBox *h, Int channel);
Bool php_pixelforge_join_channel(ImageBox *h, ImageBox *other);
Bool php_pixelforge_bandbool(ImageBox *h, String op);
Bool php_pixelforge_boolean(ImageBox *h, ImageBox *other, String op);
Bool php_pixelforge_dilate(ImageBox *h, Int width);
Bool php_pixelforge_erode(ImageBox *h, Int width);
Bool php_pixelforge_convolve(ImageBox *h, Int width, Int height, String kernel, Float scale, Float offset);
Bool php_pixelforge_recomb(ImageBox *h, String matrix);
Bool php_pixelforge_composite(ImageBox *h, ImageBox *overlay, String gravity, Int left, Int top, String blend, Bool tile, Bool premultiplied);
Bool php_pixelforge_output(ImageBox *h, String format, Int quality, Bool lossless, Int effort, Bool progressive, String chroma, Bool mozjpeg, Int compressionLevel, Bool palette, Int colours, Float dither, Bool adaptiveFiltering, Int nearLossless, Bool smartSubsample, Int alphaQuality, Int bitdepth, String compression, String predictor, Bool tile, Int tileWidth, Int tileHeight, Bool pyramid, Int loop, String delay, Bool minSize, Bool mixed, Float interframeMaxError, Float interpaletteMaxError, Bool reuse, Bool optimizeCoding);
Bool php_pixelforge_tile(ImageBox *h, Int size, Int overlap, Int angle, String layout, String container, String depth, Bool skipBlanks, Bool centre, String basename, String id, Float r, Float g, Float bl, Float a);
Bool php_pixelforge_keep(ImageBox *h, Int flags);
Bool php_pixelforge_icc(ImageBox *h, String profile);
Bool php_pixelforge_exif(ImageBox *h, String flat, Bool merge);
Bool php_pixelforge_timeout(ImageBox *h, Float seconds);
Array php_pixelforge_to_buffer(ImageBox *h, String format);
Array php_pixelforge_to_file(ImageBox *h, String path);
Array php_pixelforge_metadata(ImageBox *h);
Array php_pixelforge_stats(ImageBox *h);
Bool php_pixelforge_concurrency(Int n);
Int php_pixelforge_get_concurrency();
Bool php_pixelforge_cache(Int memoryMb, Int files, Int items);
Array php_pixelforge_versions();
Array php_pixelforge_formats();
Array php_pixelforge_memory();

#endif
