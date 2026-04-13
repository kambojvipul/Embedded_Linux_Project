/*
 * Atomic file-based IPC — write via temp+rename, read latest value.
 *
 * File format (two lines, plain text):
 *   Line 1: timestamp in integer seconds since epoch
 *   Line 2: value (float %.6f or short integer)
 *
 * All files live in /run/ (tmpfs, RAM-backed, wiped on reboot).
 */

#ifndef FILE_IO_H
#define FILE_IO_H

#include <stdint.h>
#include <time.h>

/* Base project folder for all IPC files */
#define SHM_BASE     "/run/water_project"

/* Subfolder paths — one per signal group */
#define DIR_AI_PRES    SHM_BASE "/ai_pres"
#define DIR_AI_TEMP    SHM_BASE "/ai_temp"
#define DIR_DI_FLOAT   SHM_BASE "/di_float"
#define DIR_DO_RELAYS  SHM_BASE "/do_relays"
#define DIR_DO_VALVES  SHM_BASE "/do_valves"

/*
 * Creates all IPC directories under SHM_BASE if they don't exist.
 * Returns 0 on success, -1 if any mkdir fails.
 */
int file_io_create_dirs(void);

/*
 * Writes a float value atomically:
 *   1. Write "<timestamp>\n<value>\n" to temp_path
 *   2. Atomic rename temp_path → file_path
 *
 * Returns 0 on success, -1 on error.
 */
int file_write_float(const char *file_path, const char *temp_path,
                     time_t timestamp, double value);

/*
 * Writes a short value atomically:
 *   1. Write "<timestamp>\n<value>\n" to temp_path
 *   2. Atomic rename temp_path → file_path
 *
 * Returns 0 on success, -1 on error.
 */
int file_write_short(const char *file_path, const char *temp_path,
                     time_t timestamp, int16_t value);

/*
 * Reads a float value from file_path.
 * Skips the timestamp line — only parses the value.
 *
 * Returns:  1 = success (*value is set)
 *           0 = file does not exist (not an error)
 *          -1 = open/read/parse error
 */
int file_read_float(const char *file_path, double *value);

/*
 * Reads a short value from file_path.
 * Skips the timestamp line — only parses the value.
 *
 * Returns:  1 = success (*value is set)
 *           0 = file does not exist (not an error)
 *          -1 = open/read/parse error
 */
int file_read_short(const char *file_path, int16_t *value);

#endif /* FILE_IO_H */
