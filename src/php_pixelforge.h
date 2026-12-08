#ifndef PHP_PIXELFORGE_H
#define PHP_PIXELFORGE_H

extern "C" {
#include "php.h"
}

#define PHP_PIXELFORGE_VERSION "1.0.0"

extern zend_module_entry pixelforge_module_entry;
#define phpext_pixelforge_ptr &pixelforge_module_entry

#endif
