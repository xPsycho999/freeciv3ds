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

# The --without-lib* options below keep saves as .sav.gz: the client links only
# zlib and its load screen lists nothing else, but configure would pick up
# bzip2, xz and zstd from devkitPro's 3ds-portlibs if they are installed.

# autoconf before 2.72 wrongly reports stdbool.h as missing with GCC 15 or newer.
# Freeciv would then define bool as unsigned int, while the client uses _Bool.
# As an argument rather than an export, so make still has it if it reconfigures.

mkdir -p build-3ds
cd build-3ds

../configure ac_cv_header_stdbool_h=yes \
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
  --without-libbz2 \
  --without-liblzma \
  --without-libzstd \
  --enable-fcdb=no \
  --enable-fcmp=no
