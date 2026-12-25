#ifndef TEST_REMOTE_H
#define TEST_REMOTE_H

#include <stdbool.h>

// A game of two consoles, as two programs on this PC. For test_client.c, mode "remote".

// Splits the program. The guest never comes back. The host returns after the lobby, with
// the script for the engine.
const char *remote_test_lobby(const char *base_script);
// Called at each park of the engine. Returns when the engine has something to do, with
// true if the turn ends. Ends the program after the last check.
bool remote_test_parked(void (*process_orders)(void));

#endif // TEST_REMOTE_H
