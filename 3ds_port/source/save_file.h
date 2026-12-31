#ifndef SAVE_FILE_H
#define SAVE_FILE_H

#include <stdbool.h>

#include "fc_config.h"
#include "ioz.h"
#include "registry.h"

// Writes a save next to its place, and puts it there when it is complete. So if the
// SD card is full, an older save of the same name stays, and no broken file is left.
// Any thread. Returns false if the save could not be written.
bool save_file_write(const struct section_file *sf, const char *file, int level, enum fz_method method);

#endif // SAVE_FILE_H
