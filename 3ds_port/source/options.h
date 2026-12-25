#ifndef OPTIONS_H
#define OPTIONS_H

#include <stdbool.h>

// The player's settings, kept in sdmc:/3ds/freeciv/options.txt. The file has one
// key=value line for each option. Keys this build doesn't know are kept as they
// are when the file is saved, so that a newer build's settings survive.

typedef struct {
    bool iso_view;    // view=iso (the default) or view=overhead
    bool dpad_by_map; // dpad=map (the default) or dpad=screen, see view_dpad_to_map_dir()
    bool anim_on;     // anim=on (the default) or anim=off
    bool tidy_autosaves; // autosaves=last20 (the default) or autosaves=all, see saves_after_autosave()
    int  mp_turns;    // mp_turns=0 (together, default) or 1 (one by one)
    int  mp_limit_s;  // mp_limit=seconds for TurnRules.limit_s (0 = off, default)
    int  mp_wait_s;   // mp_wait=seconds for TurnRules.wait_s (0 = off, default)
    int  mp_network;  // mp_network=0 (Wi-Fi, default) or 1 (local wireless)
} Options;

extern Options g_options;

// Reads the file into g_options. A missing or broken file gives the defaults.
void options_load(void);
// Writes g_options to the file. Creates the folder if it is missing. Returns
// false if the file could not be written. A file that is too big to read whole
// is not overwritten.
bool options_save(void);

// The same for any path, without the folder. tests/test_client.c uses these.
void options_load_from(const char *path, Options *o);
bool options_save_to(const char *path, const Options *o);

#endif // OPTIONS_H
