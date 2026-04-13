/*
 * Atomic file-based IPC (implementation).
 *
 * Write path:  open temp → write → close → rename to final
 * Read path:   fopen final → skip line 1 → parse line 2 → fclose
 */

#include "file_io.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>

/* ═══════════════════════════════════════════════════════
 *  Create IPC directories (called once at startup)
 * ═══════════════════════════════════════════════════════ */

static int ensure_dir(const char *path)
{
    struct stat st;
    if (stat(path, &st) == 0 && S_ISDIR(st.st_mode))
        return 0;
    return mkdir(path, 0755);
}

int file_io_create_dirs(void)
{
    const char *dirs[] = {
        SHM_BASE,
        DIR_AI_PRES,
        DIR_AI_TEMP,
        DIR_DI_FLOAT,
        DIR_DO_RELAYS,
        DIR_DO_VALVES,
    };
    int n = (int)(sizeof(dirs) / sizeof(dirs[0]));

    for (int i = 0; i < n; i++) {
        if (ensure_dir(dirs[i]) < 0) {
            perror(dirs[i]);
            return -1;
        }
    }
    return 0;
}

/* ═══════════════════════════════════════════════════════
 *  Write functions — temp file + atomic rename
 * ═══════════════════════════════════════════════════════ */

int file_write_float(const char *file_path, const char *temp_path,
                     time_t timestamp, double value)
{
    int fd = open(temp_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;

    char buf[64];
    int len = snprintf(buf, sizeof(buf), "%ld\n%.6f\n",
                       (long)timestamp, value);

    if (write(fd, buf, len) != len) {
        close(fd);
        unlink(temp_path);
        return -1;
    }

    close(fd);
    return rename(temp_path, file_path) == 0 ? 0 : -1;
}

int file_write_short(const char *file_path, const char *temp_path,
                     time_t timestamp, int16_t value)
{
    int fd = open(temp_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;

    char buf[64];
    int len = snprintf(buf, sizeof(buf), "%ld\n%d\n",
                       (long)timestamp, value);

    if (write(fd, buf, len) != len) {
        close(fd);
        unlink(temp_path);
        return -1;
    }

    close(fd);
    return rename(temp_path, file_path) == 0 ? 0 : -1;
}

/* ═══════════════════════════════════════════════════════
 *  Read functions — open, skip timestamp, parse value
 * ═══════════════════════════════════════════════════════ */

int file_read_float(const char *file_path, double *value)
{
    FILE *f = fopen(file_path, "r");
    if (!f) {
        if (errno == ENOENT)
            return 0;        /* file not found — writer hasn't started */
        return -1;
    }

    char line[64];

    /* Line 1: timestamp — skip */
    if (!fgets(line, sizeof(line), f)) { fclose(f); return -1; }

    /* Line 2: value */
    if (!fgets(line, sizeof(line), f)) { fclose(f); return -1; }

    fclose(f);
    *value = strtod(line, NULL);
    return 1;
}

int file_read_short(const char *file_path, int16_t *value)
{
    FILE *f = fopen(file_path, "r");
    if (!f) {
        if (errno == ENOENT)
            return 0;        /* file not found — writer hasn't started */
        return -1;
    }

    char line[64];

    /* Line 1: timestamp — skip */
    if (!fgets(line, sizeof(line), f)) { fclose(f); return -1; }

    /* Line 2: value */
    if (!fgets(line, sizeof(line), f)) { fclose(f); return -1; }

    fclose(f);
    *value = (int16_t)atoi(line);
    return 1;
}
