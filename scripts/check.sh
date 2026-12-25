#!/bin/bash
# Test the client's game logic on this PC: compiles 3ds_port/source/game_loop.c
# against a native Freeciv and plays short games through it. Takes about a
# minute, needs no devkitPro. Exits non-zero if a check fails.
# Needs the patched freeciv/ clone and its build-native/ (see README.md).
set -e
cd "$(dirname "$0")/.."
ROOT=$PWD; FC=$ROOT/freeciv; NB=$FC/build-native
[ -f "$NB/server/.libs/libfreeciv-srv.a" ] || { echo "No native Freeciv in $NB, see README.md" >&2; exit 1; }

OUT=$ROOT/tests/build
rm -rf "$OUT"; mkdir -p "$OUT/sdmc:/3ds/freeciv/saves"
# The client changes into its save folder; keep "sdmc:/..." valid from there.
# As root, Freeciv runs as the user id game_loop.c's getuid() stub returns.
chmod 777 "$OUT/sdmc:/3ds/freeciv/saves"
ln -s "$OUT/sdmc:" "$OUT/sdmc:/3ds/freeciv/saves/sdmc:"

INC="-I$ROOT/tests -I$ROOT/3ds_port/source -I$NB -I$NB/gen_headers -I$FC/gen_headers/enums"
for d in . utility common common/aicore common/networking common/scriptcore server server/advisors \
         server/generator server/ruleset server/savegame server/scripting ai \
         dependencies/lua-5.5/src dependencies/tinycthread; do
  INC="$INC -I$FC/$d -I$NB/$d"
done
CC="gcc -g -O1 -Wall -Wno-format -Wno-unused-result -DHAVE_CONFIG_H -DFC3DS_TEST $INC"
$CC -Werror=frame-larger-than=8192 -Dfreeciv3ds_process_pending_actions=client_process_pending_actions \
    -c 3ds_port/source/game_loop.c -o "$OUT/game_loop.o"
$CC -Werror=frame-larger-than=8192 -c 3ds_port/source/advice.c -o "$OUT/advice.o"
$CC tests/test_view.c 3ds_port/source/view.c -o "$OUT/test_view"
gcc -g -O1 -Wall -Itests -I3ds_port/source tests/test_save_job.c 3ds_port/source/save_job.c -o "$OUT/test_save_job"
gcc -g -O1 -Wall -Itests/preview -I3ds_port/source tests/test_map_anim.c 3ds_port/source/map_anim.c \
    3ds_port/source/ui_anim.c 3ds_port/source/view.c -o "$OUT/test_map_anim"
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -I3ds_port/source tests/test_turns.c 3ds_port/source/turns.c -o "$OUT/test_turns"
gcc -g -O1 -Wall -Wextra -Werror=frame-larger-than=8192 -fsanitize=address,undefined -I3ds_port/source tests/test_net_dgram.c \
    3ds_port/source/net_dgram.c -o "$OUT/test_net_dgram"
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -I3ds_port/source tests/test_net_link.c \
    3ds_port/source/net_link.c 3ds_port/source/net_dgram.c -o "$OUT/test_net_link"
gcc -g -O1 -Wall -Wextra -Werror=frame-larger-than=8192 -fsanitize=address,undefined -I3ds_port/source \
    tests/test_net_link_radio.c 3ds_port/source/net_link.c 3ds_port/source/net_dgram.c -o "$OUT/test_net_link_radio"
gcc -g -O1 -Wall -I3ds_port/source tests/test_perf.c 3ds_port/source/perf_log.c -o "$OUT/test_perf"
gcc -g -O1 -Wall -Wno-unused-result -Itests/preview -I3ds_port/source tests/test_ui_map.c \
    3ds_port/source/map_anim.c 3ds_port/source/ui_map.c tests/stub_hotseat.c tests/stub_advice.c 3ds_port/source/ui_anim.c 3ds_port/source/view.c -o "$OUT/test_ui_map"
gcc -g -O1 -Wall -Wno-unused-result -Itests/preview -I3ds_port/source tests/test_unit_menu.c \
    3ds_port/source/map_anim.c 3ds_port/source/ui_map.c 3ds_port/source/ui_city.c 3ds_port/source/ui_panels.c \
    3ds_port/source/ui_spaceship.c tests/stub_treaty.c tests/stub_hotseat.c tests/stub_advice.c 3ds_port/source/ui_anim.c 3ds_port/source/view.c -o "$OUT/test_unit_menu"
gcc -g -O1 -Wall -Wno-unused-result -Itests/preview -I3ds_port/source tests/test_newgame.c \
    3ds_port/source/ui_menu.c tests/stub_lobby.c 3ds_port/source/ui_anim.c 3ds_port/source/newgame.c -o "$OUT/test_newgame"
gcc -g -O1 -Wall -Wno-unused-result -Itests/preview -I3ds_port/source tests/test_lobby.c \
    3ds_port/source/ui_menu.c 3ds_port/source/ui_lobby.c 3ds_port/source/ui_anim.c \
    3ds_port/source/newgame.c 3ds_port/source/turns.c 3ds_port/source/options.c -o "$OUT/test_lobby"
gcc -g -O1 -Wall -Wno-unused-result -Itests/preview -I3ds_port/source tests/test_scores.c \
    3ds_port/source/map_anim.c 3ds_port/source/ui_map.c 3ds_port/source/ui_city.c 3ds_port/source/ui_panels.c \
    3ds_port/source/ui_spaceship.c tests/stub_treaty.c tests/stub_hotseat.c tests/stub_advice.c 3ds_port/source/ui_anim.c 3ds_port/source/view.c -o "$OUT/test_scores"
gcc -g -O1 -Wall -Wno-unused-result -Itests/preview -I3ds_port/source tests/test_city_ui.c \
    3ds_port/source/ui_city.c 3ds_port/source/view.c -o "$OUT/test_city_ui"
gcc -g -O1 -Wall -Wno-unused-result -Itests/preview -I3ds_port/source tests/test_spaceship.c \
    3ds_port/source/map_anim.c 3ds_port/source/ui_map.c 3ds_port/source/ui_city.c 3ds_port/source/ui_panels.c \
    3ds_port/source/ui_spaceship.c tests/stub_treaty.c tests/stub_hotseat.c tests/stub_advice.c 3ds_port/source/ui_anim.c 3ds_port/source/view.c -o "$OUT/test_spaceship"
gcc -g -O1 -Wall -Wno-unused-result -Itests/preview -I3ds_port/source tests/test_hotseat_ui.c \
    3ds_port/source/ui_hotseat.c -o "$OUT/test_hotseat_ui"
gcc -g -O1 -Wall -Wno-unused-result -Itests/preview -I3ds_port/source tests/test_advice_ui.c \
    3ds_port/source/ui_advice.c 3ds_port/source/ui_anim.c -o "$OUT/test_advice_ui"
gcc -g -O1 -Wall -Wno-unused-result -Itests/preview -I3ds_port/source tests/test_treaty_ui.c \
    3ds_port/source/ui_treaty.c -o "$OUT/test_treaty_ui"
python3 tests/preview/gen.py 3ds_port/gfx "$FC/data/themes/gui-sdl2/human/DejaVuSans.ttf" "$OUT"
gcc -g -O1 -Wall -Wno-unused-result -Itests/preview -I"$OUT" -I3ds_port/source tests/test_anim.c \
    3ds_port/source/ui_anim.c 3ds_port/source/menu_scene.c 3ds_port/source/ui_menu.c tests/stub_lobby.c \
    3ds_port/source/newgame.c 3ds_port/source/options.c 3ds_port/source/turns.c 3ds_port/source/view.c \
    3ds_port/source/render.c 3ds_port/source/render_city.c 3ds_port/source/render_spaceship.c \
    3ds_port/source/render_treaty.c \
    3ds_port/source/render_iso.c 3ds_port/source/render_iso_terrain.c \
    3ds_port/source/render_iso_objects.c 3ds_port/source/render_anim.c 3ds_port/source/map_anim.c -lm -o "$OUT/test_anim"
$CC -c 3ds_port/source/view.c -o "$OUT/view.o"
$CC -c 3ds_port/source/options.c -o "$OUT/options.o"
$CC -c 3ds_port/source/turns.c -o "$OUT/turns.o"
$CC -c 3ds_port/source/newgame.c -o "$OUT/newgame.o"
$CC -c tests/test_client.c -o "$OUT/test_client.o"
$CC -c tests/test_remote.c -o "$OUT/test_remote.o"
for f in remote host guest multiplayer net_link net_dgram turns; do
  $CC -Werror=frame-larger-than=8192 -c "3ds_port/source/$f.c" -o "$OUT/$f.o"
done
GUEST_WRAPPED=$(sed -n 's/^REMOTE_CALL(\(.*\))$/-Wl,--wrap=\1/p' 3ds_port/source/remote_calls.h)
# These replace the library's copies, which were built without the hooks.
$CC -c "$FC/server/sernet.c" -o "$OUT/sernet.o"
$CC -c "$FC/server/notify.c" -o "$OUT/notify.o"
$CC -c "$FC/server/unittools.c" -o "$OUT/unittools.o"
$CC -c "$FC/server/unithand.c" -o "$OUT/unithand.o"
$CC -c "$FC/server/srv_main.c" -o "$OUT/srv_main.o"
# libtool adds whatever libraries this machine's Freeciv was configured with.
(cd "$NB/server" && ../libtool --silent --tag=CC --mode=link gcc -o "$OUT/test_client" $GUEST_WRAPPED "$OUT"/*.o \
   ./libfreeciv-srv.la ../common/libfreeciv.la ../dependencies/cvercmp/libcvercmp.la -lm)

# The same data as on the console, with the core nations only.
mkdir "$OUT/data"
(cd "$FC/data" && cp -r classic default nation override *.serv "$OUT/data/")
python3 scripts/trim_nations.py "$OUT/data"
export FREECIV_DATA_PATH=$OUT/data HOME=$OUT
status=0
echo "== view: $("$OUT/test_view" | tail -3 | tr '\n' ' ')"
"$OUT/test_view" > /dev/null || status=1
echo "== map anim: $("$OUT/test_map_anim" | tail -3 | tr '\n' ' ')"
"$OUT/test_map_anim" > /dev/null || status=1
echo "== perf log: $("$OUT/test_perf" "$OUT" | tail -3 | tr '\n' ' ')"
"$OUT/test_perf" "$OUT" > /dev/null || status=1
echo "== save job: $("$OUT/test_save_job" | tail -3 | tr '\n' ' ')"
"$OUT/test_save_job" > /dev/null || status=1
echo "== map input: $("$OUT/test_ui_map" | tail -3 | tr '\n' ' ')"
"$OUT/test_ui_map" > /dev/null || status=1
echo "== unit menu: $("$OUT/test_unit_menu" | tail -3 | tr '\n' ' ')"
"$OUT/test_unit_menu" > /dev/null || status=1
echo "== new game: $("$OUT/test_newgame" | tail -3 | tr '\n' ' ')"
"$OUT/test_newgame" > /dev/null || status=1
echo "== lobby: $("$OUT/test_lobby" | tail -3 | tr '\n' ' ')"
"$OUT/test_lobby" > /dev/null || status=1
echo "== scores: $("$OUT/test_scores" | tail -3 | tr '\n' ' ')"
"$OUT/test_scores" > /dev/null || status=1
echo "== anim: $("$OUT/test_anim" | tail -3 | tr '\n' ' ')"
"$OUT/test_anim" > /dev/null || status=1
echo "== city ui: $("$OUT/test_city_ui" | tail -3 | tr '\n' ' ')"
"$OUT/test_city_ui" > /dev/null || status=1
echo "== spaceship: $("$OUT/test_spaceship" | tail -3 | tr '\n' ' ')"
"$OUT/test_spaceship" > /dev/null || status=1
echo "== turns: $("$OUT/test_turns" 2>&1 | tail -3 | tr '\n' ' ')"
"$OUT/test_turns" > /dev/null 2>&1 || status=1
echo "== net dgram: $("$OUT/test_net_dgram" 2>&1 | tail -1)"
"$OUT/test_net_dgram" > /dev/null 2>&1 || status=1
echo "== net link: $("$OUT/test_net_link" 2>&1 | tail -3 | tr '\n' ' ')"
"$OUT/test_net_link" > /dev/null 2>&1 || status=1
echo "== net link radio: $("$OUT/test_net_link_radio" 2>&1 | tail -1)"
"$OUT/test_net_link_radio" > /dev/null 2>&1 || status=1
echo "== hotseat ui: $("$OUT/test_hotseat_ui" | tail -3 | tr '\n' ' ')"
"$OUT/test_hotseat_ui" > /dev/null || status=1
echo "== advice ui: $("$OUT/test_advice_ui" | tail -3 | tr '\n' ' ')"
"$OUT/test_advice_ui" > /dev/null || status=1
echo "== treaty ui: $("$OUT/test_treaty_ui" | tail -3 | tr '\n' ' ')"
"$OUT/test_treaty_ui" > /dev/null || status=1
run() { # <name> <serv file> <turns> [mode]
  # The 3DS build only has gzip. rulesetdir resets this, so set it afterwards.
  sed 's/^start$/set compresstype LIBZ\nstart/' "3ds_port/romfs/$2" > "$OUT/$1.serv"
  (cd "$OUT/sdmc:/3ds/freeciv/saves" && timeout 60 "$OUT/test_client" "$OUT/$1.serv" "$3" ${4:+"$4"} \
     < /dev/null > "$OUT/$1.log" 2>&1) || { status=1; tail -5 "$OUT/$1.log"; }
  echo "== $1: $(grep -aE '^(OK|FAILED|FAIL) ?|: .* checks' "$OUT/$1.log" | tr '\n' ' ')"
}
run dev-game dev.serv 25
run new-game start.serv 12
run newgame-custom start.serv 3 newgame
export FC3DS_ROOT=$ROOT
run again start.serv 0 again
run hotseat start.serv 0 hotseat
run advice start.serv 0 advice
run remote start.serv 0 remote
run end-win dev.serv 5 end-win
run end-lose dev.serv 5 end-lose
run spaceship-win dev.serv 5 spaceship-win
run spaceship-ai-win dev.serv 5 spaceship-ai-win
sed 's/^set aifill 2/set aifill 3/' 3ds_port/romfs/dev.serv > "$OUT/dev3.serv"
sed 's/^start$/set compresstype LIBZ\nstart/' "$OUT/dev3.serv" > "$OUT/end-defeat.serv"
(cd "$OUT/sdmc:/3ds/freeciv/saves" && timeout 60 "$OUT/test_client" "$OUT/end-defeat.serv" 5 end-defeat \
   < /dev/null > "$OUT/end-defeat.log" 2>&1) || { status=1; tail -5 "$OUT/end-defeat.log"; }
echo "== end-defeat: $(grep -aE '^(OK|FAILED|FAIL) ?|: .* checks' "$OUT/end-defeat.log" | tr '\n' ' ')"
echo "Full output: tests/build/*.log"
exit $status
