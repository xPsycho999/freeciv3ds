#include "multiplayer.h"

// Follows with the guest side.
MpState mp_state(void) { return MP_OFF; }
const char *mp_error(void) { return ""; }
const MpLobby *mp_lobby(void) { static MpLobby lobby; return &lobby; }
bool mp_host(MpNetwork network) { (void)network; return false; }
bool mp_search(MpNetwork network) { (void)network; return false; }
int mp_hosts(NetHost *out, int max) { (void)out; (void)max; return 0; }
bool mp_join(const NetHost *host) { (void)host; return false; }
bool mp_join_address(const char *ip) { (void)ip; return false; }
void mp_leave(void) {}
void mp_set_nation(int nation) { (void)nation; }
void mp_set_ready(bool ready) { (void)ready; }
void mp_set_game(const NewGameConfig *game, const TurnRules *rules) { (void)game; (void)rules; }
void mp_set_save(const char *filename) { (void)filename; }
bool mp_can_start(void) { return false; }
bool mp_start(void) { return false; }
void mp_poll(uint32_t now_ms) { (void)now_ms; }
