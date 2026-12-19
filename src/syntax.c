/* syntax.c -- Syntax highlighting of rows */

#include "kilo.h"

/*** syntax highlighting ***/

static int is_separator(int c) {
    c = (unsigned char)c;
    if (c >= 0x80) return 0; /* part of a UTF-8 character */
    return isspace(c) || c == '\0' || strchr(",.()+-/*=~%<>[];", c) != NULL;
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

        char *scs = CB->syntax->singleline_comment_start;
        char *mcs = CB->syntax->multiline_comment_start;
        char *mce = CB->syntax->multiline_comment_end;

        int scs_len = scs ? strlen(scs) : 0;
        int mcs_len = mcs ? strlen(mcs) : 0;
        int mce_len = mce ? strlen(mce) : 0;

        int prev_sep = 1;
        int in_string = (r->idx > 0) ? CB->row[r->idx - 1].hl_open_string : 0;
        int in_comment = (r->idx > 0 && CB->row[r->idx - 1].hl_open_comment);

        int i = 0;
        while (i < r->rsize) {
            char c = r->render[i];
            unsigned char prev_hl = (i > 0) ? r->hl[i - 1] : HL_NORMAL;

            if (scs_len && !in_string && !in_comment) {
                if (!strncmp(&r->render[i], scs, scs_len)) {
                    memset(&r->hl[i], HL_COMMENT, r->rsize - i);
                    break;
                }
            }

            if (mcs_len && mce_len && !in_string) {
                if (in_comment) {
                    r->hl[i] = HL_MLCOMMENT;
                    if (!strncmp(&r->render[i], mce, mce_len)) {
                        memset(&r->hl[i], HL_MLCOMMENT, mce_len);
                        i += mce_len;
                        in_comment = 0;
                        prev_sep = 1;
                        continue;
                    } else {
                        i++;
                        continue;
                    }
                } else if (!strncmp(&r->render[i], mcs, mcs_len)) {
                    memset(&r->hl[i], HL_MLCOMMENT, mcs_len);
                    i += mcs_len;
                    in_comment = 1;
                    continue;
                }
            }

            if (CB->syntax->flags & HL_HIGHLIGHT_STRINGS) {
                int flags = CB->syntax->flags;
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
                    if (c == '\\' && i + 1 < r->rsize) {
                        r->hl[i + 1] = HL_STRING;
                        i += 2;
                        continue;
                    }
                    if (c == in_string) in_string = 0;
                    i++;
                    prev_sep = 1;
                    continue;
                } else if (c == '"') {
                    in_string = '"';
                    r->hl[i] = HL_STRING;
                    i++;
                    continue;
                } else if (c == '\'') {
                    if (CB->syntax->flags & HL_CHAR_LITERALS) {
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

            if (CB->syntax->flags & HL_HIGHLIGHT_NUMBERS) {
                if ((isdigit((unsigned char)c) && (prev_sep || prev_hl == HL_NUMBER)) ||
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

                    if (!strncmp(&r->render[i], keywords[j], klen) &&
                        is_separator(r->render[i + klen])) {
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

            prev_sep = is_separator(c);
            i++;
        }

        int changed = (r->hl_open_comment != in_comment) ||
                      (r->hl_open_string != in_string);
        r->hl_open_comment = in_comment;
        r->hl_open_string = in_string;
        r = (changed && r->idx + 1 < CB->numrows) ? &CB->row[r->idx + 1] : NULL;
    }
}

void editorSelectSyntaxHighlight(void) {
    CB->syntax = NULL;
    if (CB->filename == NULL) return;

    for (unsigned int j = 0; j < HLDB_ENTRIES; j++) {
        struct editorSyntax *s = &HLDB[j];
        unsigned int i = 0;
        while (s->filematch[i]) {
            char *p = strstr(CB->filename, s->filematch[i]);
            if (p != NULL) {
                int patlen = strlen(s->filematch[i]);
                if (s->filematch[i][0] != '.' || p[patlen] == '\0') {
                    CB->syntax = s;

                    int filerow;
                    for (filerow = 0; filerow < CB->numrows; filerow++) {
                        editorUpdateSyntax(&CB->row[filerow]);
                    }

                    return;
                }
            }
            i++;
        }
    }
}
