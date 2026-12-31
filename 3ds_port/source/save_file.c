#include "save_file.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// Freeciv's own secfile_save(), see ENGINE_WRAPPED in the Makefile.
bool __real_secfile_save(const struct section_file *sf, const char *file, int level, enum fz_method method);

bool save_file_write(const struct section_file *sf, const char *file, int level, enum fz_method method)
{
    char temp[512];
    // Not a name that the load list shows, if the console is switched off meanwhile.
    if (snprintf(temp, sizeof(temp), "%s.tmp", file) >= (int)sizeof(temp)) {
        printf("The name of the save %s is too long\n", file);
        return false;
    }
    if (!__real_secfile_save(sf, temp, level, method)) {
        unlink(temp);
        return false;
    }
    // On the console rename() does not replace a file. Not remove(), which deletes
    // folders too.
    unlink(file);
    if (rename(temp, file) != 0) {
        // The older save can be gone, so the complete new one stays under its other name.
        printf("%s could not be renamed to %s: %s\n", temp, file, strerror(errno));
        return false;
    }
    return true;
}
