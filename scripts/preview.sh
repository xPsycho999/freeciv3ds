#!/bin/bash
# Draws the client's screens on this PC into PNG files in tests/build/preview/,
# without a 3DS or devkitPro. See scripts/preview.sh --help. Needs what
# check.sh needs, plus libpng and Python with Pillow.
set -e
CALLER=$PWD
cd "$(dirname "$0")/.."
ROOT=$PWD; FC=$ROOT/freeciv; NB=$FC/build-native
[ -f "$NB/server/.libs/libfreeciv-srv.a" ] || { echo "No native Freeciv in $NB, see README.md" >&2; exit 1; }

OUT=$ROOT/tests/build/preview
OBJ=$OUT/obj; RUN=$OUT/run; SAVES=$RUN/sdmc:/3ds/freeciv/saves
rm -rf "$OBJ" "$RUN"; mkdir -p "$OBJ" "$SAVES"
# As in check.sh: the server runs as the user id game_loop.c's getuid() returns,
# and "sdmc:/..." has to be valid from the save folder.
chmod 777 "$SAVES"
ln -s "$RUN/sdmc:" "$SAVES/sdmc:"

python3 tests/preview/gen.py 3ds_port/gfx "$FC/data/themes/gui-sdl2/human/DejaVuSans.ttf" "$OBJ"

INC="-I$ROOT/tests/preview -I$OBJ -I$ROOT/3ds_port/source -I$NB -I$NB/gen_headers -I$FC/gen_headers/enums"
for d in . utility common common/aicore common/networking common/scriptcore server server/advisors \
         server/generator server/ruleset server/savegame server/scripting ai \
         dependencies/lua-5.5/src dependencies/tinycthread; do
  INC="$INC -I$FC/$d -I$NB/$d"
done
CC="gcc -g -O1 -Wall -Wno-format -Wno-unused-result -DHAVE_CONFIG_H -DFC3DS_TEST $INC"
$CC -Dfreeciv3ds_process_pending_actions=client_process_pending_actions \
    -c 3ds_port/source/game_loop.c -o "$OBJ/game_loop.o"
# Every drawing and UI file of the client, including ones added later.
for f in 3ds_port/source/{render*,ui_*,advice,map_anim,menu_scene,view,options,newgame,turns}.c tests/preview/{preview,showcase}.c \
         "$FC/server/sernet.c" "$FC/server/notify.c" "$FC/server/srv_main.c"; do
  $CC -c "$f" -o "$OBJ/$(basename "${f%.c}").o"
done
$CC -DGFX_DIR="\"$ROOT/3ds_port/gfx\"" -c tests/preview/soft2d.c -o "$OBJ/soft2d.o"
(cd "$NB/server" && ../libtool --silent --tag=CC --mode=link gcc -o "$OBJ/preview" "$OBJ"/*.o \
   ./libfreeciv-srv.la ../common/libfreeciv.la ../dependencies/cvercmp/libcvercmp.la -lpng -lm)

export FREECIV_DATA_PATH=$FC/data HOME=$RUN
export PREVIEW_OUT=$OUT PREVIEW_RUN_DIR=$SAVES PREVIEW_ROMFS=$ROOT/3ds_port/romfs
cd "$CALLER"
status=0
timeout 300 "$OBJ/preview" "$@" < /dev/null > "$OUT/preview.log" 2>&1 || status=$?
grep -aE '^(Usage|  --|turn [0-9]|.*\.png:|WARNING|preview:|showcase:|No isometric|                   )' \
     "$OUT/preview.log" || true
if [ $status -ne 0 ]; then
  tail -15 "$OUT/preview.log" >&2
  echo "preview failed ($status), full output: $OUT/preview.log" >&2
fi
exit $status
