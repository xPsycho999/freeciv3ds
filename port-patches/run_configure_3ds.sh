#!/bin/bash
set -e

# Run from the root of the freeciv/ clone. tolua has to run on this machine, so
# it comes from a native build in build-native/; set TOLUA to use another one.
TOLUA="${TOLUA:-$PWD/build-native/dependencies/tolua-5.2/src/bin/tolua}"
if [ ! -x "$TOLUA" ]; then
  echo "tolua not found at $TOLUA - do the native build first (see README.md)" >&2
  exit 1
fi

source /etc/profile.d/devkit-env.sh
export PATH=$DEVKITARM/bin:$PATH

export CC=arm-none-eabi-gcc
export CXX=arm-none-eabi-g++
export AR=arm-none-eabi-ar
export RANLIB=arm-none-eabi-ranlib
export CFLAGS="-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -O3 -mword-relocations -fomit-frame-pointer -ffast-math -fno-short-enums"
export CXXFLAGS="$CFLAGS"
export CPPFLAGS="-I$DEVKITPRO/libctru/include -I$DEVKITPRO/portlibs/3ds/include -D__3DS__"
export LDFLAGS="-L$DEVKITPRO/libctru/lib -L$DEVKITPRO/portlibs/3ds/lib"

# Also check for packages using pkg-config
export PKG_CONFIG_PATH="$DEVKITPRO/portlibs/3ds/lib/pkgconfig"
export PKG_CONFIG_LIBDIR="$DEVKITPRO/portlibs/3ds/lib/pkgconfig"

mkdir -p build-3ds
cd build-3ds

../configure \
  --host=arm-none-eabi \
  --enable-client=no \
  --enable-server \
  --disable-shared \
  --enable-static \
  --disable-nls \
  --disable-icu \
  --enable-sys-tolua-cmd="$TOLUA" \
  --enable-ack-legacy \
  --disable-ipv6 \
  --without-iconv \
  --enable-fcdb=no \
  --enable-fcmp=no
