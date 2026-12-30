#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "nw_shell.h"
#include "nw_ui.h"
#include "nw_lib.h"
#include "nw_input.h"
#include "nw_irq.h"
#include "nw_io.h"
#include "nw_video.h"
#include "nw_apps.h"
#include "nwfs.h"
#include "task.h"
#include "drivers.h"
#include "mem.h"
#include "block.h"
#include "nw_bsod.h"
#include "ps2.h"
#include "nw_elf.h"

/* --- variable support -------------------------------------------------- */
#define VAR_MAX 32
#define VAR_NAME_LEN 32
static char g_vars[VAR_MAX][VAR_NAME_LEN + 1];
static char g_varvals[VAR_MAX][TERM_MAX_COLS + 1];
static char g_posargs[10][64]; /* $0..$9 script positional args */

int k_streq(const char *a, const char *b);
int k_strlen(const char *s);
void k_strncpy(char *dst, const char *src, int n);
char *k_strcat(char *dst, const char *src);
int k_strbeg(const char *s, const char *pref);
int k_strchr_idx(const char *s, int c);
void k_strchr(char *d, const char *s, int c);

static int term_is_name_char(char c, int first) {
    if (c == '_') return 1;
    if (c >= 'A' && c <= 'Z') return 1;
    if (c >= 'a' && c <= 'z') return 1;
    if (!first && c >= '0' && c <= '9') return 1;
    return 0;
}

static void term_var_set(const char *name, const char *val) {
    int i, freei = -1;
    if (!name || !name[0]) return;
    for (i = 0; i < VAR_MAX; i++) {
        if (g_vars[i][0] && k_streq(g_vars[i], name)) {
            k_strncpy(g_varvals[i], val ? val : "", TERM_MAX_COLS);
            g_varvals[i][TERM_MAX_COLS] = 0;
            return;
        }
        if (!g_vars[i][0] && freei < 0) freei = i;
    }
    if (freei < 0) freei = 0; /* fallback: overwrite first slot */
    k_strncpy(g_vars[freei], name, VAR_NAME_LEN);
    g_vars[freei][VAR_NAME_LEN] = 0;
    k_strncpy(g_varvals[freei], val ? val : "", TERM_MAX_COLS);
    g_varvals[freei][TERM_MAX_COLS] = 0;
}

static const char *term_var_get(const char *name) {
    int i;
    if (!name || !name[0]) return "";
    for (i = 0; i < VAR_MAX; i++) {
        if (g_vars[i][0] && k_streq(g_vars[i], name)) return g_varvals[i];
    }
    return "";
}

static void term_posarg_set(int idx, const char *val) {
    if (idx < 0 || idx > 9) return;
    k_strncpy(g_posargs[idx], val ? val : "", 63);
    g_posargs[idx][63] = 0;
}

static int term_var_expand(const char *input, char *output, int maxlen) {
    int o = 0;
    int i = 0;
    if (!input || !output || maxlen <= 0) return 0;
    while (input[i] && o < maxlen - 1) {
        if (input[i] == '$') {
            if (input[i + 1] >= '0' && input[i + 1] <= '9') {
                int idx = input[i + 1] - '0';
                const char *v = g_posargs[idx];
                while (*v && o < maxlen - 1) output[o++] = *v++;
                i += 2;
                continue;
            }
            if (term_is_name_char(input[i + 1], 1)) {
                char name[VAR_NAME_LEN + 1];
                int ni = 0;
                int j = i + 1;
                while (term_is_name_char(input[j], ni == 0) && ni < VAR_NAME_LEN) {
                    name[ni++] = input[j++];
                }
                name[ni] = 0;
                {
                    const char *v = term_var_get(name);
                    while (*v && o < maxlen - 1) output[o++] = *v++;
                }
                i = j;
                continue;
            }
            /* lone '$' */
            output[o++] = input[i++];
        } else {
            output[o++] = input[i++];
        }
    }
    output[o] = 0;
    return o;
}

/* --- nwsh command table and executor -------------------------------------- */
const Cmd TERM_CMDS[TERM_NCMD] = {
    { "help",   "help" },
    { "info",   "sys info" },
    { "ver",    "version" },
    { "clear",  "clear" },
    { "scan",   "scan floppy" },
    { "echo",   "echo [text] [> file]" },
    { "set",    "set [VAR value]     list/set variables" },
    { "run",    "run <file.sh>" },
    { "elf",    "elf <file.elf> run ELF32 in ring 3" },
    { "if",     "if COND THEN...END  conditional execution" },
    { "for",    "for VAR IN list...done  loop"} ,
    { "while",  "while COND...done   loop while condition true"} ,
    { "time",   "time" },
    { "date",   "date" },
    { "uptime", "uptime" },
    { "mem",    "memory" },
    { "ls",     "list NWFS files" },
    { "cat",    "cat <file>" },
    { "rm",     "rm <file>" },
    { "df",     "disk usage" },
    { "fsck",   "check NWFS" },
    { "clone_test","clone dry-run" },
    { "hddinfo","ATA HDD status" },
    { "hdd_test","ATA HDD write/read test" },
    { "open",   "open app" },
    { "res",    "resolution" },
    { "theme",  "theme" },
    { "beep",   "beep <hz> <ms>" },
    { "devices","devices" },
    { "lspci",  "pci" },
    { "lsusb",  "usb" },
    { "net",    "network" },
    { "ping",   "ping" },
    { "dns",    "dns" },
    { "ps",     "list tasks" },
    { "kill",   "kill <pid>" },
    { "about",  "about" },
    { "bsod",   "bsod <kind> test BSOD" },
    { "reboot", "reboot" },
    { "shutdown", "shutdown" }
};

/* Script support (v1.9+): run a .sh file from NWFS.
 * Supports: sequential commands, # comments, blank lines,
 * $VAR/$1..$9 expansion, if/then/else/end, for..in..done, while..done. */
#define SCRIPT_MAX_DEPTH 4
#define SCRIPT_MAX_LINES 128
#define SCRIPT_MAX_ITERS 1000
static int g_script_depth = 0;

static void term_trim(char *s) {
    int i = 0, j = 0, n;
    while (s[i] == ' ' || s[i] == '\t') i++;
    if (i > 0) {
        while (s[i]) s[j++] = s[i++];
        s[j] = 0;
    }
    n = k_strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r')) s[--n] = 0;
}

static int term_parse_nwfs_path(const char *arg, uint8_t *out_dir, char *out_name, int out_name_max) {
    const char *name = arg;
    uint8_t dir = NWFS_DIR_HOME;
    if (!arg || !arg[0]) { if (out_name_max > 0) out_name[0] = 0; *out_dir = dir; return 0; }
    if (arg[0] == '/') {
        const char *slash = arg + 1;
        while (*slash && *slash != '/') slash++;
        if (*slash == '/') {
            int n = (int)(slash - (arg + 1));
            if (n == 3 && k_strbeg(arg + 1, "sys")) dir = NWFS_DIR_SYS;
            else if (n == 4 && k_strbeg(arg + 1, "home")) dir = NWFS_DIR_HOME;
            else if (n == 5 && k_strbeg(arg + 1, "cache")) dir = NWFS_DIR_CACHE;
            else return -1;
            name = slash + 1;
        } else {
            /* /name -> home/name */
            name = arg + 1;
            dir = NWFS_DIR_HOME;
        }
    } else {
        dir = NWFS_DIR_HOME;
        name = arg;
    }
    if (!name[0]) { if (out_name_max > 0) out_name[0] = 0; *out_dir = dir; return 0; }
    k_strncpy(out_name, name, out_name_max - 1);
    out_name[out_name_max - 1] = 0;
    *out_dir = dir;
    return 1;
}

static int term_eval_cond(const char *cond_in) {
    char cond[TERM_MAX_COLS + 1];
    char left[TERM_MAX_COLS + 1];
    char right[TERM_MAX_COLS + 1];
    const char *p;
    int i = 0, j = 0;
    k_strncpy(cond, cond_in ? cond_in : "", TERM_MAX_COLS);
    cond[TERM_MAX_COLS] = 0;
    term_trim(cond);
    /* expand variables in condition */
    {
        char exp[TERM_MAX_COLS + 1];
        term_var_expand(cond, exp, TERM_MAX_COLS + 1);
        k_strncpy(cond, exp, TERM_MAX_COLS);
        cond[TERM_MAX_COLS] = 0;
        term_trim(cond);
    }
    if (!cond[0]) return 0;

    /* -f <path> */
    if (cond[0] == '-' && cond[1] == 'f' && (cond[2] == ' ' || cond[2] == '\t' || cond[2] == 0)) {
        uint8_t dir;
        char name[NWFS_NAME_LEN + 1];
        nwfs_entry_t ent;
        p = cond + 2;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) return 0;
        if (term_parse_nwfs_path(p, &dir, name, NWFS_NAME_LEN + 1) < 0) return 0;
        if (!name[0]) return 0;
        return nwfs_stat_in(dir, name, &ent) == 1 ? 1 : 0;
    }

    /* find != or == */
    for (i = 0; cond[i]; i++) {
        if (cond[i] == '!' && cond[i + 1] == '=') {
            for (j = 0; j < i && j < TERM_MAX_COLS; j++) left[j] = cond[j];
            left[j] = 0; term_trim(left);
            p = cond + i + 2; while (*p == ' ' || *p == '\t') p++;
            k_strncpy(right, p, TERM_MAX_COLS); right[TERM_MAX_COLS] = 0; term_trim(right);
            return k_streq(left, right) ? 0 : 1;
        }
        if (cond[i] == '=' && cond[i + 1] == '=') {
            for (j = 0; j < i && j < TERM_MAX_COLS; j++) left[j] = cond[j];
            left[j] = 0; term_trim(left);
            p = cond + i + 2; while (*p == ' ' || *p == '\t') p++;
            k_strncpy(right, p, TERM_MAX_COLS); right[TERM_MAX_COLS] = 0; term_trim(right);
            return k_streq(left, right) ? 1 : 0;
        }
    }

    /* truthy if not "0", "false" */
    if (k_streq(cond, "0") || k_streq(cond, "false")) return 0;
    return 1;
}

static int script_find_else_end(char lines[][TERM_MAX_COLS + 1], int start, int end, int *out_else, int *out_end) {
    int depth = 0;
    int i;
    *out_else = -1;
    *out_end = -1;
    for (i = start; i <= end; i++) {
        char t[TERM_MAX_COLS + 1];
        k_strncpy(t, lines[i], TERM_MAX_COLS); t[TERM_MAX_COLS] = 0; term_trim(t);
        if (k_strbeg(t, "if ") || k_streq(t, "if")) {
            depth++;
        } else if (k_streq(t, "else") && depth == 1 && *out_else < 0) {
            *out_else = i;
        } else if (k_streq(t, "end") || k_streq(t, "fi")) {
            if (depth > 0) {
                depth--;
                if (depth == 0) { *out_end = i; return 1; }
            }
        }
    }
    return 0;
}

static int script_find_done(char lines[][TERM_MAX_COLS + 1], int start, int end, int *out_done) {
    int depth = 0;
    int i;
    *out_done = -1;
    for (i = start; i <= end; i++) {
        char t[TERM_MAX_COLS + 1];
        k_strncpy(t, lines[i], TERM_MAX_COLS); t[TERM_MAX_COLS] = 0; term_trim(t);
        if (k_strbeg(t, "for ") || k_streq(t, "for") || k_strbeg(t, "while ") || k_streq(t, "while")) depth++;
        else if (k_streq(t, "done")) {
            if (depth > 0) {
                depth--;
                if (depth == 0) { *out_done = i; return 1; }
            }
        }
    }
    return 0;
}

static void script_exec_range(char lines[][TERM_MAX_COLS + 1], int start, int end, int *iter_budget);

static void script_exec_range(char lines[][TERM_MAX_COLS + 1], int start, int end, int *iter_budget) {
    int i = start;
    while (i <= end) {
        char line[TERM_MAX_COLS + 1];
        char t[TERM_MAX_COLS + 1];
        if (*iter_budget <= 0) { term_put("script: iteration limit reached", TC_RED); return; }
        (*iter_budget)--;
        k_strncpy(line, lines[i], TERM_MAX_COLS); line[TERM_MAX_COLS] = 0;
        term_trim(line);
        k_strncpy(t, line, TERM_MAX_COLS); t[TERM_MAX_COLS] = 0;

        if (t[0] == 0 || t[0] == '#') { i++; continue; }

        /* IF block */
        if (k_strbeg(t, "if ") || k_streq(t, "if")) {
            int else_idx = -1, end_idx = -1;
            char cond[TERM_MAX_COLS + 1];
            const char *p = t + 2;
            while (*p == ' ' || *p == '\t') p++;
            /* extract condition: up to " then" or whole rest */
            cond[0] = 0;
            {
                /* find " then" suffix */
                int k;
                int then_pos = -1;
                for (k = 0; p[k]; k++) {
                    if ((p[k] == ' ' || p[k] == '\t') &&
                        p[k+1]=='t' && p[k+2]=='h' && p[k+3]=='e' && p[k+4]=='n' &&
                        (p[k+5] == 0 || p[k+5] == ' ' || p[k+5] == '\t')) { then_pos = k; break; }
                }
                if (then_pos >= 0) {
                    int c = 0; for (k = 0; k < then_pos && c < TERM_MAX_COLS; k++) cond[c++] = p[k]; cond[c] = 0;
                } else {
                    k_strncpy(cond, p, TERM_MAX_COLS); cond[TERM_MAX_COLS] = 0;
                }
            }
            if (!script_find_else_end(lines, i, end, &else_idx, &end_idx)) {
                term_put("script: missing end for if", TC_RED);
                return;
            }
            if (term_eval_cond(cond)) {
                int body_end = (else_idx >= 0) ? (else_idx - 1) : (end_idx - 1);
                if (body_end >= i + 1) script_exec_range(lines, i + 1, body_end, iter_budget);
            } else if (else_idx >= 0) {
                if (end_idx - 1 >= else_idx + 1) script_exec_range(lines, else_idx + 1, end_idx - 1, iter_budget);
            }
            i = end_idx + 1;
            continue;
        }

        /* FOR block: for VAR in a b c */
        if (k_strbeg(t, "for ")) {
            int done_idx = -1;
            char varname[VAR_NAME_LEN + 1];
            char listbuf[TERM_MAX_COLS + 1];
            const char *p = t + 4;
            int vi = 0;
            while (*p == ' ' || *p == '\t') p++;
            while (*p && *p != ' ' && *p != '\t' && vi < VAR_NAME_LEN) varname[vi++] = *p++;
            varname[vi] = 0;
            while (*p == ' ' || *p == '\t') p++;
            if (k_strbeg(p, "in ")) p += 3;
            else if (k_strbeg(p, "in\t")) p += 3;
            while (*p == ' ' || *p == '\t') p++;
            /* expand list now */
            term_var_expand(p, listbuf, TERM_MAX_COLS + 1);
            if (!script_find_done(lines, i + 1, end, &done_idx)) {
                term_put("script: missing done for for", TC_RED);
                return;
            }
            {
                /* iterate words in listbuf */
                char *wp = listbuf;
                int local_iters = 0;
                while (*wp) {
                    char word[64];
                    int wi = 0;
                    while (*wp == ' ' || *wp == '\t') wp++;
                    if (!*wp) break;
                    while (*wp && *wp != ' ' && *wp != '\t' && wi < 63) word[wi++] = *wp++;
                    word[wi] = 0;
                    term_var_set(varname, word);
                    local_iters++;
                    if (local_iters > SCRIPT_MAX_ITERS || *iter_budget <= 0) {
                        term_put("script: for iteration limit reached", TC_RED);
                        *iter_budget = 0;
                        return;
                    }
                    if (done_idx - 1 >= i + 1) script_exec_range(lines, i + 1, done_idx - 1, iter_budget);
                    if (*iter_budget <= 0) return;
                }
            }
            i = done_idx + 1;
            continue;
        }

        /* WHILE block */
        if (k_strbeg(t, "while ")) {
            int done_idx = -1;
            char cond[TERM_MAX_COLS + 1];
            const char *p = t + 6;
            int local_iters = 0;
            while (*p == ' ' || *p == '\t') p++;
            k_strncpy(cond, p, TERM_MAX_COLS); cond[TERM_MAX_COLS] = 0;
            if (!script_find_done(lines, i + 1, end, &done_idx)) {
                term_put("script: missing done for while", TC_RED);
                return;
            }
            while (term_eval_cond(cond)) {
                local_iters++;
                if (local_iters > SCRIPT_MAX_ITERS || *iter_budget <= 0) {
                    term_put("script: while iteration limit reached", TC_RED);
                    *iter_budget = 0;
                    return;
                }
                if (done_idx - 1 >= i + 1) script_exec_range(lines, i + 1, done_idx - 1, iter_budget);
                if (*iter_budget <= 0) return;
            }
            i = done_idx + 1;
            continue;
        }

        /* normal command line (expansion is done in term_exec_str) */
        term_exec_str(line, 1);
        i++;
    }
}

static void term_script_run(const char *arg) {
    static uint8_t sbuf[NWFS_MAX_SIZE + 1];
    static char s_lines[SCRIPT_MAX_LINES][TERM_MAX_COLS + 1];
    uint16_t sz = 0;
    uint8_t dir = NWFS_DIR_HOME;
    char namebuf[NWFS_NAME_LEN + 1];
    char argline[TERM_MAX_COLS + 1];
    char script_name[NWFS_NAME_LEN + 1];
    char saved_pos[10][64];
    const char *name = 0;
    const char *p;
    int r;
    int argc = 0;
    int i;
    int line_count = 0;

    if (!arg || !arg[0]) { term_put("Usage: run <file.sh> [args...]", TC_AMBER); return; }
    if (g_script_depth >= SCRIPT_MAX_DEPTH) { term_put("run: script nesting too deep", TC_RED); return; }

    /* split script name and args */
    k_strncpy(argline, arg, TERM_MAX_COLS); argline[TERM_MAX_COLS] = 0;
    p = argline;
    while (*p == ' ' || *p == '\t') p++;
    i = 0;
    while (*p && *p != ' ' && *p != '\t' && i < NWFS_NAME_LEN) script_name[i++] = *p++;
    script_name[i] = 0;
    while (*p == ' ' || *p == '\t') p++;

    /* save all positional args */
    for (i = 0; i < 10; i++) { k_strncpy(saved_pos[i], g_posargs[i], 63); saved_pos[i][63] = 0; }

    /* parse positional args */
    {
        char *ap = (char *)p;
        while (*ap && argc < 9) {
            char tmp[64];
            int ti = 0;
            while (*ap == ' ' || *ap == '\t') ap++;
            if (!*ap) break;
            while (*ap && *ap != ' ' && *ap != '\t' && ti < 63) tmp[ti++] = *ap++;
            tmp[ti] = 0;
            argc++;
            term_posarg_set(argc, tmp);
        }
    }
    term_posarg_set(0, script_name);
    for (i = argc + 1; i < 10; i++) term_posarg_set(i, "");

    /* resolve path */
    namebuf[0] = 0;
    if (script_name[0] == '/') {
        if (term_parse_nwfs_path(script_name, &dir, namebuf, NWFS_NAME_LEN + 1) < 0) {
            term_put("run: unknown directory (use /sys, /home or /cache)", TC_RED);
            goto restore_args;
        }
        name = namebuf;
        if (!name[0]) { term_put("Usage: run <file.sh> [args...]", TC_AMBER); goto restore_args; }
        r = nwfs_load_in(dir, name, sbuf, NWFS_MAX_SIZE, &sz);
    } else {
        static const uint8_t dirs[3] = { NWFS_DIR_HOME, NWFS_DIR_SYS, NWFS_DIR_CACHE };
        int d;
        name = script_name;
        r = -1;
        for (d = 0; d < 3; d++) {
            r = nwfs_load_in(dirs[d], name, sbuf, NWFS_MAX_SIZE, &sz);
            if (r == 1) { dir = dirs[d]; break; }
        }
    }
    if (r == -1) { term_put("run: script not found in NWFS (/home /sys /cache)", TC_RED); goto restore_args; }
    if (r != 1) { term_put("run: cannot read script", TC_RED); goto restore_args; }

    {
        char out[TERM_MAX_COLS + 1];
        out[0] = 0; k_append(out, "Run /"); k_append(out, nwfs_dir_name(dir)); k_append_ch(out, '/');
        k_append(out, name); k_append(out, " ("); k_append_uint(out, (uint32_t)sz); k_append(out, " bytes)");
        term_put(out, TC_CYAN);
    }

    /* parse lines */
    line_count = 0;
    {
        uint16_t pos = 0;
        while (pos < sz && line_count < SCRIPT_MAX_LINES) {
            int li = 0;
            uint16_t startp = pos;
            uint16_t endp2;
            while (pos < sz && sbuf[pos] != '\n') pos++;
            endp2 = pos;
            if (pos < sz && sbuf[pos] == '\n') pos++;
            if (endp2 > startp && sbuf[endp2 - 1] == '\r') endp2--;
            while (startp < endp2 && li < TERM_MAX_COLS) {
                uint8_t c = sbuf[startp++];
                s_lines[line_count][li++] = (char)((c >= 32 && c < 127) ? c : ' ');
            }
            s_lines[line_count][li] = 0;
            /* keep line (even comments/empty? we skip at exec) */
            line_count++;
        }
    }

    g_script_depth++;
    {
        int budget = SCRIPT_MAX_ITERS;
        script_exec_range(s_lines, 0, line_count - 1, &budget);
    }
    g_script_depth--;
    term_put("Script finished.", TC_DIM);

restore_args:
    for (i = 0; i < 10; i++) {
        k_strncpy(g_posargs[i], saved_pos[i], 63);
        g_posargs[i][63] = 0;
    }
}

void term_exec_str(const char *input, int from_script) {
    char line[TERM_MAX_COLS + 1];
    char cmd[TERM_MAX_COLS + 1];
    char expanded[TERM_MAX_COLS + 1];
    char *sp;
    const char *arg;
    int i, k;

    line[0] = 0;
    if (from_script) { k_append(line, "> "); k_append(line, input); term_push(line, TC_DIM); }
    else { k_strcpy(line, STR_PROMPT); k_append(line, input); term_push(line, TC_ECHO); }
    term_scroll = 0;

    /* expand $VAR / $1..$9 before parsing */
    term_var_expand(input ? input : "", expanded, TERM_MAX_COLS + 1);

    i = 0; while (expanded[i] == ' ') i++;
    k_strncpy(cmd, expanded + i, TERM_MAX_COLS);
    cmd[TERM_MAX_COLS] = 0;
    { int n = k_strlen(cmd); while (n > 0 && cmd[n - 1] == ' ') cmd[--n] = 0; }
    if (cmd[0] && !from_script) term_add_history(cmd);

    sp = cmd; while (*sp && *sp != ' ') sp++;
    if (*sp) { *sp = 0; arg = sp + 1; while (*arg == ' ') arg++; } else arg = sp;

    if (cmd[0] == 0) {
        /* empty line: prompt only */
    } else if (k_streq(cmd, "help")) {
        term_put("NWdisketteOS shell (nwsh) - built-in commands:", TC_AMBER);
        for (k = 0; k < TERM_NCMD; k++) {
            char out[TERM_MAX_COLS + 1];
            int pad;
            out[0] = 0; k_append(out, "  "); k_append(out, TERM_CMDS[k].name);
            pad = 10 - k_strlen(TERM_CMDS[k].name);
            while (pad-- > 0) k_append_ch(out, ' ');
            k_append(out, TERM_CMDS[k].desc);
            term_put(out, TC_TEXT);
        }
        term_put("  ps        list tasks (PID/STATE/TICKS/NAME)", TC_TEXT);
        term_put("  kill <p>  kill task by PID", TC_TEXT);
        term_put("TAB completes a command, Up/Down browses history.", TC_DIM);
        term_put("Scripts: run <file.sh> (nwsh commands, # comments). echo text > file saves to /home.", TC_DIM);
    } else if (k_streq(cmd, "info")) {
        char out[TERM_MAX_COLS + 1];
        term_put("System information", TC_AMBER);
        term_put("  OS      : NWdisketteOS v1.0 (nwsh)", TC_TEXT);
        term_put("  CPU     : 32-bit x86 protected mode (Pentium class)", TC_TEXT);
        out[0] = 0; k_append(out, "  Video   : ");
        k_append_uint(out, (uint32_t)g_fb_w); k_append_ch(out, 'x'); k_append_uint(out, (uint32_t)g_fb_h);
        term_put(out, TC_TEXT);
        out[0] = 0; k_append(out, "  Logical : "); k_append_uint(out, (uint32_t)g_sw);
        k_append_ch(out, 'x'); k_append_uint(out, (uint32_t)g_sh);
        k_append(out, ", pitch "); k_append_uint(out, g_fb_pitch);
        k_append(out, ", DISPI "); k_append(out, (g_video_flags & 1) ? "on" : "off");
        term_put(out, TC_TEXT);
        term_put("  RAM     : 512 MB, backbuffer @ 0x04000000", TC_TEXT);
        term_put("  Floppy  : A: 1.44 MB, 3.5-inch boot disk", TC_TEXT);
        out[0]=0; k_append(out, "  Input   : PS/2 kbd+mouse");
        if (g_usb_kbd_active) k_append(out, " + USB HID keyboard");
        if (g_usb_mouse_active) k_append(out, " + USB HID mouse");
        term_put(out, TC_TEXT);
        out[0]=0; k_append(out, "  PCI/USB : "); k_append_uint(out,(uint32_t)g_pci_count); k_append(out," PCI devs, UHCI ");
        k_append(out, g_usb_uhci_ok ? "ok" : "no"); k_append(out,", USB devs "); k_append_uint(out,(uint32_t)g_usb_count);
        term_put(out, TC_TEXT);
        out[0] = 0; k_append(out, "  Network : "); k_append(out, g_nic_ok ? g_nic_name : "no NIC");
        if (g_nic_ok) { char mac[24], ips[20]; uint32_t ip,mask,gw,dns; net_format_mac(g_nic_mac,mac); net_get_ip(&ip,&mask,&gw,&dns); net_format_ip(ip,ips);
            k_append(out,"  MAC "); k_append(out,mac); k_append(out,"  IP "); k_append(out,ips); }
        term_put(out, TC_TEXT);
        out[0] = 0; k_append(out, "  Uptime  : "); fmt_uptime(out + 12);
        term_put(out, TC_TEXT);
        out[0] = 0; k_append(out, "  Kernel  : "); k_append_uint(out, kernel_size_bytes()); k_append(out, " bytes");
        term_put(out, TC_TEXT);
        nwfs_info_t nwfs_info_buf;
        term_put("  NWFS    : ", TC_DIM); k_append(out, "slots "); k_append_uint(out, nwfs_dir_quota(NWFS_DIR_HOME)); k_append(out, "/"); k_append_uint(out, NWFS_MAX_FILES);
        if (nwfs_info(&nwfs_info_buf)) {
            k_append(out, " files, "); k_append_uint(out, nwfs_info_buf.free_slots); k_append(out, " free");
        } else {
            k_append(out, " files, ? free");
        }
        term_put(out, TC_DIM);
    } else if (k_streq(cmd, "ver")) {
        term_put("NWdisketteOS 1.9 \"Adaptive Floppy\" (i386 protected mode)", TC_CYAN);
        term_put("Built from scratch in C + NASM. DISPI/VBE, double buffered.", TC_TEXT);
    } else if (k_streq(cmd, "clear") || k_streq(cmd, "cls")) {
        term_clear();
        return;
    } else if (k_streq(cmd, "scan")) {
        /* Real FDC sector scan (same approach as screen_bad_sectors) */
        const block_dev_t *fdd = block_get(BLK_FDD0);
        uint32_t total = (fdd && fdd->sector_count) ? fdd->sector_count : 2880u;
        uint8_t sec[512];
        uint16_t bad_list[32];
        uint16_t slow_list[32];
        int bad = 0, good = 0, slow = 0;
        int bad_n = 0, slow_n = 0;
        uint32_t t0 = nwos_ticks();
        uint32_t lba;
        char out[TERM_MAX_COLS + 1];
        char logbuf[512];

        out[0] = 0;
        k_append(out, "Scanning floppy A: (");
        k_append_uint(out, total);
        k_append(out, " sectors)...");
        term_put(out, TC_CYAN);

        for (lba = 0; lba < total; lba++) {
            uint32_t r0 = nwos_ticks();
            if (!fdc_read_lba(lba, sec, 1)) {
                bad++;
                if (bad_n < 32) bad_list[bad_n++] = (uint16_t)lba;
            } else {
                uint32_t dt = nwos_ticks() - r0;
                good++;
                /* slow sector: > 50 ms per sector (ticks are ms) */
                if (dt > 50u) {
                    slow++;
                    if (slow_n < 32) slow_list[slow_n++] = (uint16_t)lba;
                }
            }
        }

        {
            uint32_t elapsed = nwos_ticks() - t0;
            uint32_t sec_elapsed = elapsed / 1000u;
            uint32_t ms_part = elapsed % 1000u;
            uint32_t speed_kbps = 0;
            if (elapsed > 0) speed_kbps = (good * 512u) / elapsed; /* bytes/ms == KB/s */

            out[0] = 0;
            k_append(out, "Result: ");
            k_append_uint(out, (uint32_t)good);
            k_append(out, " good, ");
            k_append_uint(out, (uint32_t)bad);
            k_append(out, " bad, ");
            k_append_uint(out, (uint32_t)slow);
            k_append(out, " slow. Elapsed: ");
            k_append_uint(out, sec_elapsed);
            k_append(out, ".");
            k_append_uint(out, ms_part);
            k_append(out, "s, speed ~");
            k_append_uint(out, speed_kbps);
            k_append(out, " KB/s");
            term_put(out, (bad > 0 || slow > 0) ? TC_RED : TC_GREEN);

            /* List bad sectors */
            out[0] = 0;
            k_append(out, "Bad sectors: ");
            if (bad_n == 0) {
                k_append(out, "none");
            } else {
                int i;
                for (i = 0; i < bad_n; i++) {
                    if (i) k_append(out, ",");
                    k_append_uint(out, bad_list[i]);
                }
                if (bad > bad_n) k_append(out, ",...");
            }
            term_put(out, bad_n ? TC_RED : TC_GREEN);

            /* List slow sectors */
            out[0] = 0;
            k_append(out, "Slow sectors: ");
            if (slow_n == 0) {
                k_append(out, "none");
            } else {
                int i;
                for (i = 0; i < slow_n; i++) {
                    if (i) k_append(out, ",");
                    k_append_uint(out, slow_list[i]);
                }
                if (slow > slow_n) k_append(out, ",...");
            }
            term_put(out, slow_n ? TC_AMBER : TC_GREEN);

            if (bad == 0 && slow == 0) term_put("No bad/slow sectors detected.", TC_GREEN);
            else if (bad > 0) term_put("Found bad sectors! Run fsck to check integrity.", TC_AMBER);

            /* Save log report to /sys/scan.log via NWFS API */
            logbuf[0] = 0;
            k_append(logbuf, "scan good=");
            k_append_uint(logbuf, (uint32_t)good);
            k_append(logbuf, " bad=");
            k_append_uint(logbuf, (uint32_t)bad);
            k_append(logbuf, " slow=");
            k_append_uint(logbuf, (uint32_t)slow);
            k_append(logbuf, " elapsed_ms=");
            k_append_uint(logbuf, elapsed);
            k_append(logbuf, " speed_kbps=");
            k_append_uint(logbuf, speed_kbps);
            k_append(logbuf, "\n");
            if (bad_n > 0) {
                int i;
                k_append(logbuf, "bad=");
                for (i = 0; i < bad_n && k_strlen(logbuf) < 470; i++) {
                    if (i) k_append(logbuf, ",");
                    k_append_uint(logbuf, bad_list[i]);
                }
                k_append(logbuf, "\n");
            }
            if (slow_n > 0) {
                int i;
                k_append(logbuf, "slow=");
                for (i = 0; i < slow_n && k_strlen(logbuf) < 490; i++) {
                    if (i) k_append(logbuf, ",");
                    k_append_uint(logbuf, slow_list[i]);
                }
                k_append(logbuf, "\n");
            }
            {
                int sr = nwfs_save_in(NWFS_DIR_SYS, "scan.log", logbuf, (uint16_t)k_strlen(logbuf));
                if (sr > 0) term_put("Log saved to /sys/scan.log", TC_DIM);
                else term_put("Warning: could not save /sys/scan.log", TC_AMBER);
            }
        }
    } else if (k_streq(cmd, "echo")) {
        const char *gt = 0;
        const char *p2;
        for (p2 = arg; *p2; p2++) if (*p2 == '>') { gt = p2; break; }
        if (gt) {
            char text[TERM_MAX_COLS + 2];
            char fname[NWFS_NAME_LEN + 1];
            char fullpath[TERM_MAX_COLS + 1];
            uint8_t dir = NWFS_DIR_HOME;
            int ti = 0, fr;
            const char *s = arg;
            const char *path;
            while (s < gt && ti < TERM_MAX_COLS - 1) text[ti++] = *s++;
            while (ti > 0 && text[ti - 1] == ' ') ti--;
            text[ti++] = '\n';
            text[ti] = 0;
            path = gt + 1;
            while (*path == ' ' || *path == '\t') path++;
            if (term_parse_nwfs_path(path, &dir, fname, NWFS_NAME_LEN + 1) < 0 || !fname[0]) {
                term_put("echo: bad path (use /sys, /home or /cache)", TC_RED);
            } else {
                fullpath[0] = 0;
                k_append(fullpath, "/");
                k_append(fullpath, nwfs_dir_name(dir));
                k_append_ch(fullpath, '/');
                k_append(fullpath, fname);
                fr = nwfs_save_in(dir, fname, text, (uint16_t)ti);
                if (fr == 1) {
                    char out[TERM_MAX_COLS + 1];
                    out[0] = 0; k_append(out, "Saved "); k_append(out, fullpath);
                    k_append(out, " ("); k_append_uint(out, (uint32_t)ti); k_append(out, " bytes)");
                    term_put(out, TC_GREEN);
                } else if (fr == -2) term_put("echo: directory quota exceeded", TC_RED);
                else if (fr == -1) term_put("echo: no free NWFS slots", TC_RED);
                else term_put("echo: write error", TC_RED);
            }
        } else {
            term_put(arg[0] ? arg : "", TC_WHITE);
        }
    } else if (k_streq(cmd, "set")) {
        if (!arg[0]) {
            int found = 0;
            int vi;
            for (vi = 0; vi < VAR_MAX; vi++) {
                if (g_vars[vi][0]) {
                    char out[TERM_MAX_COLS + 1];
                    out[0] = 0;
                    k_append(out, g_vars[vi]);
                    k_append(out, "=");
                    k_append(out, g_varvals[vi]);
                    term_put(out, TC_TEXT);
                    found = 1;
                }
            }
            if (!found) term_put("(no variables set)", TC_DIM);
        } else {
            char varname[VAR_NAME_LEN + 1];
            char val[TERM_MAX_COLS + 1];
            int vi = 0, vii = 0;
            while (arg[vi] == ' ') vi++;
            while (arg[vi] && arg[vi] != ' ' && vi < VAR_NAME_LEN) varname[vii++] = arg[vi++];
            varname[vii] = 0;
            while (arg[vi] == ' ') vi++;
            {
                int ti = 0;
                while (arg[vi] && ti < TERM_MAX_COLS) { val[ti++] = arg[vi++]; }
                val[ti] = 0;
                term_var_set(varname, val);
                {
                    char out[TERM_MAX_COLS + 1];
                    out[0] = 0; k_append(out, varname); k_append(out, "="); k_append(out, val);
                    term_put(out, TC_GREEN);
                }
            }
        }
    } else if (k_streq(cmd, "if") || k_streq(cmd, "for") || k_streq(cmd, "while")) {
        term_put("Control flow is supported inside .sh scripts (run <file.sh>).", TC_AMBER);
        term_put("  if <cond> then ... [else ...] end", TC_DIM);
        term_put("  for VAR in <list> ... done", TC_DIM);
        term_put("  while <cond> ... done  (limit 1000)", TC_DIM);
    } else if (k_streq(cmd, "run") || k_streq(cmd, "sh")) {
        term_script_run(arg);
    } else if (k_streq(cmd, "elf") || k_streq(cmd, "exec")) {
        uint8_t edir = NWFS_DIR_HOME;
        char ename[NWFS_NAME_LEN + 1];
        char emsg[96];
        int pr, er;
        if (!arg[0]) {
            term_put("Usage: elf <file.elf>", TC_AMBER);
        } else if ((pr = term_parse_nwfs_path(arg, &edir, ename, (int)sizeof(ename))) <= 0) {
            term_put("elf: bad path", TC_RED);
        } else {
            er = elf32_run_in(edir, ename, emsg, (int)sizeof(emsg));
            term_put(emsg, er == 1 ? TC_GREEN : (er == 0 ? TC_RED : TC_AMBER));
        }
    } else if (k_streq(cmd, "time")) {
        int hh, mm, ss, d, mo, y, w;
        char out[TERM_MAX_COLS + 1];
        rtc_read(&hh, &mm, &ss, &d, &mo, &y, &w);
        out[0] = 0; k_append(out, "Current time: ");
        k_append_ch(out, (char)('0' + hh / 10)); k_append_ch(out, (char)('0' + hh % 10)); k_append_ch(out, ':');
        k_append_ch(out, (char)('0' + mm / 10)); k_append_ch(out, (char)('0' + mm % 10)); k_append_ch(out, ':');
        k_append_ch(out, (char)('0' + ss / 10)); k_append_ch(out, (char)('0' + ss % 10));
        term_put(out, TC_CYAN);
    } else if (k_streq(cmd, "date")) {
        int hh, mm, ss, d, mo, y, w;
        char out[TERM_MAX_COLS + 1];
        rtc_read(&hh, &mm, &ss, &d, &mo, &y, &w);
        out[0] = 0;
        k_append(out, WDAY_NAMES[(w >= 1 && w <= 7) ? w - 1 : 0]);
        k_append(out, ", ");
        if (mo >= 1 && mo <= 12) k_append(out, MONTH_NAMES[mo - 1]);
        k_append_ch(out, ' '); k_append_int(out, d); k_append_ch(out, ' '); k_append_int(out, y);
        term_put(out, TC_CYAN);
    } else if (k_streq(cmd, "uptime")) {
        char out[TERM_MAX_COLS + 1];
        out[0] = 0; k_append(out, "Up "); fmt_uptime(out + 3);
        term_put(out, TC_GREEN);
    } else if (k_streq(cmd, "mem")) {
        char out[TERM_MAX_COLS + 1];
        uint32_t total=0, used=0, freeb=0;
        kmem_stats(&total, &used, &freeb);
        term_put("Memory (kmalloc heap)", TC_AMBER);
        out[0]=0; k_append(out,"  Heap start : 0x00400000  end: 0x20000000 (512 MB RAM)");
        term_put(out, TC_TEXT);
        out[0]=0; k_append(out,"  Total      : "); k_append_uint(out, total/1024/1024); k_append(out," MB ("); k_append_uint(out,total); k_append(out," bytes)");
        term_put(out, TC_TEXT);
        out[0]=0; k_append(out,"  Used       : "); k_append_uint(out, used/1024/1024); k_append(out," MB ("); k_append_uint(out,used); k_append(out," bytes)");
        term_put(out, TC_TEXT);
        out[0]=0; k_append(out,"  Free       : "); k_append_uint(out, freeb/1024/1024); k_append(out," MB ("); k_append_uint(out,freeb); k_append(out," bytes)");
        term_put(out, TC_GREEN);
        out[0]=0; k_append(out,"  Kernel img : "); k_append_uint(out, kernel_size_bytes()); k_append(out," bytes");
        term_put(out, TC_DIM);
        term_put("  Free pages: ", TC_DIM); k_append_uint(out, (uint32_t)(freeb / 4096)); k_append(out, " pages");
        term_put(out, TC_DIM);
    } else if (k_streq(cmd, "dir") || k_streq(cmd, "ls")) {
        nwfs_entry_t files[16];
        int n = nwfs_list(files, 16);
        char out[TERM_MAX_COLS + 1];
        uint32_t total = 0;
        int i2;
        static const uint8_t dirs[3] = { NWFS_DIR_SYS, NWFS_DIR_HOME, NWFS_DIR_CACHE };
        term_put(" Volume in drive A: is NWDISKETTE", TC_DIM);
        term_put(" Directory of A:\\ (NWFS)", TC_DIM);
        term_put("", TC_TEXT);
        for (i2 = 0; i2 < 3; i2++) {
            out[0]=0; k_append(out, "  <DIR>  /"); k_append(out, nwfs_dir_name(dirs[i2]));
            k_append(out, "   (quota "); k_append_uint(out, (uint32_t)nwfs_dir_quota(dirs[i2])); k_append(out, ")");
            term_put(out, TC_CYAN);
        }
        if (n <= 0) term_put("  (no files)", TC_DIM);
        for (i2 = 0; i2 < n; i2++) {
            int pad;
            const char *kind = (files[i2].type==NWFS_T_BIN)?"BIN":(files[i2].type==NWFS_T_IMG?"IMG":(files[i2].type==NWFS_T_SYS?"SYS":"TXT"));
            out[0] = 0; k_append(out, "  /"); k_append(out, nwfs_dir_name(files[i2].dir)); k_append_ch(out, '/'); k_append(out, files[i2].name);
            pad = 20 - k_strlen(out);
            while (pad-- > 0) k_append_ch(out, ' ');
            { char nb[12]; nb[0]=0; k_utoa((uint32_t)files[i2].size, nb); int p2 = 6 - k_strlen(nb); while (p2-- > 0) k_append_ch(out, ' '); k_append(out, nb); }
            k_append(out, "  "); k_append(out, kind);
            term_put(out, TC_TEXT);
            total += files[i2].size;
        }
        out[0] = 0; k_append(out, "        "); k_append_uint(out, (uint32_t)(n<0?0:n)); k_append(out, " file(s) ");
        k_append_uint(out, total); k_append(out, " bytes");
        term_put(out, TC_DIM);
        {
            nwfs_info_t info;
            if (nwfs_info(&info)) {
                out[0]=0; k_append(out, "        "); k_append_uint(out, info.bytes_free); k_append(out, " bytes free ("); k_append_uint(out, info.free_slots); k_append(out, " slots)");
                term_put(out, TC_DIM);
            }
        }
    } else if (k_streq(cmd, "cat")) {
        if (!arg[0]) { term_put("Usage: cat <file>", TC_AMBER); }
        else {
            uint8_t dir = NWFS_DIR_HOME;
            char name[NWFS_NAME_LEN + 1];
            static uint8_t fbuf[NWFS_MAX_SIZE + 1];
            uint16_t sz = 0;
            int r;
            if (term_parse_nwfs_path(arg, &dir, name, NWFS_NAME_LEN + 1) < 0 || !name[0]) {
                term_put("cat: bad path (use /sys, /home or /cache)", TC_RED);
            } else {
                r = nwfs_load_in(dir, name, fbuf, NWFS_MAX_SIZE, &sz);
                if (r == -1) term_put("cat: file not found", TC_RED);
                else if (r == 0) term_put("cat: read error", TC_RED);
                else {
                    uint16_t p = 0;
                    fbuf[sz] = 0;
                    while (p < sz) {
                        char linebuf[TERM_MAX_COLS + 1];
                        int li = 0;
                        while (p < sz && fbuf[p] != '\n' && li < TERM_MAX_COLS) {
                            char c = (char)fbuf[p++];
                            if (c == '\r') continue;
                            if ((uint8_t)c < 32 || (uint8_t)c > 126) c = '.';
                            linebuf[li++] = c;
                        }
                        if (p < sz && fbuf[p] == '\n') p++;
                        linebuf[li] = 0;
                        term_put(linebuf, TC_TEXT);
                        if (term_line_count >= TERM_SCROLL - 1) break; /* avoid flooding */
                    }
                    if (sz == 0) term_put("(empty file)", TC_DIM);
                }
            }
        }
    } else if (k_streq(cmd, "rm")) {
        if (!arg[0]) { term_put("Usage: rm <file>", TC_AMBER); }
        else {
            uint8_t dir = NWFS_DIR_HOME;
            char name[NWFS_NAME_LEN + 1];
            if (term_parse_nwfs_path(arg, &dir, name, NWFS_NAME_LEN + 1) < 0 || !name[0]) {
                term_put("rm: bad path (use /sys, /home or /cache)", TC_RED);
            } else {
                int r = nwfs_delete_in(dir, name);
                if (r == 1) term_put("File deleted.", TC_GREEN);
                else if (r == -1) term_put("rm: file not found", TC_RED);
                else term_put("rm: delete error", TC_RED);
            }
        }
    } else if (k_streq(cmd, "df")) {
        nwfs_info_t info;
        char out[TERM_MAX_COLS + 1];
        if (!nwfs_info(&info)) { term_put("df: cannot read NWFS", TC_RED); }
        else {
            term_put("NWFS disk usage (A: floppy)", TC_AMBER);
            out[0]=0; k_append(out,"  Slots: "); k_append_uint(out, info.used_slots); k_append(out,"/"); k_append_uint(out, info.total_slots);
            k_append(out," used, "); k_append_uint(out, info.free_slots); k_append(out," free"); term_put(out, TC_TEXT);
            out[0]=0; k_append(out,"  Data:  "); k_append_uint(out, info.bytes_used); k_append(out," bytes used, ");
            k_append_uint(out, info.bytes_free); k_append(out," bytes free"); term_put(out, TC_TEXT);
            out[0]=0; k_append(out,"  Slot size: "); k_append_uint(out, NWFS_MAX_SIZE); k_append(out," bytes ("); k_append_uint(out, NWFS_SLOT_SECTORS); k_append(out," sectors)"); term_put(out, TC_TEXT);
            term_put("  Area: LBA 600 (dir) + 601..728 (data)", TC_DIM);
        }
    } else if (k_streq(cmd, "fsck")) {
        char report[96];
        int bad = nwfs_fsck(report, (int)sizeof(report));
        term_put(report[0]?report:"fsck: no report", bad==0?TC_GREEN:(bad<0?TC_RED:TC_AMBER));
        if (bad == 0) term_put("NWFS is clean.", TC_GREEN);
    } else if (k_streq(cmd, "clone_test")) {
        char report[160];
        int r;
        const block_dev_t *src = block_get(BLK_FDD0);
        const block_dev_t *dst = block_get(BLK_HDD0);
        term_put("NWFS clone dry-run (no write):", TC_AMBER);
        if (src) { char o[80]; o[0]=0; k_append(o,"  SRC: "); k_append(o, src->name); k_append(o, src->present?" present":" missing"); k_append(o," sectors="); k_append_uint(o, src->sector_count); term_put(o, TC_DIM); }
        if (dst) { char o[80]; o[0]=0; k_append(o,"  DST: "); k_append(o, dst->name); k_append(o, dst->present?" present":" missing"); if (dst->present) { k_append(o," sectors="); k_append_uint(o, dst->sector_count); } term_put(o, TC_DIM); }
        r = nwfs_clone(BLK_FDD0, BLK_HDD0, 1, report, (int)sizeof(report));
        term_put(report[0]?report:"clone_test: no report", (r>=0)?TC_GREEN:TC_RED);
        term_put("Note: dry-run compares source/destination sectors (no writes).", TC_DIM);
    } else if (k_streq(cmd, "hddinfo")) {
        const block_dev_t *hd = block_get(BLK_HDD0);
        char out[TERM_MAX_COLS + 1];
        term_put("ATA HDD status (BLK_HDD0 / primary master):", TC_AMBER);
        if (!hd) {
            term_put("  BLK_HDD0: not registered", TC_RED);
        } else {
            uint32_t mb = hd->sector_count / 2048u; /* 1 MB = 2048 x 512-byte sectors */
            out[0] = 0; k_append(out, "  Device  : ");
            k_append(out, hd->name ? hd->name : "HDD0");
            k_append(out, " (BLK_HDD0)");
            term_put(out, TC_TEXT);

            out[0] = 0; k_append(out, "  Status  : ");
            k_append(out, hd->present ? "present" : "not present");
            k_append(out, hd->present ? " / ready" : " / offline");
            term_put(out, hd->present ? TC_GREEN : TC_RED);

            out[0] = 0; k_append(out, "  Sectors : ");
            k_append_uint(out, hd->sector_count);
            k_append(out, " x 512 bytes");
            term_put(out, TC_TEXT);

            out[0] = 0; k_append(out, "  Size    : ");
            k_append_uint(out, mb);
            k_append(out, " MB");
            term_put(out, hd->present ? TC_GREEN : TC_DIM);
        }
    } else if (k_streq(cmd, "hdd_test")) {
        const block_dev_t *hd = block_get(BLK_HDD0);
        static uint8_t sec[BLK_SECTOR_SIZE];
        static const char sig[] = "NWOS-HDD0-TEST-LBA10";
        char out[TERM_MAX_COLS + 1];
        int i, ok = 1;
        term_put("HDD test (BLK_HDD0 / primary master):", TC_AMBER);
        if (!block_is_ready(BLK_HDD0) || !hd) {
            term_put("  HDD0 is not ready", TC_RED);
        } else {
            out[0] = 0;
            k_append(out, "  Disk    : ");
            k_append_uint(out, hd->sector_count);
            k_append(out, " sectors (");
            k_append_uint(out, hd->sector_count / 2048u);
            k_append(out, " MB)");
            term_put(out, TC_TEXT);
            if (hd->sector_count <= 10u) {
                term_put("  Disk too small for LBA 10 test", TC_RED);
            } else {
                int siglen = (int)(sizeof(sig) - 1);
                for (i = 0; i < BLK_SECTOR_SIZE; i++)
                    sec[i] = (i < siglen) ? (uint8_t)sig[i] : (uint8_t)(i & 0xFF);
                if (!block_write(BLK_HDD0, 10u, sec, 1)) {
                    term_put("  Write LBA 10: FAILED", TC_RED);
                } else {
                    term_put("  Write LBA 10: OK", TC_GREEN);
                    for (i = 0; i < BLK_SECTOR_SIZE; i++) sec[i] = 0;
                    if (!block_read(BLK_HDD0, 10u, sec, 1)) {
                        term_put("  Read  LBA 10: FAILED", TC_RED);
                    } else {
                        for (i = 0; i < BLK_SECTOR_SIZE; i++) {
                            uint8_t want = (i < siglen) ? (uint8_t)sig[i] : (uint8_t)(i & 0xFF);
                            if (sec[i] != want) { ok = 0; break; }
                        }
                        if (ok) {
                            out[0] = 0;
                            k_append(out, "  Read  LBA 10: OK, signature \"");
                            k_append(out, sig);
                            k_append(out, "\" verified");
                            term_put(out, TC_GREEN);
                            term_put("HDD test PASSED.", TC_GREEN);
                        } else {
                            term_put("  Read  LBA 10: signature mismatch", TC_RED);
                            term_put("HDD test FAILED.", TC_RED);
                        }
                    }
                }
            }
        }
    } else if (k_streq(cmd, "open")) {
        int app = -1;
        if (k_streq(arg, "terminal") || k_streq(arg, "term")) app = APP_TERMINAL;
        else if (k_streq(arg, "notepad") || k_streq(arg, "note")) app = APP_NOTEPAD;
        else if (k_streq(arg, "calc") || k_streq(arg, "calculator")) app = APP_CALC;
        else if (k_streq(arg, "monitor") || k_streq(arg, "mon")) app = APP_MONITOR;
        else if (k_streq(arg, "welcome")) app = APP_WELCOME;
        else if (k_streq(arg, "files") || k_streq(arg, "floppy")) app = APP_FILES;
        else if (k_streq(arg, "nwfs") || k_streq(arg, "explorer") || k_streq(arg, "nwfs-explorer")) app = APP_NWFS;
        else if (k_streq(arg, "mines") || k_streq(arg, "minesweeper")) app = APP_MINES;
        else if (k_streq(arg, "display")) app = APP_DISPLAY;
        else if (k_streq(arg, "devices") || k_streq(arg, "devmgr") || k_streq(arg, "drivers")) app = APP_DEVICES;
        else if (k_streq(arg, "clock") || k_streq(arg, "calendar") || k_streq(arg, "time")) app = APP_CLOCK;
        else if (k_streq(arg, "paint")) app = APP_PAINT;
        else if (k_streq(arg, "help")) app = APP_HELP;
        else if (k_streq(arg, "settings") || k_streq(arg, "config")) app = APP_SETTINGS;
        else if (k_streq(arg, "hex") || k_streq(arg, "hexview")) app = APP_HEXVIEW;
        if (app < 0) term_put("Usage: open <...|clock|paint|help|hexview|settings|nwfs>", TC_AMBER);
        else { open_app(app); term_put("Starting application...", TC_GREEN); }
    } else if (k_streq(cmd, "res")) {
        if (arg[0] == 0) {
            char out[TERM_MAX_COLS + 1];
            out[0] = 0; k_append(out, "Resolution: ");
            k_append_uint(out, (uint32_t)g_fb_w); k_append_ch(out, 'x'); k_append_uint(out, (uint32_t)g_fb_h);
            k_append(out, ", UI scale x"); k_append_uint(out, (uint32_t)g_scale);
            k_append(out, ", logical "); k_append_uint(out, (uint32_t)g_sw); k_append_ch(out, 'x'); k_append_uint(out, (uint32_t)g_sh);
            term_put(out, TC_CYAN);
            term_put("Usage: res <WxH>, e.g. res 1920x1080 (needs DISPI video)", TC_DIM);
        } else {
            int w, h;
            if (!parse_resolution(arg, &w, &h)) term_put("res: invalid resolution (use WxH, e.g. 1600x900)", TC_RED);
            else if (video_set_mode(w, h)) {
                char out[TERM_MAX_COLS + 1];
                out[0] = 0; k_append(out, "Display mode set to ");
                k_append_uint(out, (uint32_t)g_fb_w); k_append_ch(out, 'x'); k_append_uint(out, (uint32_t)g_fb_h);
                k_append(out, ", UI scale x"); k_append_uint(out, (uint32_t)g_scale);
                term_put(out, TC_GREEN);
                g_mode_changed = 1;
            } else {
                term_put("res: mode not supported by display adapter / VRAM", TC_RED);
            }
        }
    } else if (k_streq(cmd, "theme")) {
        wm_set_theme((g_theme + 1) % 3);
        term_put(g_theme==0?"Theme: Classic":(g_theme==1?"Theme: Dark Night":"Theme: Retro Diskette"), TC_CYAN);
    } else if (k_streq(cmd, "load")) {
        term_put("System load average not yet implemented (would require scheduler)", TC_AMBER);
    } else if (k_streq(cmd, "beep")) {
        uint32_t freq = 880, ms = 150;
        if (arg[0]) {
            const char *p = arg;
            int f = parse_uint_str(&p);
            if (f > 0) {
                freq = (uint32_t)f;
                while (*p == ' ') p++;
                if (*p) {
                    int m = parse_uint_str(&p);
                    if (m > 0) ms = (uint32_t)m;
                }
            }
        }
        speaker_beep(freq, ms);
        { char out[TERM_MAX_COLS + 1]; out[0]=0; k_append(out,"Beep "); k_append_uint(out,freq); k_append(out," Hz / "); k_append_uint(out,ms); k_append(out," ms"); term_put(out, TC_GREEN); }
    } else if (k_streq(cmd, "devices") || k_streq(cmd, "devmgr")) {
        char out[TERM_MAX_COLS + 1];
        int i;
        term_put("Detected devices / drivers", TC_AMBER);
        out[0]=0; k_append(out, "  Video   : "); k_append_uint(out,(uint32_t)g_fb_w); k_append_ch(out,'x'); k_append_uint(out,(uint32_t)g_fb_h);
        k_append(out, " BPP "); k_append_uint(out,(uint32_t)(g_fb_bpp_bytes*8)); k_append(out, "  driver: bochs-dispi/vesa");
        term_put(out, TC_TEXT);
        out[0]=0; k_append(out, "  Input   : PS/2 keyboard+mouse");
        if (g_usb_kbd_active) k_append(out, " + USB HID keyboard");
        if (g_usb_mouse_active) k_append(out, " + USB HID mouse");
        term_put(out, TC_TEXT);
        out[0]=0; k_append(out, "  PCI bus : "); k_append_uint(out,(uint32_t)g_pci_count); k_append(out, " device(s)");
        term_put(out, TC_TEXT);
        for (i = 0; i < g_pci_count; i++) {
            pci_dev_t *d = &g_pci[i];
            out[0]=0; k_append(out, "   - "); k_append(out, d->label);
            k_append(out, " ["); /* vendor:device */
            { char hx[5]; const char *hex="0123456789ABCDEF"; hx[0]=hex[(d->vendor>>12)&0xF]; hx[1]=hex[(d->vendor>>8)&0xF]; hx[2]=hex[(d->vendor>>4)&0xF]; hx[3]=hex[d->vendor&0xF]; hx[4]=0; k_append(out,hx); }
            k_append_ch(out,':');
            { char hx[5]; const char *hex="0123456789ABCDEF"; hx[0]=hex[(d->device>>12)&0xF]; hx[1]=hex[(d->device>>8)&0xF]; hx[2]=hex[(d->device>>4)&0xF]; hx[3]=hex[d->device&0xF]; hx[4]=0; k_append(out,hx); }
            k_append(out, "] driver=");
            k_append(out, d->driver ? d->driver : "none");
            term_put(out, TC_TEXT);
        }
        out[0]=0; k_append(out, "  USB     : UHCI "); k_append(out, g_usb_uhci_ok ? "ready" : "not found");
        k_append(out, ", "); k_append_uint(out,(uint32_t)g_usb_count); k_append(out, " device(s)");
        term_put(out, TC_TEXT);
        for (i = 0; i < g_usb_count; i++) {
            usb_dev_t *u = &g_usb[i];
            out[0]=0; k_append(out, "   - "); k_append(out, u->label); k_append(out, "  driver ");
            k_append(out, " [");
            { char hx[5]; const char *hex="0123456789ABCDEF"; hx[0]=hex[(u->vendor>>12)&0xF]; hx[1]=hex[(u->vendor>>8)&0xF]; hx[2]=hex[(u->vendor>>4)&0xF]; hx[3]=hex[u->vendor&0xF]; hx[4]=0; k_append(out,hx); }
            k_append_ch(out,':');
            { char hx[5]; const char *hex="0123456789ABCDEF"; hx[0]=hex[(u->product>>12)&0xF]; hx[1]=hex[(u->product>>8)&0xF]; hx[2]=hex[(u->product>>4)&0xF]; hx[3]=hex[u->product&0xF]; hx[4]=0; k_append(out,hx); }
            k_append(out, "] addr="); k_append_uint(out,u->addr);
            k_append(out, " driver="); k_append(out, u->driver ? u->driver : "none");
            term_put(out, TC_DIM);
        }
        out[0]=0; k_append(out, "  NIC     : "); k_append(out, g_nic_ok ? g_nic_name : "none");
        if (g_nic_ok) { char mac[24]; net_format_mac(g_nic_mac, mac); k_append(out, " MAC "); k_append(out, mac); }
        term_put(out, TC_TEXT);
        term_put("Note: Realtek Wi-Fi (RTL8822BU/C821) needs firmware+802.11 stack; not full driver yet.", TC_DIM);
    } else if (k_streq(cmd, "lspci")) {
        char out[TERM_MAX_COLS + 1];
        int i;
        if (g_pci_count == 0) { term_put("No PCI devices found.", TC_AMBER); }
        for (i = 0; i < g_pci_count; i++) {
            pci_dev_t *d = &g_pci[i];
            out[0]=0;
            /* bus:slot.func */
            { char b[4], s2[4], f[4]; k_utoa(d->bus,b); k_utoa(d->slot,s2); k_utoa(d->func,f);
              k_append(out,"  "); k_append(out,b); k_append_ch(out,':'); k_append(out,s2); k_append_ch(out,'.'); k_append(out,f); }
            k_append(out, " "); k_append(out, d->label);
            k_append(out, "  [");
            { char hx[5]; const char *hex="0123456789ABCDEF"; hx[0]=hex[(d->vendor>>12)&0xF]; hx[1]=hex[(d->vendor>>8)&0xF]; hx[2]=hex[(d->vendor>>4)&0xF]; hx[3]=hex[d->vendor&0xF]; hx[4]=0; k_append(out,hx); }
            k_append_ch(out,':');
            { char hx[5]; const char *hex="0123456789ABCDEF"; hx[0]=hex[(d->device>>12)&0xF]; hx[1]=hex[(d->device>>8)&0xF]; hx[2]=hex[(d->device>>4)&0xF]; hx[3]=hex[d->device&0xF]; hx[4]=0; k_append(out,hx); }
            k_append(out, "]  irq="); k_append_uint(out,d->irq_line);
            k_append(out, "  driver="); k_append(out, d->driver ? d->driver : "none");
            term_put(out, TC_TEXT);
        }
    } else if (k_streq(cmd, "lsusb")) {
        char out[TERM_MAX_COLS + 1];
        int i;
        out[0]=0; k_append(out, "UHCI: "); k_append(out, g_usb_uhci_ok ? "present" : "not present"); term_put(out, TC_AMBER);
        if (g_usb_count == 0) term_put("  (no USB devices enumerated)", TC_DIM);
        for (i = 0; i < g_usb_count; i++) {
            usb_dev_t *u = &g_usb[i];
            out[0]=0; k_append(out, usb_kind_string(u->kind));; k_append_uint(out, u->kind); k_append(out, "  addr "); k_append_uint(out,u->addr); k_append(out, ": ");
            { char hx[5]; const char *hex="0123456789ABCDEF"; hx[0]=hex[(u->vendor>>12)&0xF]; hx[1]=hex[(u->vendor>>8)&0xF]; hx[2]=hex[(u->vendor>>4)&0xF]; hx[3]=hex[u->vendor&0xF]; hx[4]=0; k_append(out,hx); }
            k_append_ch(out,':');
            { char hx[5]; const char *hex="0123456789ABCDEF"; hx[0]=hex[(u->product>>12)&0xF]; hx[1]=hex[(u->product>>8)&0xF]; hx[2]=hex[(u->product>>4)&0xF]; hx[3]=hex[u->product&0xF]; hx[4]=0; k_append(out,hx); }
            k_append(out, "  "); k_append(out, u->label); k_append(out, "  driver ");
            k_append(out, "  ["); k_append(out, u->driver ? u->driver : "none"); k_append(out, "]");
            term_put(out, TC_TEXT);
        }
    } else if (k_streq(cmd, "net")) {
        char out[TERM_MAX_COLS + 1];
        if (k_streq(arg, "") || k_streq(arg, "status")) {
            uint32_t ip,mask,gw,dns; char ips[20], mac[24];
            net_get_ip(&ip,&mask,&gw,&dns);
            out[0]=0; k_append(out, "NIC: "); k_append(out, g_nic_ok ? g_nic_name : "none"); term_put(out, TC_AMBER);
            if (g_nic_ok) { net_format_mac(g_nic_mac, mac); out[0]=0; k_append(out,"  MAC: "); k_append(out,mac); term_put(out, TC_TEXT); }
            net_format_ip(ip,ips); out[0]=0; k_append(out,"  IP:      "); k_append(out,ips); term_put(out, TC_TEXT);
            net_format_ip(mask,ips); out[0]=0; k_append(out,"  Mask:    "); k_append(out,ips); term_put(out, TC_TEXT);
            net_format_ip(gw,ips); out[0]=0; k_append(out,"  Gateway: "); k_append(out,ips); k_append(out," (QEMU usernet)"); term_put(out, TC_TEXT);
            net_format_ip(dns,ips); out[0]=0; k_append(out,"  DNS:     "); k_append(out,ips); k_append(out," (QEMU usernet)"); term_put(out, TC_TEXT);
            out[0]=0; k_append(out,"  RX: "); k_append_uint(out,g_net_rx_frames); k_append(out," frames, ");
            k_append_uint(out,g_net_rx_bytes); k_append(out," bytes, err "); k_append_uint(out,g_net_rx_errors); term_put(out, TC_DIM);
            out[0]=0; k_append(out,"  TX: "); k_append_uint(out,g_net_tx_frames); k_append(out," frames, ");
            k_append_uint(out,g_net_tx_bytes); k_append(out," bytes"); term_put(out, TC_DIM);
            term_put("Usage: net | net ping <ip|host> | net dns <name>", TC_DIM);
        } else if (k_strbeg(arg, "ping ")) {
            const char *a = arg + 5; uint32_t ip; char ips[20]; int ok, rtt=0, ttl=0;
            while (*a==' ') a++;
            if (!net_parse_ip(a, &ip)) {
                term_put("Resolving...", TC_DIM);
                if (!net_dns(a, &ip, 3000)) { term_put("net: DNS resolve failed", TC_RED); goto net_done; }
            }
            net_format_ip(ip, ips);
            out[0]=0; k_append(out,"PING "); k_append(out,ips); k_append(out,": ..."); term_put(out, TC_TEXT);
            ok = net_ping(ip, (uint16_t)(g_ticks & 0xFFFF), 2000, &rtt, &ttl);
            if (ok) { out[0]=0; k_append(out,"Reply from "); k_append(out,ips); k_append(out,": time="); k_append_uint(out,(uint32_t)rtt); k_append(out," ms"); term_put(out, TC_GREEN); }
            else term_put("Request timed out / no ARP reply.", TC_RED);
        } else if (k_strbeg(arg, "dns ")) {
            const char *a = arg + 4; uint32_t ip; char ips[20];
            if (net_dns(a, &ip, 3000)) { net_format_ip(ip, ips); out[0]=0; k_append(out,a); k_append(out," -> "); k_append(out,ips); term_put(out, TC_GREEN); }
            else term_put("DNS: no answer / timeout", TC_RED);
        } else {
            term_put("Usage: net | net ping <ip|host> | net dns <name>", TC_AMBER);
        }
        net_done: ;
    } else if (k_streq(cmd, "ping")) {
        char out[TERM_MAX_COLS + 1];
        uint32_t ip; char ips[20]; int ok, rtt=0, ttl=0;
        if (!arg[0]) { term_put("Usage: ping <ip|host>", TC_AMBER); }
        else {
            if (!net_parse_ip(arg, &ip)) {
                term_put("Resolving...", TC_DIM);
                if (!net_dns(arg, &ip, 3000)) { term_put("ping: DNS resolve failed", TC_RED); goto ping_done; }
            }
            net_format_ip(ip, ips);
            out[0]=0; k_append(out,"PING "); k_append(out,ips); term_put(out, TC_TEXT);
            ok = net_ping(ip, (uint16_t)(g_ticks & 0xFFFF), 2000, &rtt, &ttl);
            if (ok) { out[0]=0; k_append(out,"Reply from "); k_append(out,ips); k_append(out,": time="); k_append_uint(out,(uint32_t)rtt); k_append(out," ms"); term_put(out, TC_GREEN); }
            else term_put("Request timed out / no ARP reply.", TC_RED);
        }
        ping_done: ;
    } else if (k_streq(cmd, "dns") || k_streq(cmd, "resolve")) {
        char out[TERM_MAX_COLS + 1]; uint32_t ip; char ips[20];
        if (!arg[0]) term_put("Usage: dns <hostname>", TC_AMBER);
        else if (net_dns(arg, &ip, 3000)) { net_format_ip(ip, ips); out[0]=0; k_append(out,arg); k_append(out," -> "); k_append(out,ips); term_put(out, TC_GREEN); }
        else term_put("DNS: no answer / timeout", TC_RED);
    } else if (k_streq(cmd, "ps")) {
        char out[TERM_MAX_COLS + 1];
        int i;
        term_put("PID  STATE    TICKS      NAME", TC_AMBER);
        for (i = 0; i < task_count(); i++) {
            const task_t *t = task_get(i);
            if (!t || t->state == TASK_UNUSED) continue;
            out[0] = 0;
            k_append_uint(out, (uint32_t)(t->id >= 0 ? t->id : 0));
            while (k_strlen(out) < 5) k_append(out, " ");
            k_append(out, task_state_name(t->state));
            while (k_strlen(out) < 14) k_append(out, " ");
            k_append_uint(out, t->ticks);
            while (k_strlen(out) < 25) k_append(out, " ");
            k_append(out, t->name[0] ? t->name : "?");
            term_put(out, (t->state == TASK_RUNNING) ? TC_GREEN : (t->state == TASK_DEAD ? TC_RED : TC_TEXT));
        }
    } else if (k_streq(cmd, "kill")) {
        int pid = 0;
        int i = 0;
        int ok = 0;
        if (!arg[0]) {
            term_put("Usage: kill <pid>", TC_AMBER);
        } else {
            while (arg[i] >= '0' && arg[i] <= '9') { pid = pid * 10 + (arg[i] - '0'); ok = 1; i++; }
            if (!ok) {
                term_put("kill: bad pid", TC_RED);
            } else if (task_kill(pid) == 0) {
                char out[48]; out[0]=0; k_append(out, "Killed PID "); k_append_uint(out, (uint32_t)pid); term_put(out, TC_GREEN);
            } else {
                char out[48]; out[0]=0; k_append(out, "kill: no such PID "); k_append_uint(out, (uint32_t)pid); term_put(out, TC_RED);
            }
        }
    } else if (k_streq(cmd, "about")) {
        term_put("NWdisketteOS v1.0 - a tiny 32-bit OS that boots from one 1.44 MB floppy.", TC_TEXT);
        term_put("No libc, no VM: just a kernel, a VESA framebuffer and nwsh.", TC_TEXT);
    } else if (k_streq(cmd, "div0")) {
        volatile uint32_t z = 0; volatile uint32_t x = 1; x = x / z; (void)x;
    } else if (k_streq(cmd, "panic")) {
        __asm__ __volatile__("ud2");
    } else if (k_streq(cmd, "bsod")) {
        if (k_streq(arg, "exception") || k_streq(arg, "cpu")) {
            __asm__ __volatile__("int3");
            for (;;) __asm__ __volatile__("cli; hlt");
        } else if (k_streq(arg, "panic")) {
            kernel_panic("Test kernel panic from nwsh", 0xDEAD0001u);
        } else if (k_streq(arg, "memory") || k_streq(arg, "mem")) {
            bsod_show(BSOD_KIND_MEMORY, "MEMORY ERROR",
                      "Test memory error from nwsh", 0x4D454D02u, 0);
        } else if (k_streq(arg, "storage") || k_streq(arg, "disk")) {
            bsod_show(BSOD_KIND_STORAGE, "STORAGE ERROR",
                      "Test storage error from nwsh", 0x53544F02u, 0);
        } else if (k_streq(arg, "boot")) {
            bsod_show(BSOD_KIND_BOOT, "BOOT ERROR",
                      "Test boot error from nwsh", 0x424F4F02u, 0);
        } else if (k_streq(arg, "network") || k_streq(arg, "net")) {
            bsod_show(BSOD_KIND_NETWORK, "NETWORK ERROR",
                      "Test network error from nwsh", 0x4E455402u, 0);
        } else if (k_streq(arg, "gui")) {
            bsod_show(BSOD_KIND_GUI, "GUI ERROR",
                      "Test GUI error from nwsh", 0x47554902u, 0);
        } else if (k_streq(arg, "unknown")) {
            bsod_show(BSOD_KIND_UNKNOWN, "SYSTEM STOP",
                      "Test unknown fatal error", 0x53544F50u, 0);
        } else {
            term_put("Usage: bsod <exception|panic|memory|storage|boot|network|gui|unknown>", TC_AMBER);
        }
    } else if (k_streq(cmd, "reboot")) {
        ps2_system_reset();
    } else if (k_streq(cmd, "shutdown") || k_streq(cmd, "poweroff")) {
        term_put("Powering off...", TC_CYAN);
        system_poweroff();
    } else {
        char out[TERM_MAX_COLS + 1];
        out[0] = 0; k_append(out, "nwsh: "); k_append(out, cmd);
        k_append(out, ": command not found (try 'help')");
        term_put(out, TC_RED);
    }

    if (!from_script) {
        term_input_len = 0;
        term_pos = 0;
        term_input[0] = 0;
        term_hist_idx = -1;
    }
}

void term_exec(void) { term_exec_str(term_input, 0); }

void term_strip_leading_slash(char *s) {
    if (s[0] == '/') memmove(s, s + 1, k_strlen(s));
}

/* GUI click dispatch lives in gui/wm.c (handle_mouse_click). */
