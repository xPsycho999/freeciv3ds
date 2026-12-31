#!/bin/bash
# Build everything from a fresh checkout on Debian/Ubuntu x86-64, including in a
# cloud container: toolchain, Freeciv for this PC (for tests) and for the 3DS,
# and 3ds_port/3ds_port.3dsx. Takes roughly ten minutes the first time; later
# runs skip what is already there. Delete freeciv/ to start over.
set -e
cd "$(dirname "$0")/.."
ROOT=$PWD
FREECIV_COMMIT=691fe4de54ab3c2594a241a4954067b5c6913400 # what port-patches/ is made against

if [ "$(id -u)" = 0 ] && command -v apt-get >/dev/null; then
  PACKAGES="build-essential autoconf automake libtool pkg-config gettext autopoint
    libltdl-dev libcurl4-openssl-dev zlib1g-dev python3 curl git ffmpeg"
  # A fresh container has no package lists. Only then, because it needs the network.
  apt-get install -y -qq $PACKAGES >/dev/null 2>&1 || {
    apt-get update -qq
    apt-get install -y -qq $PACKAGES >/dev/null
  }
fi

# devkitPro's download servers refuse some networks (cloud containers among
# them), so take the same packages from its official Docker image.
if [ ! -d /opt/devkitpro/devkitARM ]; then
  echo "== devkitPro toolchain"
  TMP=$(mktemp -d); IMG=devkitpro/devkitarm; REG=https://registry-1.docker.io/v2/$IMG
  TOKEN=$(curl -fsS "https://auth.docker.io/token?service=registry.docker.io&scope=repository:$IMG:pull" \
          | python3 -c 'import json,sys; print(json.load(sys.stdin)["token"])')
  get() { curl -fsSL --retry 3 -H "Authorization: Bearer $TOKEN" "${@:2}" "$REG/$1"; }
  TYPES="application/vnd.oci.image.index.v1+json, application/vnd.docker.distribution.manifest.list.v2+json"
  TYPES="$TYPES, application/vnd.oci.image.manifest.v1+json, application/vnd.docker.distribution.manifest.v2+json"
  DIGEST=$(get manifests/latest -H "Accept: $TYPES" | python3 -c '
import json, sys
print(next(m["digest"] for m in json.load(sys.stdin)["manifests"] if m["platform"]["architecture"] == "amd64"))')
  for layer in $(get "manifests/$DIGEST" -H "Accept: $TYPES" | python3 -c '
import json, sys
print(*[l["digest"] for l in json.load(sys.stdin)["layers"]])'); do
    get "blobs/$layer" -o "$TMP/layer"
    echo "${layer#sha256:}  $TMP/layer" | sha256sum -c --quiet
    # A layer without these paths makes tar complain, which is fine.
    tar xzf "$TMP/layer" -C "$TMP" --wildcards 'opt/devkitpro*' 'etc/profile.d/devkit-env.sh' 2>/dev/null || true
  done
  mkdir -p /opt
  mv "$TMP/opt/devkitpro" /opt/devkitpro
  cp "$TMP/etc/profile.d/devkit-env.sh" /etc/profile.d/
  rm -rf "$TMP"
fi

if [ ! -d freeciv/.git ]; then
  echo "== Freeciv source"
  git init -q freeciv
  git -C freeciv fetch -q --depth 1 https://github.com/freeciv/freeciv "$FREECIV_COMMIT"
  git -C freeciv checkout -q FETCH_HEAD
  git -C freeciv apply "$ROOT/port-patches/freeciv-core.patch"
fi
cd freeciv
[ -x configure ] || ./autogen.sh --no-configure-run > autogen.log 2>&1

if [ ! -f build-native/server/.libs/libfreeciv-srv.a ]; then
  echo "== Freeciv for this PC (log: freeciv/native.log)"
  mkdir -p build-native
  (cd build-native && ../configure --enable-client=no --enable-server --disable-shared --enable-static \
     --disable-nls --disable-icu --enable-ack-legacy --disable-ipv6 --enable-fcdb=no --enable-fcmp=no \
     --enable-ruledit=no --enable-ruleup=no --enable-mapimg=no && make -j"$(nproc)") > native.log 2>&1
fi

source /etc/profile.d/devkit-env.sh
export PATH=$DEVKITARM/bin:$PATH
if [ ! -f build-3ds/server/.libs/libfreeciv-srv.a ]; then
  echo "== Freeciv for the 3DS (log: freeciv/3ds.log)"
  # bin_PROGRAMS= because only the libraries are needed; the server program
  # can't link without the client.
  (../port-patches/run_configure_3ds.sh && make -C build-3ds -j"$(nproc)" bin_PROGRAMS=) > 3ds.log 2>&1
fi

if [ ! -d ../3ds_port/romfs/data ]; then
  mkdir ../3ds_port/romfs/data
  for d in alien civ1 civ2 civ2civ3 classic default granularity multiplayer nation override sandbox stub; do
    cp -r "data/$d" ../3ds_port/romfs/data/
  done
  cp data/*.serv data/*.modpack ../3ds_port/romfs/data/
  find ../3ds_port/romfs/data \( -name 'Makefile*' -o -name .gitignore -o -name '*.png' \) -delete
fi
python3 ../scripts/trim_nations.py ../3ds_port/romfs/data

# The music is converted last, so if it is there, so is everything else.
if [ ! -f ../3ds_port/romfs/data/stdsounds/CullamBruce-Lockhart--Dawning_Fanfare.wav ]; then
  echo "== Sounds"
  python3 ../scripts/extract_audio.py > sounds.log
fi

echo "== Client"
make -C ../3ds_port > ../3ds_port/build.log 2>&1 || { grep -v variable-size ../3ds_port/build.log | tail -20; exit 1; }
ls -la ../3ds_port/3ds_port.3dsx
