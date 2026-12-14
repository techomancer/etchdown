/*
 * autosave.c - the autosave file (see autosave.h).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port/ed_port.h"
#include "io/etd.h"
#include "io/autosave.h"

#define AS_HEAD "# EtchDown autosave\n# file "

int ed_as_dir(char *buf, size_t n)
{
    const char *h = getenv("HOME");

    if (h == NULL || h[0] == '\0' || strlen(h) + 12 >= n)
        return 0;
    ed_snprintf(buf, n, "%s/.etchdown", h);
    return ed_dir_make(buf);
}

void ed_as_file(const char *dir, long pid, char *buf, size_t n)
{
    ed_snprintf(buf, n, "%s/a%ld.etd", dir, pid);
}

int ed_as_write(ed_model *m, const ed_camera *cam, const char *path,
                const char *file, char *err, size_t esz)
{
    ed_sbuf b;
    int ok;

    ed_sb_init(&b);
    ed_sb_add(&b, AS_HEAD);
    ed_sb_add(&b, path);
    ed_sb_add(&b, "\n");
    ed_etd_write(m, cam, &b);
    ok = ed_file_write(file, b.s, b.n, err, esz);
    ed_sb_free(&b);
    return ok;
}

/* "a<pid>.etd": the pid, else 0 */
static long pid_of(const char *name)
{
    long pid = 0;
    const char *p = name + 1;

    if (name[0] != 'a' || *p < '0' || *p > '9')
        return 0;
    while (*p >= '0' && *p <= '9' && pid < 100000000L)
        pid = pid * 10 + (*p++ - '0');
    return strcmp(p, ".etd") == 0 ? pid : 0;
}

/* the model's file from the head of an autosave: 0 not one */
static int read_head(const char *file, char *path, size_t n)
{
    char line[1100];
    FILE *fp = fopen(file, "r");
    size_t k = strlen(AS_HEAD), l;
    int ok = 0;

    if (fp == NULL)
        return 0;
    if (fgets(line, sizeof line, fp) != NULL &&
        strncmp(line, AS_HEAD, strlen(line)) == 0 &&
        fgets(line + strlen(line), (int)(sizeof line - strlen(line)), fp)
        != NULL && strncmp(line, AS_HEAD, k) == 0) {
        l = strlen(line);
        if (l > 0 && line[l - 1] == '\n')
            line[--l] = '\0';
        ed_strlcpy(path, line + k, n);
        ok = 1;
    }
    fclose(fp);
    return ok;
}

typedef struct {
    const char *dir;
    ed_asfound *f;
    int         any;
} scan;

static void look(void *ctx, const char *name)
{
    scan *s = (scan *)ctx;
    char file[1024], path[1024];
    long pid = pid_of(name), t;

    if (pid == 0 || pid == ed_pid() || ed_pid_alive(pid))
        return;
    ed_as_file(s->dir, pid, file, sizeof file);
    t = ed_file_mtime(file);
    if (t < 0 || (s->any && t <= s->f->when) ||
        !read_head(file, path, sizeof path))
        return;
    ed_strlcpy(s->f->file, file, sizeof s->f->file);
    ed_strlcpy(s->f->path, path, sizeof s->f->path);
    s->f->when = t;
    s->any = 1;
}

int ed_as_find(const char *dir, ed_asfound *f)
{
    scan s;

    s.dir = dir;
    s.f = f;
    s.any = 0;
    ed_dir_scan(dir, look, &s);
    return s.any;
}
