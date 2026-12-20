/* syntax.c -- Syntax highlighting of rows */

#include "kilo.h"

/*** syntax highlighting ***/

static int is_separator(int c) {
    c = (unsigned char)c;
    if (c >= 0x80) return 0; /* part of a UTF-8 character */
    return isspace(c) || c == '\0' || strchr(",.()+-/*=~%<>[];", c) != NULL;
}

/* Does c separate words? In COBOL a "-" is part of a word (END-IF), and in
   Forth anything but a space is (": square dup * ;"). */
static int ends_word(int c, int flags) {
    if (flags & HL_SPACE_WORDS) return c == '\0' || isspace((unsigned char)c);
    return is_separator(c) && !((flags & HL_HYPHEN_WORDS) && c == '-');
}

/* Does comment marker m (len bytes) start at render[i]? A marker made of
   letters (BASIC's REM) must be a whole word, in any case if the language
   ignores case; in Forth every marker must be a word of its own. */
static int markerAt(erow *r, int i, const char *m, int len, int prev_sep, int flags) {
    if (!len || i + len > r->rsize) return 0;
    int word = isalpha((unsigned char)m[0]) || (flags & HL_SPACE_WORDS);
    if (word && !prev_sep) return 0;
    int same = (isalpha((unsigned char)m[0]) && (flags & HL_KEYWORDS_NOCASE))
                   ? !strncasecmp(&r->render[i], m, len)
                   : !strncmp(&r->render[i], m, len);
    if (!same) return 0;
    if ((isalpha((unsigned char)m[len - 1]) || (flags & HL_SPACE_WORDS)) &&
        !ends_word(r->render[i + len], flags))
        return 0;   /* "REMAINDER" is not "REM"; in Forth "\foo" is not "\" */
    return 1;
}

void editorUpdateSyntax(erow *row) {
    /* Re-highlight a row and, if its open-block-comment state changed, cascade
       to the following rows. Written iteratively (not recursively) so a block
       comment spanning tens of thousands of lines cannot overflow the stack. */
    erow *r = row;
    while (r != NULL) {
        r->hl = realloc(r->hl, r->rsize + 1); /* +1: never realloc(p, 0) */
        memset(r->hl, HL_NORMAL, r->rsize);

        if (CB->syntax == NULL) return;

        char **keywords = CB->syntax->keywords;

        struct editorSyntax *syn = CB->syntax;
        int flags = syn->flags;
        /* single-line markers, and block-comment pairs; index 0 or 1 */
        const char *scs[2] = { syn->singleline_comment_start, syn->singleline_comment_start2 };
        const char *mcs[2] = { syn->multiline_comment_start, syn->multiline_comment_start2 };
        const char *mce[2] = { syn->multiline_comment_end, syn->multiline_comment_end2 };
        int scs_len[2], mcs_len[2], mce_len[2];
        for (int k = 0; k < 2; k++) {
            scs_len[k] = scs[k] ? strlen(scs[k]) : 0;
            mcs_len[k] = mcs[k] ? strlen(mcs[k]) : 0;
            mce_len[k] = mce[k] ? strlen(mce[k]) : 0;
            if (!mce_len[k]) mcs_len[k] = 0;   /* a pair needs both ends */
        }

        int prev_sep = 1;
        int in_string = (r->idx > 0) ? CB->row[r->idx - 1].hl_open_string : 0;
        int in_comment = (r->idx > 0) ? CB->row[r->idx - 1].hl_open_comment : 0;

        /* Fixed-format COBOL: columns 1-6 are a sequence number (digits or
           blanks) and a "*" or "/" in column 7 makes the whole line a
           comment. */
        if ((CB->syntax->flags & HL_FIXED_FORM_COMMENTS) && !in_string &&
            r->rsize >= 7 && (r->render[6] == '*' || r->render[6] == '/')) {
            int seq = 1;
            for (int k = 0; k < 6; k++)
                if (!isdigit((unsigned char)r->render[k]) && r->render[k] != ' ') seq = 0;
            if (seq) {
                memset(r->hl, HL_COMMENT, r->rsize);
                int changed = (r->hl_open_comment != in_comment) ||
                              (r->hl_open_string != in_string);
                r->hl_open_comment = in_comment;
                r->hl_open_string = in_string;
                r = (changed && r->idx + 1 < CB->numrows) ? &CB->row[r->idx + 1] : NULL;
                continue;
            }
        }

        int i = 0;
        while (i < r->rsize) {
            char c = r->render[i];
            unsigned char prev_hl = (i > 0) ? r->hl[i - 1] : HL_NORMAL;

            if (!in_string && !in_comment &&
                (markerAt(r, i, scs[0], scs_len[0], prev_sep, flags) ||
                 markerAt(r, i, scs[1], scs_len[1], prev_sep, flags))) {
                memset(&r->hl[i], HL_COMMENT, r->rsize - i);
                break;
            }

            if (in_comment && !in_string) {
                /* inside a block comment: look for the matching end */
                int k = in_comment - 1;
                r->hl[i] = HL_MLCOMMENT;
                if (i + mce_len[k] <= r->rsize &&
                    !strncmp(&r->render[i], mce[k], mce_len[k])) {
                    memset(&r->hl[i], HL_MLCOMMENT, mce_len[k]);
                    i += mce_len[k];
                    in_comment = 0;
                    prev_sep = 1;
                } else {
                    i++;
                }
                continue;
            }
            if (!in_string) {
                int k;
                for (k = 0; k < 2; k++)
                    if (markerAt(r, i, mcs[k], mcs_len[k], prev_sep, flags)) break;
                if (k < 2) {
                    memset(&r->hl[i], HL_MLCOMMENT, mcs_len[k]);
                    i += mcs_len[k];
                    in_comment = k + 1;
                    continue;
                }
            }

            if (flags & HL_HIGHLIGHT_STRINGS) {
                if (in_string == OPEN_TRIPLE_DQ || in_string == OPEN_TRIPLE_SQ) {
                    /* inside """...""" or '''...''': ends at three quotes */
                    char q = (char)(in_string & 0xFF);
                    r->hl[i] = HL_STRING;
                    if (c == '\\' && i + 1 < r->rsize) {
                        r->hl[i + 1] = HL_STRING;
                        i += 2;
                        continue;
                    }
                    if (c == q && i + 2 < r->rsize && r->render[i + 1] == q &&
                        r->render[i + 2] == q) {
                        memset(&r->hl[i], HL_STRING, 3);
                        i += 3;
                        in_string = 0;
                        prev_sep = 1;
                        continue;
                    }
                    i++;
                    continue;
                }
                if (in_string == '`' && (flags & HL_BACKTICK_RAW)) {
                    /* Go raw string: no escapes at all */
                    r->hl[i] = HL_STRING;
                    if (c == '`') in_string = 0;
                    i++;
                    prev_sep = 1;
                    continue;
                }
                if (!in_string && (flags & HL_TRIPLE_QUOTES) &&
                    (c == '"' || c == '\'') && i + 2 < r->rsize &&
                    r->render[i + 1] == c && r->render[i + 2] == c) {
                    in_string = (c == '"') ? OPEN_TRIPLE_DQ : OPEN_TRIPLE_SQ;
                    memset(&r->hl[i], HL_STRING, 3);
                    i += 3;
                    continue;
                }
                if (!in_string && c == '`' &&
                    (flags & (HL_BACKTICK_STRINGS | HL_BACKTICK_RAW))) {
                    in_string = '`';
                    r->hl[i] = HL_STRING;
                    i++;
                    continue;
                }
                if (in_string) {
                    r->hl[i] = HL_STRING;
                    if (c == '\\' && i + 1 < r->rsize && !(flags & HL_NO_ESCAPES)) {
                        r->hl[i + 1] = HL_STRING;
                        i += 2;
                        continue;
                    }
                    if (c == in_string) in_string = 0;
                    i++;
                    prev_sep = 1;
                    continue;
                } else if (c == '"' && !(flags & HL_NO_DQ_STRINGS)) {
                    in_string = '"';
                    r->hl[i] = HL_STRING;
                    i++;
                    continue;
                } else if (c == '\'' && !(flags & HL_NO_SQ_STRINGS)) {
                    if (flags & HL_CHAR_LITERALS) {
                        /* ' is a char literal ('x' or '\x') or a lifetime
                           like 'a; only the char literal is a string. */
                        int clen = 0;
                        if (i + 2 < r->rsize && r->render[i + 1] != '\\' &&
                            r->render[i + 2] == '\'')
                            clen = 3;
                        else if (i + 3 < r->rsize && r->render[i + 1] == '\\' &&
                                 r->render[i + 3] == '\'')
                            clen = 4;
                        if (clen) {
                            memset(&r->hl[i], HL_STRING, clen);
                            i += clen;
                            prev_sep = 1;
                            continue;
                        }
                        /* a lifetime marker: leave it unhighlighted */
                    } else {
                        in_string = '\'';
                        r->hl[i] = HL_STRING;
                        i++;
                        continue;
                    }
                }
            }

            if (flags & HL_HIGHLIGHT_NUMBERS) {
                int digit_ok = 1;
                if ((flags & HL_SPACE_WORDS) && prev_sep && isdigit((unsigned char)c)) {
                    /* Forth: a number is a whole word ("2dup" is a word) */
                    for (int k = i; k < r->rsize && !isspace((unsigned char)r->render[k]); k++)
                        if (!isdigit((unsigned char)r->render[k]) && r->render[k] != '.')
                            digit_ok = 0;
                }
                if ((digit_ok && isdigit((unsigned char)c) && (prev_sep || prev_hl == HL_NUMBER)) ||
                    (c == '.' && prev_hl == HL_NUMBER)) {
                    r->hl[i] = HL_NUMBER;
                    i++;
                    prev_sep = 0;
                    continue;
                }
            }

            if (prev_sep) {
                int j;
                for (j = 0; keywords[j]; j++) {
                    int klen = strlen(keywords[j]);
                    int kw2 = keywords[j][klen - 1] == '|';
                    if (kw2) klen--;

                    int same = (flags & HL_KEYWORDS_NOCASE)
                                   ? !strncasecmp(&r->render[i], keywords[j], klen)
                                   : !strncmp(&r->render[i], keywords[j], klen);
                    if (same &&
                        ends_word(r->render[i + klen], flags)) {
                        memset(&r->hl[i], kw2 ? HL_KEYWORD2 : HL_KEYWORD1, klen);
                        i += klen;
                        break;
                    }
                }
                if (keywords[j] != NULL) {
                    prev_sep = 0;
                    continue;
                }
            }

            prev_sep = ends_word(c, flags);
            i++;
        }

        int changed = (r->hl_open_comment != in_comment) ||
                      (r->hl_open_string != in_string);
        r->hl_open_comment = in_comment;
        r->hl_open_string = in_string;
        r = (changed && r->idx + 1 < CB->numrows) ? &CB->row[r->idx + 1] : NULL;
    }
}

static struct editorSyntax *syntaxNamed(const char *filetype) {
    for (unsigned int j = 0; j < HLDB_ENTRIES; j++)
        if (!strcmp(HLDB[j].filetype, filetype)) return &HLDB[j];
    return NULL;
}

/* Which language does the file's name say? Extensions (".c") must end the
   name; other patterns ("Makefile", "Dockerfile") must start it. Only the
   last path component counts, so "my.config/x.c" is C. */
static struct editorSyntax *syntaxForName(const char *filename) {
    const char *base = strrchr(filename, '/');
    base = base ? base + 1 : filename;
    size_t bl = strlen(base);
    for (unsigned int j = 0; j < HLDB_ENTRIES; j++) {
        for (char **m = HLDB[j].filematch; *m; m++) {
            size_t pl = strlen(*m);
            if ((*m)[0] == '.') {
                if (bl >= pl && !strcmp(base + bl - pl, *m)) return &HLDB[j];
            } else if (!strncmp(base, *m, pl)) {
                return &HLDB[j];
            }
        }
    }
    return NULL;
}

/* No telling name: look for a "#!" line, e.g. "#!/bin/sh" or
   "#!/usr/bin/env python3". */
static struct editorSyntax *syntaxForShebang(void) {
    if (CB->numrows == 0) return NULL;
    erow *row = &CB->row[0];
    if (row->size < 3 || strncmp(row->chars, "#!", 2) != 0) return NULL;

    char line[256];
    snprintf(line, sizeof(line), "%.*s", row->size - 2, row->chars + 2);
    char *interp = NULL;
    for (char *w = strtok(line, " \t"); w; w = strtok(NULL, " \t")) {
        char *slash = strrchr(w, '/');
        char *name = slash ? slash + 1 : w;
        if (!strcmp(name, "env") || name[0] == '-') continue; /* env, -S ... */
        interp = name;
        break;
    }
    if (!interp) return NULL;
    /* drop a version number: python3.12 -> python */
    size_t n = strlen(interp);
    while (n > 0 && (isdigit((unsigned char)interp[n - 1]) || interp[n - 1] == '.')) n--;
    interp[n] = '\0';

    static const char *map[][2] = {
        {"sh", "shell"}, {"bash", "shell"}, {"zsh", "shell"}, {"dash", "shell"},
        {"ksh", "shell"}, {"python", "python"}, {"node", "javascript"},
        {"nodejs", "javascript"}, {"deno", "javascript"}, {"ruby", "ruby"},
        {"perl", "perl"}, {"lua", "lua"}, {"Rscript", "r"}, {"elixir", "elixir"},
        {"php", "php"}, {"sbcl", "lisp"}, {"clisp", "lisp"}, {"guile", "lisp"},
        {"racket", "lisp"}, {"gforth", "forth"},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if (!strcmp(interp, map[i][0])) return syntaxNamed(map[i][1]);
    return NULL;
}

void editorSelectSyntaxHighlight(void) {
    CB->syntax = NULL;
    if (CB->filename == NULL) return;

    CB->syntax = syntaxForName(CB->filename);
    if (!CB->syntax) CB->syntax = syntaxForShebang();

    for (int filerow = 0; filerow < CB->numrows; filerow++)
        editorUpdateSyntax(&CB->row[filerow]);
}
