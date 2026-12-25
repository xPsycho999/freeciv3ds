#ifndef SAVE_LIST_H
#define SAVE_LIST_H

#include "game_loop.h"

// The saves for the load screen, read on a thread of their own: with hundreds of
// autosaves the SD card takes long enough to stop the menu. Main thread only.

// Starts reading. The list of the last time is gone.
void save_list_start(void);

// The saves, newest first, or NULL while they are still being read.
const SaveFile *save_list_get(int *count);

// Waits until nothing reads any more. Needed before a game starts, because
// saving in a game uses get_save_files() too, and before HOME or the end.
void save_list_wait(void);

#endif // SAVE_LIST_H
