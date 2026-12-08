# FrankenPHP (thread-safe PHP inside a Go web server) with pixelforge built from this checkout.
#   docker build -f tests/frankenphp/Dockerfile -t pixelforge:frankenphp . && tests/frankenphp/run.sh
FROM dunglas/frankenphp
RUN apt-get update && apt-get install -y --no-install-recommends libvips-dev pkg-config curl $PHPIZE_DEPS \
    && rm -rf /var/lib/apt/lists/*
WORKDIR /src
COPY config.m4 ./
COPY src src
RUN phpize && ./configure && make -j"$(nproc)" && make install && docker-php-ext-enable pixelforge \
    && php -r 'exit(PHP_ZTS && extension_loaded("pixelforge") ? 0 : 1);'
COPY tests/frankenphp/index.php /app/public/index.php
