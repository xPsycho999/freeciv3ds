#include "options.h"
#include "turns.h"

#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

// init_freeciv() changes the working directory, so the path is absolute.
// sdmc: is a device name, so it works from any directory.
#define OPTIONS_DIR  "sdmc:/3ds/freeciv"
#define OPTIONS_PATH OPTIONS_DIR "/options.txt"
#define OPTIONS_MAX  65536 // a bigger file isn't ours to rewrite
#define LINE_BUF     256   // longer lines are kept as they are, and not read

#define OPTIONS_DEFAULTS { .iso_view = true, .dpad_by_map = true, .anim_on = true, \
                           .tidy_autosaves = true, .mp_turns = 0, .mp_limit_s = 0, \
                           .mp_wait_s = 0, .mp_network = 0 }
static const Options DEFAULTS = OPTIONS_DEFAULTS;
Options g_options = OPTIONS_DEFAULTS;

// One entry for each boolean option in the file. A new option is one more entry here.
typedef struct {
    const char *key, *if_true, *if_false;
    size_t offset; // of its bool in Options
} OptionKey;
static const OptionKey KEYS[] = {
    { "view", "iso", "overhead", offsetof(Options, iso_view) },
    { "dpad", "map", "screen", offsetof(Options, dpad_by_map) },
    { "anim", "on", "off", offsetof(Options, anim_on) },
    { "autosaves", "last20", "all", offsetof(Options, tidy_autosaves) },
};
#define KEY_COUNT ((int)(sizeof(KEYS) / sizeof(KEYS[0])))

// One entry for each integer option in the file. Saved only when it differs
// from default or was already present, keeping older option files unchanged.
typedef struct {
    const char *key;
    size_t offset; // of its int in Options
    int def, min, max;
} IntOptionKey;
static const IntOptionKey INT_KEYS[] = {
    { "mp_turns",   offsetof(Options, mp_turns),   0, 0, 1 },
    { "mp_limit",   offsetof(Options, mp_limit_s), 0, 0, 600 },
    { "mp_wait",    offsetof(Options, mp_wait_s),  0, 0, 30 },
    { "mp_network", offsetof(Options, mp_network), 0, 0, 1 },
};
#define INT_KEY_COUNT ((int)(sizeof(INT_KEYS) / sizeof(INT_KEYS[0])))

// Reads a whole file. A missing file gives an empty buffer and true. False if
// the file exists but can't be read whole, so that save doesn't overwrite it.
static bool read_file(const char *path, char **out, long *len)
{
    *out = NULL;
    *len = 0;
    FILE *f = fopen(path, "rb");
    if (!f) {
        return errno == ENOENT;
    }
    char *buf = malloc(OPTIONS_MAX + 1); // one more byte shows a file that's too big
    size_t n = buf ? fread(buf, 1, OPTIONS_MAX + 1, f) : 0;
    bool ok = buf && !ferror(f) && n <= OPTIONS_MAX;
    fclose(f);
    if (!ok) {
        free(buf);
        return false;
    }
    *out = buf;
    *len = (long)n;
    return true;
}

// Trims spaces, tabs and a carriage return from both ends, in place.
static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    char *end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')) *--end = '\0';
    return s;
}

// Splits one line, without its newline, at the first '='. False if there is none.
static bool split_line(char *line, char **key, char **value)
{
    char *eq = strchr(line, '=');
    if (!eq) {
        return false;
    }
    *eq = '\0';
    *key = trim(line);
    *value = trim(eq + 1);
    return true;
}

// The line from p up to stop, read as a key=value line. Lines that are too
// long are not read, so they never count as one of KEYS.
static bool read_line(const char *p, const char *stop, char *line, size_t size)
{
    size_t n = stop - p;
    if (n >= size) {
        return false;
    }
    memcpy(line, p, n);
    line[n] = '\0';
    return true;
}

static const OptionKey *find_key(const char *key)
{
    for (int i = 0; i < KEY_COUNT; i++) {
        if (!strcmp(key, KEYS[i].key)) return &KEYS[i];
    }
    return NULL;
}

static int find_int_key(const char *key)
{
    for (int i = 0; i < INT_KEY_COUNT; i++) {
        if (!strcmp(key, INT_KEYS[i].key)) return i;
    }
    return -1;
}

static bool parse_int_value(const char *s, int min, int max, int *out)
{
    if (!s[0]) {
        return false;
    }
    errno = 0;
    char *end = NULL;
    long v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v < min || v > max) {
        return false;
    }
    *out = (int)v;
    return true;
}

static bool is_option_line(const char *p, const char *stop, bool *seen_int)
{
    char line[LINE_BUF];
    char *key, *value;
    if (!read_line(p, stop, line, sizeof(line)) || !split_line(line, &key, &value)) {
        return false;
    }
    if (find_key(key)) {
        return true;
    }
    int idx = find_int_key(key);
    if (idx >= 0) {
        if (seen_int) seen_int[idx] = true;
        return true;
    }
    return false;
}

void options_load_from(const char *path, Options *o)
{
    *o = DEFAULTS;
    char *buf;
    long len;
    if (!read_file(path, &buf, &len) || !buf) {
        return;
    }
    const char *p = buf, *end = buf + len;
    while (p < end) {
        const char *nl = memchr(p, '\n', end - p);
        const char *stop = nl ? nl : end;
        char line[LINE_BUF], *key, *value;
        if (read_line(p, stop, line, sizeof(line)) && split_line(line, &key, &value)) {
            const OptionKey *k = find_key(key);
            // An unknown value keeps what the lines before it said.
            if (k && !strcmp(value, k->if_true)) *(bool *)((char *)o + k->offset) = true;
            if (k && !strcmp(value, k->if_false)) *(bool *)((char *)o + k->offset) = false;
            int idx = find_int_key(key);
            if (idx >= 0) {
                const IntOptionKey *ik = &INT_KEYS[idx];
                int val;
                if (parse_int_value(value, ik->min, ik->max, &val)) {
                    *(int *)((char *)o + ik->offset) = val;
                }
            }
        }
        p = nl ? nl + 1 : end;
    }
    free(buf);
    TurnRules rules = {
        .alternate = o->mp_turns != 0,
        .limit_s = o->mp_limit_s,
        .wait_s = o->mp_wait_s,
    };
    turn_rules_check(&rules);
    o->mp_limit_s = rules.limit_s;
    o->mp_wait_s = rules.wait_s;
}

bool options_save_to(const char *path, const Options *o)
{
    char *buf;
    long len;
    if (!read_file(path, &buf, &len)) {
        return false;
    }
    FILE *f = fopen(path, "wb");
    if (!f) {
        free(buf);
        return false;
    }

    // Copy every line but the ones in KEYS/INT_KEYS. Unknown keys go out as they came in.
    bool ok = true;
    bool seen_int[INT_KEY_COUNT] = { false };
    const char *p = buf ? buf : "", *end = p + len;
    while (p < end) {
        const char *nl = memchr(p, '\n', end - p);
        const char *next = nl ? nl + 1 : end;
        if (!is_option_line(p, nl ? nl : end, seen_int)) {
            ok = ok && fwrite(p, 1, next - p, f) == (size_t)(next - p);
        }
        p = next;
    }

    // A last line without a newline must not run into the next one.
    if (ok && len > 0 && buf[len - 1] != '\n') {
        ok = fputc('\n', f) != EOF;
    }
    for (int i = 0; i < KEY_COUNT; i++) {
        bool on = *(const bool *)((const char *)o + KEYS[i].offset);
        ok = ok && fprintf(f, "%s=%s\n", KEYS[i].key, on ? KEYS[i].if_true : KEYS[i].if_false) > 0;
    }
    for (int i = 0; i < INT_KEY_COUNT; i++) {
        int val = *(const int *)((const char *)o + INT_KEYS[i].offset);
        if (val != INT_KEYS[i].def || seen_int[i]) {
            ok = ok && fprintf(f, "%s=%d\n", INT_KEYS[i].key, val) > 0;
        }
    }
    free(buf);
    return fclose(f) == 0 && ok;
}

void options_load(void)
{
    options_load_from(OPTIONS_PATH, &g_options);
}

bool options_save(void)
{
    // Saves made by init_freeciv() create these too. This runs before that
    // only in tests, and an existing folder is not an error.
    mkdir("sdmc:/3ds", 0777);
    mkdir(OPTIONS_DIR, 0777);
    return options_save_to(OPTIONS_PATH, &g_options);
}
