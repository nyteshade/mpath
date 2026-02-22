/*
 * mpath - PATH management CLI utility
 *
 * Mutating commands (add, remove, trim) print the new PATH to stdout.
 * Informational commands (has, ls, help) print to stderr only.
 *
 * Usage: PATH=$(mpath add .)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <limits.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define MAX_ENTRIES 1024

static int quiet;

/* ------------------------------------------------------------------ */
/* SGR helpers                                                        */
/* ------------------------------------------------------------------ */

static int fd_is_tty(FILE *f)
{
    return isatty(fileno(f));
}

static void sgr(FILE *f, const char *code)
{
    if (fd_is_tty(f))
        fprintf(f, "\033[%sm", code);
}

/* ------------------------------------------------------------------ */
/* Terminal dimensions                                                 */
/* ------------------------------------------------------------------ */

static void get_term_size(int *cols, int *rows)
{
    struct winsize ws;
    const char *env;

    *cols = 80;
    *rows = 24;

    if (isatty(STDERR_FILENO) &&
        ioctl(STDERR_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0) {
        *cols = ws.ws_col;
        *rows = ws.ws_row;
        return;
    }

    env = getenv("COLUMNS");
    if (env) *cols = atoi(env);
    env = getenv("LINES");
    if (env) *rows = atoi(env);
}

/* ------------------------------------------------------------------ */
/* Pager support                                                      */
/* ------------------------------------------------------------------ */

static FILE *pager_fp;
static FILE *orig_stderr;

static FILE *pager_start(int line_count)
{
    int cols, rows;
    const char *pager_cmd;

    pager_fp = NULL;
    orig_stderr = NULL;

    if (!isatty(STDERR_FILENO))
        return stderr;

    get_term_size(&cols, &rows);
    if (line_count <= rows - 1)
        return stderr;

    pager_cmd = getenv("PAGER");
    if (!pager_cmd || !*pager_cmd)
        pager_cmd = "less -R";

    pager_fp = popen(pager_cmd, "w");
    if (!pager_fp)
        return stderr;

    orig_stderr = stderr;
    return pager_fp;
}

static void pager_end(void)
{
    if (pager_fp) {
        pclose(pager_fp);
        pager_fp = NULL;
    }
}

/* ------------------------------------------------------------------ */
/* Filesystem helpers                                                  */
/* ------------------------------------------------------------------ */

static int dir_exists(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0)
        return 0;
    return S_ISDIR(st.st_mode);
}

static int resolve_path(const char *rel, char *absbuf, size_t len)
{
    char tmp[PATH_MAX];
    const char *home;

    if (!rel || !*rel)
        return -1;

    /* expand leading ~ */
    if (rel[0] == '~') {
        home = getenv("HOME");
        if (!home) home = "/";
        if (rel[1] == '\0' || rel[1] == '/') {
            snprintf(tmp, sizeof(tmp), "%s%s", home, rel + 1);
            rel = tmp;
        }
    }

    if (!realpath(rel, absbuf)) {
        /* realpath fails if path doesn't exist; fall back to manual resolve */
        if (rel[0] == '/') {
            snprintf(absbuf, len, "%s", rel);
        } else {
            char cwd[PATH_MAX];
            if (!getcwd(cwd, sizeof(cwd)))
                return -1;
            snprintf(absbuf, len, "%s/%s", cwd, rel);
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* PATH splitting / joining                                            */
/* ------------------------------------------------------------------ */

static int path_split(const char *pathvar, char **entries, int max_entries)
{
    /* We need a mutable copy of pathvar to tokenize */
    static char buf[PATH_MAX * 4];
    int count = 0;
    char *p;

    if (!pathvar || !*pathvar)
        return 0;

    strncpy(buf, pathvar, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    p = buf;
    while (*p && count < max_entries) {
        entries[count++] = p;
        while (*p && *p != ':')
            p++;
        if (*p == ':') {
            *p = '\0';
            p++;
        }
    }
    return count;
}

static void path_join(char **entries, int count, char *out, size_t out_len)
{
    int i;
    size_t pos = 0;

    out[0] = '\0';
    for (i = 0; i < count; i++) {
        size_t elen = strlen(entries[i]);
        if (pos + elen + 2 > out_len)
            break;
        if (i > 0)
            out[pos++] = ':';
        memcpy(out + pos, entries[i], elen);
        pos += elen;
    }
    out[pos] = '\0';
}

/* ------------------------------------------------------------------ */
/* Error helper                                                        */
/* ------------------------------------------------------------------ */

static void err_msg(const char *msg)
{
    sgr(stderr, "1;31"); /* bold red */
    fprintf(stderr, "mpath: %s", msg);
    sgr(stderr, "22;39"); /* undo bold, undo fg */
    fprintf(stderr, "\n");
}

/*
 * Separate status messages from the PATH blob on stdout.
 * When invoked directly (stdout is a tty), the PATH string has no
 * trailing newline, so without this the status would glue onto the
 * end of it.  When stdout is captured via $(), only stderr is visible
 * and no separator is needed.
 */
static void status_sep(void)
{
    fflush(stdout);
    if (isatty(STDOUT_FILENO))
        fprintf(stderr, "\n\n");
    else
        fprintf(stderr, "\n");
}

/* ------------------------------------------------------------------ */
/* Subcommand: help                                                    */
/* ------------------------------------------------------------------ */

static void cmd_help(void)
{
    FILE *f = stderr;

    sgr(f, "1");
    fprintf(f, "mpath");
    sgr(f, "22");
    fprintf(f, " - manage your PATH\n\n");

    sgr(f, "1");
    fprintf(f, "Usage:");
    sgr(f, "22");
    fprintf(f, "\n");

    /* ls */
    fprintf(f, "  ");
    sgr(f, "1");
    fprintf(f, "mpath ls");
    sgr(f, "22");
    fprintf(f, " ");
    sgr(f, "2");
    fprintf(f, "[-1] [-l] [-r]");
    sgr(f, "22");
    fprintf(f, "     ");
    sgr(f, "2");
    fprintf(f, "List PATH entries");
    sgr(f, "22");
    fprintf(f, "\n");

    /* has */
    fprintf(f, "  ");
    sgr(f, "1");
    fprintf(f, "mpath has");
    sgr(f, "22");
    fprintf(f, " ");
    sgr(f, "4");
    fprintf(f, "<dir>");
    sgr(f, "24");
    fprintf(f, "             ");
    sgr(f, "2");
    fprintf(f, "Check if dir is in PATH");
    sgr(f, "22");
    fprintf(f, "\n");

    /* add */
    fprintf(f, "  ");
    sgr(f, "1");
    fprintf(f, "mpath add");
    sgr(f, "22");
    fprintf(f, " ");
    sgr(f, "4");
    fprintf(f, "<dir>");
    sgr(f, "24");
    fprintf(f, "             ");
    sgr(f, "2");
    fprintf(f, "Append dir to PATH");
    sgr(f, "22");
    fprintf(f, "\n");

    /* remove */
    fprintf(f, "  ");
    sgr(f, "1");
    fprintf(f, "mpath remove");
    sgr(f, "22");
    fprintf(f, " ");
    sgr(f, "4");
    fprintf(f, "<dir>");
    sgr(f, "24");
    fprintf(f, "          ");
    sgr(f, "2");
    fprintf(f, "Remove dir from PATH");
    sgr(f, "22");
    fprintf(f, "\n");

    /* trim */
    fprintf(f, "  ");
    sgr(f, "1");
    fprintf(f, "mpath trim");
    sgr(f, "22");
    fprintf(f, "                  ");
    sgr(f, "2");
    fprintf(f, "Remove non-existent/duplicate entries");
    sgr(f, "22");
    fprintf(f, "\n");

    /* help */
    fprintf(f, "  ");
    sgr(f, "1");
    fprintf(f, "mpath help");
    sgr(f, "22");
    fprintf(f, "                  ");
    sgr(f, "2");
    fprintf(f, "Show this help");
    sgr(f, "22");
    fprintf(f, "\n");

    /* options */
    fprintf(f, "\n");
    sgr(f, "1");
    fprintf(f, "Options:");
    sgr(f, "22");
    fprintf(f, "\n");

    fprintf(f, "  ");
    sgr(f, "1");
    fprintf(f, "-q, --quiet");
    sgr(f, "22");
    fprintf(f, "                 ");
    sgr(f, "2");
    fprintf(f, "Suppress status messages on stderr");
    sgr(f, "22");
    fprintf(f, "\n");

    /* output channels */
    fprintf(f, "\n");
    sgr(f, "1");
    fprintf(f, "Output:");
    sgr(f, "22");
    fprintf(f, "\n");

    fprintf(f, "  ");
    sgr(f, "2");
    fprintf(f, "ls, has, help");
    sgr(f, "22");
    fprintf(f, "  write to ");
    sgr(f, "1");
    fprintf(f, "stderr");
    sgr(f, "22");
    fprintf(f, " (fd 2) only\n");

    fprintf(f, "  ");
    sgr(f, "2");
    fprintf(f, "add, remove, trim");
    sgr(f, "22");
    fprintf(f, "  new PATH on ");
    sgr(f, "1");
    fprintf(f, "stdout");
    sgr(f, "22");
    fprintf(f, " (fd 1), status on ");
    sgr(f, "1");
    fprintf(f, "stderr");
    sgr(f, "22");
    fprintf(f, " (fd 2)\n");

    /* integration examples */
    fprintf(f, "\n");
    sgr(f, "1");
    fprintf(f, "Examples:");
    sgr(f, "22");
    fprintf(f, "\n");

    fprintf(f, "    ");
    sgr(f, "1");
    fprintf(f, "PATH=$(mpath add .)");
    sgr(f, "22");
    fprintf(f, "              ");
    sgr(f, "2");
    fprintf(f, "capture stdout, status visible");
    sgr(f, "22");
    fprintf(f, "\n");

    fprintf(f, "    ");
    sgr(f, "1");
    fprintf(f, "PATH=$(mpath trim 2>/dev/null)");
    sgr(f, "22");
    fprintf(f, "    ");
    sgr(f, "2");
    fprintf(f, "capture stdout, suppress status");
    sgr(f, "22");
    fprintf(f, "\n");

    fprintf(f, "    ");
    sgr(f, "1");
    fprintf(f, "PATH=$(mpath -q remove /old/dir)");
    sgr(f, "22");
    fprintf(f, "  ");
    sgr(f, "2");
    fprintf(f, "same, using -q flag");
    sgr(f, "22");
    fprintf(f, "\n");

    fprintf(f, "    ");
    sgr(f, "1");
    fprintf(f, "mpath has /usr/bin && echo ok");
    sgr(f, "22");
    fprintf(f, "    ");
    sgr(f, "2");
    fprintf(f, "test via exit code");
    sgr(f, "22");
    fprintf(f, "\n");
}

/* ------------------------------------------------------------------ */
/* Grouped listing helpers                                             */
/* ------------------------------------------------------------------ */

#define KEY_MAX 256

/*
 * Compute a grouping key for a PATH entry.  HOME-relative paths
 * get "~"; everything else gets the first two directory components
 * (e.g. /opt/homebrew).  Short paths like /bin or /usr/bin are
 * their own key (and will be displayed as singletons).
 */
static void group_key_for(const char *path, const char *home,
                          char *key, size_t keylen)
{
    const char *p;
    int slashes;
    size_t klen;

    /* HOME prefix -> ~ */
    if (home && *home) {
        size_t hlen = strlen(home);
        if (strncmp(path, home, hlen) == 0 &&
            (path[hlen] == '/' || path[hlen] == '\0')) {
            key[0] = '~';
            key[1] = '\0';
            return;
        }
    }

    /* Walk to second internal slash: /a/b/c -> stop at /c */
    slashes = 0;
    for (p = path; *p; p++) {
        if (*p == '/' && p != path) {
            slashes++;
            if (slashes == 2)
                break;
        }
    }

    klen = (size_t)(p - path);
    if (klen == 0)
        klen = strlen(path);
    if (klen >= keylen)
        klen = keylen - 1;
    memcpy(key, path, klen);
    key[klen] = '\0';
}

/* Strip a group prefix to produce a relative path */
static const char *strip_prefix(const char *entry, const char *key,
                                const char *home)
{
    size_t skip;

    if (key[0] == '~' && key[1] == '\0' && home)
        skip = strlen(home);
    else
        skip = strlen(key);

    if (strlen(entry) > skip && entry[skip] == '/')
        return entry + skip + 1;
    return entry;
}

static void cmd_ls_grouped(char **entries, int count)
{
    static char keys[MAX_ENTRIES][KEY_MAX];
    const char *rels[MAX_ENTRIES];
    int used[MAX_ENTRIES];
    int grp[MAX_ENTRIES];
    int grp_count;
    const char *home;
    int cols, rows;
    int i, j, total_lines, prev_multi;
    int indent = 2;
    FILE *out;

    home = getenv("HOME");
    get_term_size(&cols, &rows);

    for (i = 0; i < count; i++) {
        group_key_for(entries[i], home, keys[i], KEY_MAX);
        used[i] = 0;
    }

    /* Count output lines (multi-column aware) for pager */
    total_lines = 0;
    {
        int tmp[MAX_ENTRIES];
        int gn = 0;
        int pm = 0;

        for (i = 0; i < count; i++)
            tmp[i] = 0;

        for (i = 0; i < count; i++) {
            int n = 0;
            int mw = 0;
            if (tmp[i]) continue;
            for (j = i; j < count; j++) {
                if (!tmp[j] && strcmp(keys[i], keys[j]) == 0) {
                    const char *r = strip_prefix(entries[j],
                                                 keys[i], home);
                    int len = (int)strlen(r);
                    if (len > mw) mw = len;
                    n++;
                    tmp[j] = 1;
                }
            }
            if (n == 1) {
                if (pm) total_lines++;
                total_lines += 1;
                pm = 0;
            } else {
                int cw = mw + 2;
                int avail = cols - indent;
                int nc = avail / cw;
                int nr;
                if (nc < 1) nc = 1;
                nr = (n + nc - 1) / nc;
                if (gn > 0) total_lines++;
                total_lines += 1 + nr;
                pm = 1;
            }
            gn++;
        }
    }

    out = pager_start(total_lines);
    prev_multi = 0;

    for (i = 0; i < count; i++) {
        if (used[i]) continue;

        /* collect group members */
        grp_count = 0;
        for (j = i; j < count; j++) {
            if (!used[j] && strcmp(keys[i], keys[j]) == 0) {
                grp[grp_count++] = j;
                used[j] = 1;
            }
        }

        if (grp_count == 1) {
            /* singleton: full path, colored by existence */
            int exists = dir_exists(entries[grp[0]]);
            if (prev_multi)
                fprintf(out, "\n");
            if (exists)
                sgr(out, "34");
            else
                sgr(out, "2;9");
            fprintf(out, "%s", entries[grp[0]]);
            if (exists)
                sgr(out, "39");
            else
                sgr(out, "22;29");
            fprintf(out, "\n");
            prev_multi = 0;
        } else {
            /* group: heading + columnar relative paths */
            int max_w = 0;
            int col_w, ncols, nrows, r, c;
            int key_exists;

            /* resolve relative paths and find max width */
            for (j = 0; j < grp_count; j++) {
                int len;
                rels[j] = strip_prefix(entries[grp[j]],
                                       keys[i], home);
                len = (int)strlen(rels[j]);
                if (len > max_w) max_w = len;
            }

            col_w = max_w + 2;
            if (col_w < 1) col_w = 1;
            ncols = (cols - indent) / col_w;
            if (ncols < 1) ncols = 1;
            nrows = (grp_count + ncols - 1) / ncols;

            if (i > 0) fprintf(out, "\n");

            /* heading: color reflects prefix existence */
            if (keys[i][0] == '~' && keys[i][1] == '\0')
                key_exists = home ? dir_exists(home) : 0;
            else
                key_exists = dir_exists(keys[i]);

            if (key_exists) {
                sgr(out, "1;34");
                fprintf(out, "%s", keys[i]);
                sgr(out, "22;39");
            } else {
                sgr(out, "1;2;9");
                fprintf(out, "%s", keys[i]);
                sgr(out, "22;29");
            }
            sgr(out, "2");
            fprintf(out, " (%d)", grp_count);
            sgr(out, "22");
            fprintf(out, "\n");

            /* columnar layout (column-major, like ls) */
            for (r = 0; r < nrows; r++) {
                int p;
                for (p = 0; p < indent; p++)
                    fputc(' ', out);
                for (c = 0; c < ncols; c++) {
                    int gi = c * nrows + r;
                    int idx, exists, pad;
                    if (gi >= grp_count) break;
                    idx = grp[gi];
                    exists = dir_exists(entries[idx]);
                    if (!exists)
                        sgr(out, "2;9");
                    fprintf(out, "%s", rels[gi]);
                    if (!exists)
                        sgr(out, "22;29");
                    pad = col_w - (int)strlen(rels[gi]);
                    if (c < ncols - 1 && pad > 0) {
                        for (p = 0; p < pad; p++)
                            fputc(' ', out);
                    }
                }
                fprintf(out, "\n");
            }
            prev_multi = 1;
        }
    }

    pager_end();
}

/* ------------------------------------------------------------------ */
/* Subcommand: ls                                                      */
/* ------------------------------------------------------------------ */

static void cmd_ls(int argc, char **argv)
{
    const char *pathvar;
    char *entries[MAX_ENTRIES];
    int count, i;
    int one_per_line = 0;
    int long_fmt = 0;
    int grouped = 0;
    int cols, rows;
    FILE *out;

    for (i = 0; i < argc; i++) {
        if (strcmp(argv[i], "-1") == 0)
            one_per_line = 1;
        else if (strcmp(argv[i], "-l") == 0)
            long_fmt = 1;
        else if (strcmp(argv[i], "-r") == 0 ||
                 strcmp(argv[i], "--relative") == 0)
            grouped = 1;
    }

    pathvar = getenv("PATH");
    if (!pathvar || !*pathvar) {
        if (!quiet)
            fprintf(stderr, "(PATH is empty)\n");
        return;
    }

    count = path_split(pathvar, entries, MAX_ENTRIES);
    if (count == 0 || quiet)
        return;

    if (grouped) {
        cmd_ls_grouped(entries, count);
        return;
    }

    get_term_size(&cols, &rows);

    if (long_fmt) {
        out = pager_start(count);
        for (i = 0; i < count; i++) {
            int exists = dir_exists(entries[i]);
            fprintf(out, " %3d  ", i + 1);
            if (exists) {
                sgr(out, "32");
                fprintf(out, "+");
                sgr(out, "39");
            } else {
                sgr(out, "2;9");
                fprintf(out, "-");
                sgr(out, "22;29");
            }
            fprintf(out, "  ");
            if (!exists)
                sgr(out, "2;9");
            fprintf(out, "%s", entries[i]);
            if (!exists)
                sgr(out, "22;29");
            fprintf(out, "\n");
        }
        pager_end();
    } else if (one_per_line) {
        out = pager_start(count);
        for (i = 0; i < count; i++) {
            if (!dir_exists(entries[i]))
                sgr(out, "2;9");
            fprintf(out, "%s", entries[i]);
            if (!dir_exists(entries[i]))
                sgr(out, "22;29");
            fprintf(out, "\n");
        }
        pager_end();
    } else {
        /* multi-column layout */
        int max_width = 0;
        int col_width, num_cols, r, c, num_rows;

        for (i = 0; i < count; i++) {
            int len = (int)strlen(entries[i]);
            if (len > max_width)
                max_width = len;
        }

        col_width = max_width + 2;
        if (col_width < 1) col_width = 1;
        num_cols = cols / col_width;
        if (num_cols < 1) num_cols = 1;
        num_rows = (count + num_cols - 1) / num_cols;

        out = pager_start(num_rows);
        for (r = 0; r < num_rows; r++) {
            for (c = 0; c < num_cols; c++) {
                int idx = c * num_rows + r;
                int pad;
                if (idx >= count)
                    break;
                if (!dir_exists(entries[idx]))
                    sgr(out, "2;9");
                fprintf(out, "%s", entries[idx]);
                if (!dir_exists(entries[idx]))
                    sgr(out, "22;29");
                pad = col_width - (int)strlen(entries[idx]);
                if (c < num_cols - 1 && pad > 0) {
                    int p;
                    for (p = 0; p < pad; p++)
                        fputc(' ', out);
                }
            }
            fprintf(out, "\n");
        }
        pager_end();
    }
}

/* ------------------------------------------------------------------ */
/* Subcommand: has                                                     */
/* ------------------------------------------------------------------ */

static int cmd_has(const char *dir)
{
    const char *pathvar;
    char *entries[MAX_ENTRIES];
    char resolved[PATH_MAX];
    int count, i;

    if (!dir) {
        err_msg("has: missing directory argument");
        return 1;
    }

    if (resolve_path(dir, resolved, sizeof(resolved)) != 0) {
        err_msg("has: cannot resolve path");
        return 1;
    }

    pathvar = getenv("PATH");
    if (!pathvar) pathvar = "";
    count = path_split(pathvar, entries, MAX_ENTRIES);

    for (i = 0; i < count; i++) {
        char entry_resolved[PATH_MAX];
        const char *cmp = entries[i];

        /* try to resolve the PATH entry too for accurate comparison */
        if (resolve_path(entries[i], entry_resolved, sizeof(entry_resolved)) == 0)
            cmp = entry_resolved;

        if (strcmp(cmp, resolved) == 0) {
            if (!quiet) {
                sgr(stderr, "32");
                fprintf(stderr, "yes");
                sgr(stderr, "39");
                fprintf(stderr, "  %s\n", resolved);
            }
            return 0;
        }
    }

    if (!quiet) {
        sgr(stderr, "31");
        fprintf(stderr, "no");
        sgr(stderr, "39");
        fprintf(stderr, "   %s\n", resolved);
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Subcommand: add                                                     */
/* ------------------------------------------------------------------ */

static int cmd_add(const char *dir)
{
    const char *pathvar;
    char *entries[MAX_ENTRIES];
    char resolved[PATH_MAX];
    int count, i;

    if (!dir) {
        err_msg("add: missing directory argument");
        return 1;
    }

    if (resolve_path(dir, resolved, sizeof(resolved)) != 0) {
        err_msg("add: cannot resolve path");
        return 1;
    }

    pathvar = getenv("PATH");
    if (!pathvar) pathvar = "";
    count = path_split(pathvar, entries, MAX_ENTRIES);

    /* check if already present */
    for (i = 0; i < count; i++) {
        char entry_resolved[PATH_MAX];
        const char *cmp = entries[i];

        if (resolve_path(entries[i], entry_resolved, sizeof(entry_resolved)) == 0)
            cmp = entry_resolved;

        if (strcmp(cmp, resolved) == 0) {
            /* print current PATH unchanged */
            pathvar = getenv("PATH");
            if (pathvar)
                printf("%s", pathvar);
            if (!quiet) {
                status_sep();
                sgr(stderr, "2");
                fprintf(stderr, "already in PATH: %s", resolved);
                sgr(stderr, "22");
                fprintf(stderr, "\n");
            }
            return 0;
        }
    }

    /* re-read PATH since path_split mutated the static buffer */
    pathvar = getenv("PATH");
    if (pathvar && *pathvar)
        printf("%s:%s", pathvar, resolved);
    else
        printf("%s", resolved);

    if (!quiet) {
        status_sep();
        sgr(stderr, "1;32");
        fprintf(stderr, "added");
        sgr(stderr, "22;39");
        fprintf(stderr, " %s\n", resolved);
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Subcommand: remove                                                  */
/* ------------------------------------------------------------------ */

static int cmd_remove(const char *dir)
{
    const char *pathvar;
    char *entries[MAX_ENTRIES];
    char *kept[MAX_ENTRIES];
    char resolved[PATH_MAX];
    char result[PATH_MAX * 4];
    int count, i, kept_count = 0, removed = 0;

    if (!dir) {
        err_msg("remove: missing directory argument");
        return 1;
    }

    if (resolve_path(dir, resolved, sizeof(resolved)) != 0) {
        err_msg("remove: cannot resolve path");
        return 1;
    }

    pathvar = getenv("PATH");
    if (!pathvar) pathvar = "";
    count = path_split(pathvar, entries, MAX_ENTRIES);

    for (i = 0; i < count; i++) {
        char entry_resolved[PATH_MAX];
        const char *cmp = entries[i];

        if (resolve_path(entries[i], entry_resolved, sizeof(entry_resolved)) == 0)
            cmp = entry_resolved;

        if (strcmp(cmp, resolved) == 0) {
            removed++;
        } else {
            kept[kept_count++] = entries[i];
        }
    }

    path_join(kept, kept_count, result, sizeof(result));
    printf("%s", result);

    if (!quiet) {
        status_sep();
        if (removed) {
            sgr(stderr, "1;32");
            fprintf(stderr, "removed");
            sgr(stderr, "22;39");
            fprintf(stderr, " %s", resolved);
            if (removed > 1) {
                sgr(stderr, "2");
                fprintf(stderr, " (%d entries)", removed);
                sgr(stderr, "22");
            }
            fprintf(stderr, "\n");
        } else {
            sgr(stderr, "2");
            fprintf(stderr, "not in PATH: %s", resolved);
            sgr(stderr, "22");
            fprintf(stderr, "\n");
        }
    }

    return 0;
}

/* ------------------------------------------------------------------ */
/* Subcommand: trim                                                    */
/* ------------------------------------------------------------------ */

static int is_duplicate(char **kept, int kept_count, const char *entry)
{
    int i;
    char a_resolved[PATH_MAX], b_resolved[PATH_MAX];
    const char *a;

    if (resolve_path(entry, a_resolved, sizeof(a_resolved)) == 0)
        a = a_resolved;
    else
        a = entry;

    for (i = 0; i < kept_count; i++) {
        const char *b;
        if (resolve_path(kept[i], b_resolved, sizeof(b_resolved)) == 0)
            b = b_resolved;
        else
            b = kept[i];
        if (strcmp(a, b) == 0)
            return 1;
    }
    return 0;
}

static int cmd_trim(void)
{
    const char *pathvar;
    char *entries[MAX_ENTRIES];
    char *kept[MAX_ENTRIES];
    char out[PATH_MAX * 4];
    int count, i, kept_count = 0, removed = 0, dupes = 0;

    pathvar = getenv("PATH");
    if (!pathvar) pathvar = "";
    count = path_split(pathvar, entries, MAX_ENTRIES);

    for (i = 0; i < count; i++) {
        if (!dir_exists(entries[i])) {
            removed++;
        } else if (is_duplicate(kept, kept_count, entries[i])) {
            dupes++;
        } else {
            kept[kept_count++] = entries[i];
        }
    }

    path_join(kept, kept_count, out, sizeof(out));
    printf("%s", out);

    if (!quiet) {
        status_sep();
        if (removed || dupes) {
            sgr(stderr, "1;32");
            fprintf(stderr, "trimmed");
            sgr(stderr, "22;39");
            if (removed)
                fprintf(stderr, " %d non-existent", removed);
            if (removed && dupes)
                fprintf(stderr, ",");
            if (dupes)
                fprintf(stderr, " %d duplicate%s", dupes,
                        dupes == 1 ? "" : "s");
            fprintf(stderr, "\n");
        } else {
            sgr(stderr, "2");
            fprintf(stderr, "nothing to trim");
            sgr(stderr, "22");
            fprintf(stderr, "\n");
        }
    }

    return 0;
}

/* ------------------------------------------------------------------ */
/* Main                                                                */
/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    const char *cmd;
    int i, j;

    /* extract global -q/--quiet flag from anywhere in argv */
    quiet = 0;
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-q") == 0 || strcmp(argv[i], "--quiet") == 0) {
            quiet = 1;
            for (j = i; j < argc - 1; j++)
                argv[j] = argv[j + 1];
            argc--;
            i--;
        }
    }

    if (argc < 2 || strcmp(argv[1], "help") == 0 ||
        strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0) {
        cmd_help();
        return 0;
    }

    cmd = argv[1];

    if (strcmp(cmd, "ls") == 0) {
        cmd_ls(argc - 2, argv + 2);
        return 0;
    }
    if (strcmp(cmd, "has") == 0) {
        return cmd_has(argc > 2 ? argv[2] : NULL);
    }
    if (strcmp(cmd, "add") == 0) {
        return cmd_add(argc > 2 ? argv[2] : NULL);
    }
    if (strcmp(cmd, "remove") == 0) {
        return cmd_remove(argc > 2 ? argv[2] : NULL);
    }
    if (strcmp(cmd, "trim") == 0) {
        return cmd_trim();
    }

    err_msg("unknown command");
    fprintf(stderr, "Run 'mpath help' for usage.\n");
    return 1;
}
