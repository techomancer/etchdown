/*
 * file.c - whole files (see ed_port.h): read one into memory; write one
 * safely, into a temporary file in the same directory that then takes
 * the name (rename), so a failed save never leaves half a model.
 */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <signal.h>
#include <dirent.h>
#include "port/ed_port.h"

#ifdef ED_NEED_DECLS
/* the system headers do not declare it (AIX 3.2: config/aix3.mk) */
extern int fsync(int fd);
#endif

static void say(char *err, size_t esz, const char *path, const char *why)
{
    if (err != NULL && esz > 0)
        ed_snprintf(err, esz, "%s: %s", ed_basename(path), why);
}

const char *ed_basename(const char *path)
{
    const char *p = strrchr(path, '/');

    return p != NULL ? p + 1 : path;
}

int ed_file_read(const char *path, char **data, size_t *len, char *err,
                 size_t esz)
{
    FILE *fp;
    char *buf = NULL;
    size_t n = 0, cap = 0, got;

    *data = NULL;
    *len = 0;
    fp = fopen(path, "rb");
    if (fp == NULL) {
        say(err, esz, path, strerror(errno));
        return 0;
    }
    for (;;) {
        if (cap - n < 4096) {
            cap = cap ? cap * 2 : 65536;
            buf = (char *)ed_realloc(buf, cap + 1);
        }
        got = fread(buf + n, 1, cap - n, fp);
        n += got;
        if (got == 0)
            break;
    }
    if (ferror(fp)) {
        say(err, esz, path, strerror(errno));
        fclose(fp);
        ed_free(buf);
        return 0;
    }
    fclose(fp);
    buf[n] = '\0';
    *data = buf;
    *len = n;
    return 1;
}

/* the directory part of path, with the trailing slash; "" for none */
static void dir_of(const char *path, char *out, size_t n)
{
    size_t k = (size_t)(ed_basename(path) - path);

    if (k >= n)
        k = n - 1;
    memcpy(out, path, k);
    out[k] = '\0';
}

static int put(FILE *fp, const void *data, size_t len)
{
    if (len > 0 && fwrite(data, 1, len, fp) != len)
        return 0;
    if (fflush(fp) != 0)
        return 0;
#ifndef ED_NO_FSYNC
    if (fsync(fileno(fp)) != 0)
        return 0;
#endif
    return 1;
}

int ed_file_write(const char *path, const void *data, size_t len,
                  char *err, size_t esz)
{
    char tmp[1024];
    struct stat st;
    FILE *fp;
    int keep_mode, e;

    dir_of(path, tmp, sizeof tmp);
    if (strlen(tmp) + 16 >= sizeof tmp) {
        say(err, esz, path, "the path is too long");
        return 0;
    }
    /* short: old file systems take 14 characters */
    ed_snprintf(tmp + strlen(tmp), 16, "#ed%ld#", (long)getpid() % 100000L);
    keep_mode = stat(path, &st) == 0;
    fp = fopen(tmp, "wb");
    if (fp == NULL) {
        /* a directory we can't write to, but the file we can: write the
           file itself */
        fp = fopen(path, "wb");
        if (fp == NULL) {
            say(err, esz, path, strerror(errno));
            return 0;
        }
        if (!put(fp, data, len)) {
            e = errno;
            fclose(fp);
            say(err, esz, path, strerror(e));
            return 0;
        }
        if (fclose(fp) != 0) {
            say(err, esz, path, strerror(errno));
            return 0;
        }
        return 1;
    }
    if (!put(fp, data, len)) {
        e = errno;
        fclose(fp);
        remove(tmp);
        say(err, esz, path, strerror(e));
        return 0;
    }
    if (fclose(fp) != 0) {
        e = errno;
        remove(tmp);
        say(err, esz, path, strerror(e));
        return 0;
    }
    if (keep_mode)
        chmod(tmp, st.st_mode & 07777);
    if (rename(tmp, path) != 0) {
        e = errno;
        remove(tmp);
        say(err, esz, path, strerror(e));
        return 0;
    }
    return 1;
}

int ed_file_exists(const char *path)
{
    struct stat st;

    return stat(path, &st) == 0;
}

long ed_name_max(const char *path)
{
    char dir[1024];
    long n;

    dir_of(path, dir, sizeof dir);
    if (dir[0] == '\0')
        ed_strlcpy(dir, ".", sizeof dir);
    errno = 0;
    n = pathconf(dir, _PC_NAME_MAX);
    return n > 0 ? n : -1;
}

/* ---- folders and processes (the autosave) --------------------------- */

int ed_dir_make(const char *path)
{
    struct stat st;

    if (stat(path, &st) == 0)
        return S_ISDIR(st.st_mode) ? 1 : 0;
    return mkdir(path, 0700) == 0;
}

int ed_dir_scan(const char *dir, void (*fn)(void *ctx, const char *name),
                void *ctx)
{
    DIR *d = opendir(dir);
    struct dirent *e;

    if (d == NULL)
        return 0;
    while ((e = readdir(d)) != NULL)
        fn(ctx, e->d_name);
    closedir(d);
    return 1;
}

long ed_file_mtime(const char *path)
{
    struct stat st;

    return stat(path, &st) == 0 ? (long)st.st_mtime : -1L;
}

long ed_pid(void)
{
    return (long)getpid();
}

int ed_pid_alive(long pid)
{
    if (pid <= 0)
        return 0;
    return kill((pid_t)pid, 0) == 0 || errno == EPERM;
}
