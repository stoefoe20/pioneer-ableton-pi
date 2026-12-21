#!/bin/sh
set -eu
cd "$(dirname "$0")"
sha=45931b8bd2a7066f1950f2a0beab81a0c51f28fe
if [ ! -d vendor/link ]; then
    git clone --depth 1 --branch Link-3.1.5 https://github.com/Ableton/link.git vendor/link
fi
test "$(git -C vendor/link rev-parse HEAD)" = "$sha" || {
    echo 'Unexpected Ableton Link version in vendor/link' >&2
    exit 1
}
git -C vendor/link diff --quiet HEAD -- include
