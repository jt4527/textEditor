/* recent.c -- The list of recently opened files, kept between sessions */

#include "kilo.h"

/* Absolute paths, most recent first, stored one per line in
   $XDG_STATE_HOME/kilo/recent-files (~/.local/state/kilo/recent-files by
   default). Turn off with "recent-files = no". */

#define RECENT_MAX 50

static char *recent[RECENT_MAX];
static int nrecent = 0;
static int loaded = 0;

/* Path of a file in kilo's state folder (malloc'd), or NULL if there is
   no home folder. With create set, also make the folders leading to it. */
char *editorStatePath(const char *name, int create) {
    const char *state = getenv("XDG_STATE_HOME");
    const char *home = getenv("HOME");
    char dir[PATH_MAX];
    if (state && *state) {
        snprintf(dir, sizeof(dir), "%s/kilo", state);
    } else if (home && *home) {
        snprintf(dir, sizeof(dir), "%s/.local/state/kilo", home);
    } else {
        return NULL;
    }
    if (create) {
        /* mkdir -p, one level at a time */
        for (char *p = dir + 1; *p; p++) {
            if (*p != '/') continue;
            *p = '\0';
            mkdir(dir, 0700);
            *p = '/';
        }
        mkdir(dir, 0700);
    }
    char *path = malloc(strlen(dir) + strlen(name) + 2);
    sprintf(path, "%s/%s", dir, name);
    return path;
}

static char *recentPath(int create) {
    return editorStatePath("recent-files", create);
}

static void recentLoad(void) {
    if (loaded) return;
    loaded = 1;
    char *path = recentPath(0);
    if (!path) return;
    FILE *fp = fopen(path, "r");
    free(path);
    if (!fp) return;
    char *line = NULL;
    size_t cap = 0;
    ssize_t len;
    while (nrecent < RECENT_MAX && (len = getline(&line, &cap, fp)) != -1) {
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (len > 0 && line[0] == '/') recent[nrecent++] = strdup(line);
    }
    free(line);
    fclose(fp);
}

static void recentSave(void) {
    char *path = recentPath(1);
    if (!path) return;
    size_t total = 0;
    for (int i = 0; i < nrecent; i++) total += strlen(recent[i]) + 1;
    char *buf = malloc(total + 1);
    char *p = buf;
    for (int i = 0; i < nrecent; i++) {
        size_t l = strlen(recent[i]);
        memcpy(p, recent[i], l);
        p += l;
        *p++ = '\n';
    }
    editorWriteFileAtomic(path, buf, (int)total, 0600);
    free(buf);
    free(path);
}

/* Put a file at the top of the list (it must exist, so its full path can
   be worked out). */
void editorRecentAdd(const char *filename) {
    if (!E.recent_files || !filename) return;
    char full[PATH_MAX];
    if (realpath(filename, full) == NULL) return;
    recentLoad();

    int found = -1;
    for (int i = 0; i < nrecent; i++) {
        if (!strcmp(recent[i], full)) { found = i; break; }
    }
    if (found == 0) return; /* already first: nothing to write */

    char *entry;
    if (found > 0) {
        entry = recent[found];
        memmove(&recent[1], &recent[0], sizeof(char *) * found);
    } else {
        if (nrecent == RECENT_MAX) free(recent[--nrecent]);
        entry = strdup(full);
        memmove(&recent[1], &recent[0], sizeof(char *) * nrecent);
        nrecent++;
    }
    recent[0] = entry;
    recentSave();
}

/* The list, most recent first. Files that no longer exist are skipped by
   the picker, not removed, in case they are on a drive that comes back. */
int editorRecentFiles(char ***list) {
    if (!E.recent_files) {
        *list = NULL;
        return 0;
    }
    recentLoad();
    *list = recent;
    return nrecent;
}

/*** save place: where the cursor was in each file ***/

/* "line column path" per file, most recent first, in the same folder as
   the recent-files list. Turn off with "save-place = no". */

#define PLACES_MAX 300

struct place { char *path; int cy, cx; };
static struct place places[PLACES_MAX];
static int nplaces = 0;
static int places_loaded = 0;

static char *placesPath(int create) {
    char *recent_path = recentPath(create);
    if (!recent_path) return NULL;
    char *slash = strrchr(recent_path, '/');
    char *path = malloc((slash - recent_path) + strlen("/places") + 1);
    sprintf(path, "%.*s/places", (int)(slash - recent_path), recent_path);
    free(recent_path);
    return path;
}

static void placesLoad(void) {
    if (places_loaded) return;
    places_loaded = 1;
    char *path = placesPath(0);
    if (!path) return;
    FILE *fp = fopen(path, "r");
    free(path);
    if (!fp) return;
    char *line = NULL;
    size_t cap = 0;
    while (nplaces < PLACES_MAX && getline(&line, &cap, fp) != -1) {
        int cy, cx, n = 0;
        if (sscanf(line, "%d %d %n", &cy, &cx, &n) < 2 || line[n] != '/') continue;
        line[strcspn(line, "\r\n")] = '\0';
        places[nplaces].path = strdup(line + n);
        places[nplaces].cy = cy;
        places[nplaces].cx = cx;
        nplaces++;
    }
    free(line);
    fclose(fp);
}

/* Remember where the cursor is in this buffer's file. */
void editorPlaceRemember(struct editorBuffer *b) {
    if (!E.save_place || !b->filename) return;
    char full[PATH_MAX];
    if (realpath(b->filename, full) == NULL) return;
    placesLoad();

    int found = -1;
    for (int i = 0; i < nplaces; i++)
        if (!strcmp(places[i].path, full)) { found = i; break; }
    struct place p;
    if (found >= 0) {
        p = places[found];
        memmove(&places[1], &places[0], sizeof(struct place) * found);
    } else {
        if (nplaces == PLACES_MAX) free(places[--nplaces].path);
        memmove(&places[1], &places[0], sizeof(struct place) * nplaces);
        nplaces++;
        p.path = strdup(full);
    }
    p.cy = b->cy;
    p.cx = b->cx;
    places[0] = p;

    char *path = placesPath(1);
    if (!path) return;
    struct abuf ab = ABUF_INIT;
    for (int i = 0; i < nplaces; i++) {
        char num[32];
        int n = snprintf(num, sizeof(num), "%d %d ", places[i].cy, places[i].cx);
        abAppend(&ab, num, n);
        abAppend(&ab, places[i].path, strlen(places[i].path));
        abAppend(&ab, "\n", 1);
    }
    editorWriteFileAtomic(path, ab.b ? ab.b : "", ab.len, 0600);
    abFree(&ab);
    free(path);
}

/* Put the cursor back where it was when this file was last left. */
void editorPlaceRestore(void) {
    if (!E.save_place || !CB->filename || CB->numrows == 0) return;
    char full[PATH_MAX];
    if (realpath(CB->filename, full) == NULL) return;
    placesLoad();
    for (int i = 0; i < nplaces; i++) {
        if (strcmp(places[i].path, full)) continue;
        int cy = places[i].cy, cx = places[i].cx;
        if (cy >= CB->numrows) cy = CB->numrows - 1;
        if (cy < 0) cy = 0;
        if (cx > CB->row[cy].size) cx = CB->row[cy].size;
        if (cx < 0) cx = 0;
        CB->cy = cy;
        CB->cx = cx;
        E.scroll_center = 1;
        return;
    }
}
