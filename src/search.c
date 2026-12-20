/* search.c -- Incremental search, and find & replace */

#include "kilo.h"

/*** find ***/

/* Search overlay state (live while the search prompt is open). */
static int *find_rows;
static int *find_rx0;
static int *find_rx1;
static int find_n, find_cap;
static int *find_hl_rows;   /* rows whose hl[] we overlaid, to restore */
static int find_hl_n, find_hl_cap;
static int find_last_tracked;

static void findAddMatch(int row, int rx0, int rx1) {
    if (find_n == find_cap) {
        find_cap = find_cap ? find_cap * 2 : 16;
        find_rows = realloc(find_rows, sizeof(int) * find_cap);
        find_rx0 = realloc(find_rx0, sizeof(int) * find_cap);
        find_rx1 = realloc(find_rx1, sizeof(int) * find_cap);
    }
    find_rows[find_n] = row;
    find_rx0[find_n] = rx0;
    find_rx1[find_n] = rx1;
    find_n++;
}

/* Overlay a match and remember the row (once) so it can be restored later. */
static void findOverlayRow(int row, int rx0, int rx1, int hl) {
    erow *r = &CB->row[row];
    if (rx0 < 0) rx0 = 0;
    if (rx1 > r->rsize) rx1 = r->rsize;
    if (rx0 < rx1 && row != find_last_tracked) {
        if (find_hl_n == find_hl_cap) {
            find_hl_cap = find_hl_cap ? find_hl_cap * 2 : 16;
            find_hl_rows = realloc(find_hl_rows, sizeof(int) * find_hl_cap);
        }
        find_hl_rows[find_hl_n++] = row;
        find_last_tracked = row;
    }
    for (int x = rx0; x < rx1; x++) r->hl[x] = hl;
}

static void findClearOverlays(void) {
    for (int i = 0; i < find_hl_n; i++) {
        int row = find_hl_rows[i];
        if (row >= 0 && row < CB->numrows) editorUpdateSyntax(&CB->row[row]);
    }
    find_hl_n = 0;
    find_last_tracked = -1;
}

static void findFreeState(void) {
    free(find_rows);   find_rows = NULL;
    free(find_rx0);    find_rx0 = NULL;
    free(find_rx1);    find_rx1 = NULL;
    find_n = find_cap = 0;
    free(find_hl_rows); find_hl_rows = NULL;
    find_hl_n = find_hl_cap = 0;
    find_last_tracked = -1;
}

/* where the search started: the first match shown is the first one at or
   after it, wrapping round to the top */
static int find_origin_cy, find_origin_cx;

static void editorFindCallback(char *query, int key) {
    static int last_match = -1;
    static int direction = 1;

    findClearOverlays();
    find_n = 0;

    if (key == '\r' || key == '\x1b') {
        last_match = -1;
        direction = 1;
        findFreeState();
        return;
    } else if (key == ARROW_RIGHT || key == ARROW_DOWN) {
        direction = 1;
    } else if (key == ARROW_LEFT || key == ARROW_UP) {
        direction = -1;
    } else {
        last_match = -1;
        direction = 1;
    }

    if (last_match == -1) direction = 1;
    if (*query == '\0') return;

    /* Treat the query as a POSIX extended regex; if it doesn't compile yet
       (e.g. while the user is still typing), fall back to a literal search. */
    regex_t re;
    int re_ok = (regcomp(&re, query, REG_EXTENDED) == 0);

    for (int row = 0; row < CB->numrows; row++) {
        erow *er = &CB->row[row];
        char *text = er->render;
        int len = er->rsize;

        if (re_ok) {
            int off = 0;
            while (off <= len) {
                regmatch_t pm[1];
                int eflags = (off > 0) ? REG_NOTBOL : 0;
                if (regexec(&re, text + off, 1, pm, eflags) != 0) break;
                int s = pm[0].rm_so, e = pm[0].rm_eo;
                if (s < 0 || e < 0 || e < s) break;
                if (e <= s) { off++; continue; } /* skip zero-width matches */
                int rx0 = off + s, rx1 = off + e;
                findAddMatch(row, rx0, rx1);
                findOverlayRow(row, rx0, rx1, HL_MATCHALL);
                off = rx1;
            }
        } else {
            int qlen = (int)strlen(query);
            char *p = text;
            for (;;) {
                char *m = strstr(p, query);
                if (!m) break;
                int rx0 = (int)(m - text), rx1 = rx0 + qlen;
                findAddMatch(row, rx0, rx1);
                findOverlayRow(row, rx0, rx1, HL_MATCHALL);
                p = m + qlen;
            }
        }
    }

    if (re_ok) regfree(&re);

    if (find_n > 0) {
        if (last_match == -1) {
            int orx = 0;
            if (find_origin_cy < CB->numrows)
                orx = editorRowCxToRx(&CB->row[find_origin_cy], find_origin_cx);
            int first = 0;
            while (first < find_n &&
                   (find_rows[first] < find_origin_cy ||
                    (find_rows[first] == find_origin_cy && find_rx0[first] < orx)))
                first++;
            if (first == find_n) first = 0;   /* none below: wrap to the top */
            last_match = first - 1;
        }
        int cur = last_match + direction;
        if (cur < 0) cur = find_n - 1;
        else if (cur >= find_n) cur = 0;

        int mrow = find_rows[cur];
        int rx0 = find_rx0[cur];
        int rx1 = find_rx1[cur];
        findOverlayRow(mrow, rx0, rx1, HL_MATCH); /* current match, bright */
        last_match = cur;

        erow *er = &CB->row[mrow];
        CB->cy = mrow;
        CB->cx = editorRowRxToCx(er, rx0);
        E.scroll_center = 1; /* show it mid-screen if it is off screen */
    }
}

void editorFind(void) {
    int saved_cx = CB->cx;
    int saved_cy = CB->cy;
    int saved_coloff = CB->coloff;
    int saved_rowoff = CB->rowoff;
    int saved_segoff = CB->segoff;
    find_origin_cy = saved_cy;
    find_origin_cx = saved_cx;

    E.prompt_alt_key = CTRL_KEY('f');
    E.prompt_switched = 0;
    char *query = editorPrompt("Search: %s (Arrows/Enter/Esc; Ctrl-F again: all files)",
                               editorFindCallback);

    if (query && E.prompt_switched) {
        /* Ctrl-F pressed again: search every file for the same text */
        E.prompt_switched = 0;
        CB->cx = saved_cx;
        CB->cy = saved_cy;
        CB->coloff = saved_coloff;
        CB->rowoff = saved_rowoff;
        CB->segoff = saved_segoff;
        editorSearchFiles(query);
        free(query);
    } else if (query) {
        if (CB->cy != saved_cy || CB->cx != saved_cx)
            editorJumpRecordAt(saved_cy, saved_cx);   /* Alt-, comes back */
        free(query);
    } else {
        CB->cx = saved_cx;
        CB->cy = saved_cy;
        CB->coloff = saved_coloff;
        CB->rowoff = saved_rowoff;
        CB->segoff = saved_segoff;
    }
}

/*** find and replace ***/

/* Find the next match in `text` (len bytes) at or after byte `from`.
   Uses the regex if `re` is non-NULL, otherwise a literal string. Empty
   matches are skipped. Returns 1 and the match bounds (plus sub-matches for
   the regex case) or 0. */
static int replaceNextMatch(regex_t *re, const char *lit, const char *text,
                            int len, int from, regmatch_t *pm, int npm) {
    while (from <= len) {
        if (re) {
            int eflags = (from > 0) ? REG_NOTBOL : 0;
            if (regexec(re, text + from, npm, pm, eflags) != 0) return 0;
            if (pm[0].rm_eo <= pm[0].rm_so) { /* empty match: step past it */
                from += pm[0].rm_so + 1;
                continue;
            }
            for (int i = 0; i < npm; i++) {
                if (pm[i].rm_so >= 0) {
                    pm[i].rm_so += from;
                    pm[i].rm_eo += from;
                }
            }
            return 1;
        } else {
            int ll = strlen(lit);
            if (ll == 0) return 0;
            const char *m = strstr(text + from, lit);
            if (!m) return 0;
            pm[0].rm_so = m - text;
            pm[0].rm_eo = pm[0].rm_so + ll;
            for (int i = 1; i < npm; i++) pm[i].rm_so = pm[i].rm_eo = -1;
            return 1;
        }
    }
    return 0;
}

/* Build the replacement text: \0..\9 insert (sub)matches of a regex,
   \\ is a backslash, anything else is literal. */
static char *replaceExpand(const char *rep, const char *text, regmatch_t *pm,
                           int npm, int use_groups, int *outlen) {
    int cap = strlen(rep) + 16, n = 0;
    char *out = malloc(cap);
    for (const char *p = rep; *p; p++) {
        const char *add = p;
        int addlen = 1;
        if (*p == '\\' && p[1]) {
            if (use_groups && p[1] >= '0' && p[1] <= '9' && p[1] - '0' < npm) {
                regmatch_t *g = &pm[p[1] - '0'];
                add = (g->rm_so >= 0) ? text + g->rm_so : "";
                addlen = (g->rm_so >= 0) ? (int)(g->rm_eo - g->rm_so) : 0;
                p++;
            } else if (p[1] == '\\') {
                p++;
            }
        }
        if (n + addlen + 1 > cap) {
            cap = (n + addlen + 1) * 2;
            out = realloc(out, cap);
        }
        memcpy(out + n, add, addlen);
        n += addlen;
    }
    out[n] = '\0';
    *outlen = n;
    return out;
}

/* Find & replace (Ctrl-\ or Alt-R). Asks for a pattern (regex, or literal
   text if it isn't a valid regex) and a replacement, then visits matches
   from the cursor to the end and round from the top: y replaces one, n
   skips it, a replaces the rest, q / Esc stops. The whole run is one undo
   step. */
void editorReplace(void) {
    char *pattern = editorPrompt("Replace: %s (regex; ESC to cancel)", NULL);
    if (pattern == NULL) return;

    char prompt[300];
    snprintf(prompt, sizeof(prompt), "Replace \"%.60s\" with: %%s (\\1 = group 1)",
             pattern);
    char *rep = editorPromptEx(prompt, NULL, 1);
    if (rep == NULL) {
        free(pattern);
        return;
    }

    regex_t re;
    int use_re = (regcomp(&re, pattern, REG_EXTENDED) == 0);
    regmatch_t pm[10];
    int npm = use_re ? 10 : 1;

    int saved_cx = CB->cx, saved_cy = CB->cy;
    int start_y = CB->cy < CB->numrows ? CB->cy : 0;
    int start_x = CB->cy < CB->numrows ? CB->cx : 0;
    int replaced = 0, all = 0, quit = 0;
    int last_y = -1, last_x = 0;

    editorClearSelection();
    editorBeginTransaction(0, 0);

    /* pass 0: cursor .. end of file; pass 1: top .. cursor */
    for (int pass = 0; pass < 2 && !quit; pass++) {
        int y0 = pass == 0 ? start_y : 0;
        int y1 = pass == 0 ? CB->numrows - 1 : start_y;
        int stop_x = start_x; /* in pass 1, matches on start_y end here */
        for (int y = y0; y <= y1 && y < CB->numrows && !quit; y++) {
            int from = (pass == 0 && y == start_y) ? start_x : 0;
            while (!quit) {
                erow *row = &CB->row[y];
                if (!replaceNextMatch(use_re ? &re : NULL, pattern, row->chars,
                                      row->size, from, pm, npm))
                    break;
                int s = pm[0].rm_so, e = pm[0].rm_eo;
                if (pass == 1 && y == start_y && s >= stop_x) break;

                int c = 'y';
                if (!all) {
                    /* show the match as a selection and ask */
                    CB->sy = y; CB->sx = s;
                    CB->cy = y; CB->cx = e;
                    CB->selecting = 1;
                    CB->sel_explicit = 0;
                    c = editorConfirm("Replace this? (y)es (n)o (a)ll (q)uit", "ynaq");
                    editorClearSelection();
                    if (c == 0 || c == 'q') { quit = 1; break; }
                    if (c == 'a') { all = 1; c = 'y'; }
                }
                if (c == 'n') {
                    from = e;
                    continue;
                }

                int rlen;
                char *r = replaceExpand(rep, row->chars, pm, npm, use_re, &rlen);
                int newlen = row->size - (e - s) + rlen;
                char *t = malloc(newlen + 1);
                memcpy(t, row->chars, s);
                memcpy(t + s, r, rlen);
                memcpy(t + s + rlen, row->chars + e, row->size - e);
                editorRowSetText(row, t, newlen);
                free(t);
                free(r);
                replaced++;
                last_y = y;
                last_x = s + rlen;
                if (pass == 1 && y == start_y) stop_x += rlen - (e - s);
                from = s + rlen;
            }
        }
    }

    if (last_y >= 0) {
        CB->cy = last_y;
        CB->cx = last_x;
    } else {
        CB->cy = saved_cy;
        CB->cx = saved_cx;
    }
    editorEndTransaction();
    if (use_re) regfree(&re);

    if (replaced)
        editorSetStatusMessage("Replaced %d occurrence%s", replaced,
                               replaced == 1 ? "" : "s");
    else if (!quit)
        editorSetStatusMessage("No matches for \"%s\"", pattern);
    else
        editorSetStatusMessage("Replace stopped");
    free(pattern);
    free(rep);
}
