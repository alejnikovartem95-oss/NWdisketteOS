#include "apps.h"
#include "nw_shell.h"
#include "nw_input.h"
#include "nw_ui.h"

/* Dedicated NWFS Explorer: browse /sys /home /cache /root, inspect files,
 * open text files in Notepad, create/rename/copy/move/delete entries and
 * run NWFS fsck without mixing in legacy floppy demo files. */

#define NWFS_GUI_DIRS 4
#define NWFS_INPUT_MAX 24
#define NWFS_ROW_H 22
#define NWFS_SLOT_Y_OFF 82
#define NWFS_SLOT_H 26
#define NWFS_HEADER_Y_OFF (NWFS_SLOT_Y_OFF + NWFS_SLOT_H + 4)
#define NWFS_LIST_Y_OFF (NWFS_HEADER_Y_OFF + 20)
#define NWFS_STATUS_H 70
#define NWFS_TOOL_COUNT 8

enum {
    NWFS_INPUT_NONE = 0,
    NWFS_INPUT_NEW,
    NWFS_INPUT_RENAME,
    NWFS_INPUT_COPY,
    NWFS_INPUT_MOVE
};

enum {
    NWFS_MODE_NORMAL = 0,
    NWFS_MODE_INPUT = 1,
    NWFS_MODE_CONFIRM_DELETE = 2
};

static const uint8_t NWFS_DIR_IDS[NWFS_GUI_DIRS] = {
    NWFS_DIR_SYS, NWFS_DIR_HOME, NWFS_DIR_CACHE, NWFS_DIR_ROOT
};
static const char *const NWFS_TOOL_LABELS[NWFS_TOOL_COUNT] = {
    "New", "Open", "Rename", "Copy", "Move", "Delete", "Check", "Refresh"
};

static uint8_t nwfs_cur_dir = NWFS_DIR_HOME;
static nwfs_entry_t nwfs_files[NWFS_MAX_FILES];
static nwfs_entry_t nwfs_slots[NWFS_MAX_FILES];
static int nwfs_count = 0;
static int nwfs_sel = -1;
static int nwfs_scroll = 0;
static int nwfs_rows_visible = 10;
static int nwfs_dir_counts[NWFS_GUI_DIRS];
static uint32_t nwfs_used_slots = 0;
static uint32_t nwfs_bytes_used = 0;
static int nwfs_mode = NWFS_MODE_NORMAL;
static int nwfs_input_action = NWFS_INPUT_NONE;
static char nwfs_input[NWFS_INPUT_MAX + 1];
static int nwfs_input_len = 0;
static char g_nwfs_msg[96] = "NWFS Explorer ready.";

static int nwfs_dir_index(uint8_t dir) {
    int i;
    for (i = 0; i < NWFS_GUI_DIRS; i++) if (NWFS_DIR_IDS[i] == dir) return i;
    return 0;
}

static int nwfs_name_eq_gui(const char *a, const char *b) {
    int i;
    for (i = 0; i < NWFS_NAME_LEN; i++) {
        char ca = a[i], cb = b[i];
        if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 32);
        if (cb >= 'a' && cb <= 'z') cb = (char)(cb - 32);
        if (ca != cb) return 0;
        if (ca == 0) return 1;
    }
    return 1;
}

static const char *nwfs_type_name(uint8_t type) {
    if (type == NWFS_T_BIN) return "BIN";
    if (type == NWFS_T_IMG) return "IMG";
    if (type == NWFS_T_SYS) return "SYS";
    return "TXT";
}

static uint32_t nwfs_type_color(uint8_t type) {
    if (type == NWFS_T_BIN) return 0xFBBF24;
    if (type == NWFS_T_IMG) return 0xFB7185;
    if (type == NWFS_T_SYS) return 0x93C5FD;
    return 0x5CE68A;
}

static int nwfs_sel_valid(void) {
    return nwfs_sel >= 0 && nwfs_sel < nwfs_count;
}

static void nwfs_set_msg(const char *s) {
    if (s) k_strcpy(g_nwfs_msg, s);
}

static void nwfs_set_msg_name(const char *prefix, const char *name, const char *suffix) {
    char out[96];
    out[0] = 0;
    k_append(out, prefix);
    k_append(out, name);
    k_append(out, suffix);
    k_strcpy(g_nwfs_msg, out);
}

static void nwfs_fmt_date(const nwfs_entry_t *e, char *out) {
    out[0] = 0;
    k_append_uint(out, (uint32_t)e->year);
    k_append_ch(out, '-');
    if (e->month < 10) k_append_ch(out, '0');
    k_append_uint(out, (uint32_t)e->month);
    k_append_ch(out, '-');
    if (e->day < 10) k_append_ch(out, '0');
    k_append_uint(out, (uint32_t)e->day);
}

static void nwfs_refresh_list(void) {
    nwfs_entry_t slots[NWFS_MAX_FILES];
    char keep_name[NWFS_NAME_LEN];
    int have_keep = 0;
    int old_sel = nwfs_sel;
    int n = 0, i;
    uint32_t bytes = 0;

    if (nwfs_sel_valid()) {
        for (i = 0; i < NWFS_NAME_LEN; i++) keep_name[i] = nwfs_files[nwfs_sel].name[i];
        have_keep = 1;
    }
    for (i = 0; i < NWFS_GUI_DIRS; i++) nwfs_dir_counts[i] = 0;
    (void)nwfs_slot_table(slots, NWFS_MAX_FILES);
    nwfs_count = 0;
    for (i = 0; i < NWFS_MAX_FILES; i++) {
        nwfs_slots[i] = slots[i];
        if (!slots[i].used) continue;
        {
            uint8_t dir = slots[i].dir;
            int di = nwfs_dir_index(dir);
            if (di >= 0 && di < NWFS_GUI_DIRS && NWFS_DIR_IDS[di] == dir) nwfs_dir_counts[di]++;
            bytes += slots[i].size;
            if (dir == nwfs_cur_dir) nwfs_files[nwfs_count++] = slots[i];
        }
        n++;
    }
    nwfs_used_slots = (uint32_t)n;
    nwfs_bytes_used = bytes;
    nwfs_sel = -1;
    if (have_keep) {
        for (i = 0; i < nwfs_count; i++) {
            if (nwfs_name_eq_gui(nwfs_files[i].name, keep_name)) { nwfs_sel = i; break; }
        }
    }
    if (nwfs_sel < 0 && nwfs_count > 0) {
        if (old_sel >= 0 && old_sel < nwfs_count) nwfs_sel = old_sel;
        else nwfs_sel = 0;
    }
    if (nwfs_scroll < 0) nwfs_scroll = 0;
    if (nwfs_scroll >= nwfs_count) nwfs_scroll = nwfs_count > 0 ? nwfs_count - 1 : 0;
}

static void nwfs_select_name(const char *name) {
    int i;
    for (i = 0; i < nwfs_count; i++) {
        if (nwfs_name_eq_gui(nwfs_files[i].name, name)) { nwfs_sel = i; return; }
    }
}

void nwfs_explorer_open(void) {
    nwfs_cur_dir = NWFS_DIR_HOME;
    nwfs_sel = -1;
    nwfs_scroll = 0;
    nwfs_mode = NWFS_MODE_NORMAL;
    nwfs_input_action = NWFS_INPUT_NONE;
    nwfs_input_len = 0;
    nwfs_input[0] = 0;
    k_strcpy(g_nwfs_msg, "NWFS Explorer ready.");
    nwfs_refresh_list();
}

void nwfs_explorer_refresh(void) {
    if (nwfs_mode != NWFS_MODE_NORMAL) return;
    nwfs_refresh_list();
}

static void nwfs_end_input(const char *msg);

int nwfs_explorer_esc(void) {
    if (nwfs_mode == NWFS_MODE_INPUT) {
        nwfs_end_input("Cancelled.");
        return 1;
    }
    if (nwfs_mode == NWFS_MODE_CONFIRM_DELETE) {
        nwfs_mode = NWFS_MODE_NORMAL;
        nwfs_set_msg("Delete cancelled.");
        return 1;
    }
    return 0;
}

static void nwfs_switch_dir(int idx) {
    char out[64];
    if (idx < 0 || idx >= NWFS_GUI_DIRS) return;
    nwfs_cur_dir = NWFS_DIR_IDS[idx];
    nwfs_sel = -1;
    nwfs_scroll = 0;
    nwfs_refresh_list();
    out[0] = 0;
    k_append(out, "Opened /");
    k_append(out, nwfs_dir_name(nwfs_cur_dir));
    k_append(out, ".");
    k_strcpy(g_nwfs_msg, out);
}

static void nwfs_open_selected(void) {
    static uint8_t buf[NWFS_MAX_SIZE + 1];
    const nwfs_entry_t *e;
    uint16_t sz = 0;
    int r;
    char out[96];

    if (!nwfs_sel_valid()) { nwfs_set_msg("Select a file first."); return; }
    e = &nwfs_files[nwfs_sel];
    if (e->type == NWFS_T_BIN || e->type == NWFS_T_IMG) {
        out[0] = 0;
        k_append(out, e->name);
        k_append(out, " is a ");
        k_append(out, nwfs_type_name(e->type));
        k_append(out, " file - cannot edit as text.");
        k_strcpy(g_nwfs_msg, out);
        return;
    }
    r = nwfs_load_in(e->dir, e->name, buf, NWFS_MAX_SIZE, &sz);
    if (r != 1) { nwfs_set_msg("Load error."); return; }
    buf[sz] = 0;
    open_app(APP_NOTEPAD);
    note_set_dir(e->dir);
    note_set_text((const char*)buf);
    k_strcpy(note_name, e->name);
    note_name_len = k_strlen(note_name);
    k_strcpy(g_note_msg, "Loaded from NWFS");
    if (sz > NOTE_MAX - 1) nwfs_set_msg("Opened in Notepad (truncated to fit).");
    else nwfs_set_msg("Opened in Notepad.");
}

static void nwfs_delete_now(void) {
    char name[NWFS_NAME_LEN];
    int r, i;

    if (!nwfs_sel_valid()) {
        nwfs_mode = NWFS_MODE_NORMAL;
        nwfs_set_msg("No file selected.");
        return;
    }
    for (i = 0; i < NWFS_NAME_LEN; i++) name[i] = nwfs_files[nwfs_sel].name[i];
    r = nwfs_delete_in(nwfs_cur_dir, name);
    nwfs_mode = NWFS_MODE_NORMAL;
    if (r == 1) {
        nwfs_refresh_list();
        nwfs_set_msg_name("Deleted ", name, ".");
    } else if (r == -1) nwfs_set_msg("File not found.");
    else nwfs_set_msg("Delete I/O error.");
}

static void nwfs_check_fs(void) {
    char report[96];
    nwfs_fsck(report, (int)sizeof(report));
    k_strcpy(g_nwfs_msg, report);
    nwfs_refresh_list();
}

static void nwfs_end_input(const char *msg) {
    nwfs_mode = NWFS_MODE_NORMAL;
    nwfs_input_action = NWFS_INPUT_NONE;
    nwfs_input_len = 0;
    nwfs_input[0] = 0;
    if (msg) k_strcpy(g_nwfs_msg, msg);
}

static char nwfs_filter_char(int action, char c) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')
        return c;
    if ((action == NWFS_INPUT_COPY || action == NWFS_INPUT_MOVE) && (c == '/' || c == '\\'))
        return '/';
    return 0;
}

static int nwfs_input_max(void) {
    if (nwfs_input_action == NWFS_INPUT_NEW || nwfs_input_action == NWFS_INPUT_RENAME)
        return NWFS_NAME_LEN - 1;
    return NWFS_INPUT_MAX;
}

static int nwfs_parse_dest(const char *s, uint8_t *out_dir, char *out_name, int out_max) {
    char d[8];
    int i = 0, dl = 0, nl = 0;
    if (!s || !s[0]) return 0;
    if (s[i] == '/') i++;
    while (s[i] && s[i] != '/' && dl < 7) d[dl++] = s[i++];
    d[dl] = 0;
    if (k_streq(d, "SYS")) *out_dir = NWFS_DIR_SYS;
    else if (k_streq(d, "HOME")) *out_dir = NWFS_DIR_HOME;
    else if (k_streq(d, "CACHE")) *out_dir = NWFS_DIR_CACHE;
    else if (k_streq(d, "ROOT")) *out_dir = NWFS_DIR_ROOT;
    else return 0;
    if (s[i] == '/') i++;
    while (s[i]) {
        if (s[i] == '/') return 0;
        if (nl >= out_max - 1) return 0;
        out_name[nl++] = s[i++];
    }
    out_name[nl] = 0;
    return 1;
}

static void nwfs_commit_input(void) {
    int act = nwfs_input_action;
    char name[NWFS_NAME_LEN];
    char dst_name[NWFS_NAME_LEN];
    char out[96];
    int i;

    if (nwfs_input_len <= 0) {
        if (act == NWFS_INPUT_COPY || act == NWFS_INPUT_MOVE)
            nwfs_end_input("Destination required.");
        else
            nwfs_end_input("Name required.");
        return;
    }

    if (act == NWFS_INPUT_NEW) {
        nwfs_entry_t tmp;
        int r;
        for (i = 0; i < NWFS_NAME_LEN - 1 && i < nwfs_input_len; i++) name[i] = nwfs_input[i];
        name[i] = 0;
        if (nwfs_stat_in(nwfs_cur_dir, name, &tmp) == 1) {
            nwfs_end_input("File already exists.");
            return;
        }
        r = nwfs_save_in(nwfs_cur_dir, name, "", 0);
        if (r == 1) {
            nwfs_end_input(0);
            nwfs_refresh_list();
            nwfs_select_name(name);
            nwfs_set_msg_name("Created ", name, ".");
        } else if (r == -1) nwfs_end_input("NWFS table full.");
        else if (r == -2) nwfs_end_input("Directory quota full.");
        else nwfs_end_input("Create error.");
        return;
    }

    if (act == NWFS_INPUT_RENAME) {
        const char *old;
        int r;
        if (!nwfs_sel_valid()) { nwfs_end_input("No file selected."); return; }
        old = nwfs_files[nwfs_sel].name;
        for (i = 0; i < NWFS_NAME_LEN - 1 && i < nwfs_input_len; i++) name[i] = nwfs_input[i];
        name[i] = 0;
        if (nwfs_name_eq_gui(old, name)) { nwfs_end_input("Name unchanged."); return; }
        r = nwfs_rename_in(nwfs_cur_dir, old, name);
        if (r == 1) {
            nwfs_end_input(0);
            nwfs_refresh_list();
            nwfs_select_name(name);
            nwfs_set_msg_name("Renamed to ", name, ".");
        } else if (r == -1) nwfs_end_input("File not found.");
        else if (r == -2) nwfs_end_input("Target name already exists.");
        else if (r == -3) nwfs_end_input("Invalid name (max 11 chars).");
        else nwfs_end_input("Rename I/O error.");
        return;
    }

    if (act == NWFS_INPUT_COPY || act == NWFS_INPUT_MOVE) {
        uint8_t dst_dir;
        const char *src;
        int r;
        if (!nwfs_sel_valid()) { nwfs_end_input("No file selected."); return; }
        if (!nwfs_parse_dest(nwfs_input, &dst_dir, dst_name, NWFS_NAME_LEN)) {
            nwfs_end_input("Bad destination. Use sys, home, cache or dir/name.");
            return;
        }
        src = nwfs_files[nwfs_sel].name;
        if (!dst_name[0]) {
            for (i = 0; i < NWFS_NAME_LEN; i++) dst_name[i] = src[i];
        }
        if (dst_dir == nwfs_cur_dir && nwfs_name_eq_gui(src, dst_name)) {
            nwfs_end_input(act == NWFS_INPUT_MOVE ? "Already in this directory."
                                                  : "Source and destination are the same.");
            return;
        }
        if (act == NWFS_INPUT_COPY) {
            r = nwfs_copy_in(nwfs_cur_dir, src, dst_dir, dst_name);
            if (r == 1) {
                nwfs_end_input(0);
                nwfs_refresh_list();
                out[0] = 0;
                k_append(out, "Copied to /");
                k_append(out, nwfs_dir_name(dst_dir));
                k_append_ch(out, '/');
                k_append(out, dst_name);
                k_strcpy(g_nwfs_msg, out);
            } else if (r == -1) nwfs_end_input("Source not found.");
            else if (r == -2) nwfs_end_input("Destination already exists.");
            else if (r == -3) nwfs_end_input("Destination quota full.");
            else if (r == -4) nwfs_end_input("Invalid destination name.");
            else if (r == -5) nwfs_end_input("NWFS table full.");
            else nwfs_end_input("Copy I/O error.");
        } else {
            if (dst_dir == nwfs_cur_dir) r = nwfs_rename_in(nwfs_cur_dir, src, dst_name);
            else r = nwfs_move_in(nwfs_cur_dir, src, dst_dir);
            if (r == 1) {
                nwfs_end_input(0);
                nwfs_refresh_list();
                out[0] = 0;
                k_append(out, "Moved to /");
                k_append(out, nwfs_dir_name(dst_dir));
                k_append_ch(out, '/');
                k_append(out, dst_name);
                k_strcpy(g_nwfs_msg, out);
            } else if (r == -1) nwfs_end_input("Source not found.");
            else if (r == -2) nwfs_end_input("Destination already exists.");
            else if (r == -3) nwfs_end_input("Destination quota full.");
            else if (r == -4) nwfs_end_input("Invalid destination name.");
            else nwfs_end_input("Move I/O error.");
        }
        return;
    }

    nwfs_end_input("Cancelled.");
}

static void nwfs_start_new(void) {
    int di = nwfs_dir_index(nwfs_cur_dir);
    int quota = nwfs_dir_quota(nwfs_cur_dir);
    if (quota <= 0 || nwfs_dir_counts[di] >= quota) {
        nwfs_set_msg("Directory quota full.");
        return;
    }
    nwfs_mode = NWFS_MODE_INPUT;
    nwfs_input_action = NWFS_INPUT_NEW;
    nwfs_input_len = 0;
    nwfs_input[0] = 0;
    nwfs_set_msg("Enter new filename.");
}

static void nwfs_start_rename(void) {
    if (!nwfs_sel_valid()) { nwfs_set_msg("Select a file first."); return; }
    nwfs_mode = NWFS_MODE_INPUT;
    nwfs_input_action = NWFS_INPUT_RENAME;
    k_strcpy(nwfs_input, nwfs_files[nwfs_sel].name);
    nwfs_input_len = k_strlen(nwfs_input);
    nwfs_set_msg("Enter new name.");
}

static void nwfs_start_copy(void) {
    if (!nwfs_sel_valid()) { nwfs_set_msg("Select a file first."); return; }
    nwfs_mode = NWFS_MODE_INPUT;
    nwfs_input_action = NWFS_INPUT_COPY;
    nwfs_input_len = 0;
    nwfs_input[0] = 0;
    nwfs_set_msg("Destination: sys/home/cache or dir/name.");
}

static void nwfs_start_move(void) {
    if (!nwfs_sel_valid()) { nwfs_set_msg("Select a file first."); return; }
    nwfs_mode = NWFS_MODE_INPUT;
    nwfs_input_action = NWFS_INPUT_MOVE;
    nwfs_input_len = 0;
    nwfs_input[0] = 0;
    nwfs_set_msg("Destination: sys/home/cache or dir/name.");
}

static void nwfs_start_delete(void) {
    if (!nwfs_sel_valid()) { nwfs_set_msg("Select a file first."); return; }
    nwfs_mode = NWFS_MODE_CONFIRM_DELETE;
    nwfs_set_msg("Confirm delete.");
}

int handle_nwfs_key(int key, char ch) {
    char c;
    if (key == KEY_NONE) return 0;
    if (nwfs_mode == NWFS_MODE_INPUT) {
        if (key == KEY_ENTER) { nwfs_commit_input(); return 1; }
        if (key == KEY_BACKSPACE) {
            if (nwfs_input_len > 0) { nwfs_input_len--; nwfs_input[nwfs_input_len] = 0; }
            return 1;
        }
        if (key == KEY_CTRL_U) { nwfs_input_len = 0; nwfs_input[0] = 0; return 1; }
        if (key == KEY_CTRL_C) { nwfs_end_input("Cancelled."); return 1; }
        c = key_to_char(key, ch);
        if (c) {
            char fc = nwfs_filter_char(nwfs_input_action, c);
            if (fc && nwfs_input_len < nwfs_input_max()) {
                nwfs_input[nwfs_input_len++] = fc;
                nwfs_input[nwfs_input_len] = 0;
            }
        }
        return 1;
    }
    if (nwfs_mode == NWFS_MODE_CONFIRM_DELETE) {
        c = key_to_char(key, ch);
        if (key == KEY_ENTER || (c && (c == 'y' || c == 'Y'))) { nwfs_delete_now(); return 1; }
        if ((c && (c == 'n' || c == 'N')) || key == KEY_BACKSPACE) {
            nwfs_mode = NWFS_MODE_NORMAL;
            nwfs_set_msg("Delete cancelled.");
            return 1;
        }
        return 1;
    }

    c = key_to_char(key, ch);
    if (key == KEY_DOWN) {
        if (nwfs_count > 0) nwfs_sel = (nwfs_sel < 0) ? 0 : (nwfs_sel + 1) % nwfs_count;
        return 1;
    }
    if (key == KEY_UP) {
        if (nwfs_count > 0) nwfs_sel = (nwfs_sel <= 0) ? nwfs_count - 1 : nwfs_sel - 1;
        return 1;
    }
    if (key == KEY_HOME) { if (nwfs_count > 0) nwfs_sel = 0; return 1; }
    if (key == KEY_END) { if (nwfs_count > 0) nwfs_sel = nwfs_count - 1; return 1; }
    if (key == KEY_PGUP) {
        if (nwfs_count > 0) { nwfs_sel -= nwfs_rows_visible; if (nwfs_sel < 0) nwfs_sel = 0; }
        return 1;
    }
    if (key == KEY_PGDN) {
        if (nwfs_count > 0) {
            nwfs_sel += nwfs_rows_visible;
            if (nwfs_sel >= nwfs_count) nwfs_sel = nwfs_count - 1;
        }
        return 1;
    }
    if (key == KEY_ENTER) { nwfs_open_selected(); return 1; }
    if (key == KEY_DELETE) { nwfs_start_delete(); return 1; }
    if (key == KEY_TAB) {
        nwfs_switch_dir((nwfs_dir_index(nwfs_cur_dir) + 1) % NWFS_GUI_DIRS);
        return 1;
    }
    if (key == KEY_CTRL_L) {
        nwfs_refresh_list();
        nwfs_set_msg("List refreshed.");
        return 1;
    }
    if (c == 'n' || c == 'N') { nwfs_start_new(); return 1; }
    if (c == 'r' || c == 'R') { nwfs_start_rename(); return 1; }
    if (c == 'c' || c == 'C') { nwfs_start_copy(); return 1; }
    if (c == 'm' || c == 'M') { nwfs_start_move(); return 1; }
    if (c == 'd' || c == 'D') { nwfs_start_delete(); return 1; }
    return 0;
}

/* Geometry helpers */
static void nwfs_tab_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2;
    int gap = 4;
    int each = (iw - 20 - (NWFS_GUI_DIRS - 1) * gap) / NWFS_GUI_DIRS;
    if (each < 24) each = 24;
    *bw = each;
    *bh = 24;
    *bx = x0 + 10 + i * (each + gap);
    *by = y0 + 24;
}

static void nwfs_tool_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2;
    int gap = 4;
    int each = (iw - 20 - (NWFS_TOOL_COUNT - 1) * gap) / NWFS_TOOL_COUNT;
    if (each < 24) each = 24;
    *bw = each;
    *bh = 24;
    *bx = x0 + 10 + i * (each + gap);
    *by = y0 + 54;
}

static void nwfs_slot_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H;
    *bw = 22;
    *bh = 18;
    *bx = x0 + 14 + i * 24;
    *by = y0 + NWFS_SLOT_Y_OFF + 4;
}

static int nwfs_entry_is_sys(const nwfs_entry_t *e) {
    return e->dir == NWFS_DIR_SYS || e->dir == NWFS_DIR_ROOT || e->type == NWFS_T_SYS;
}

static int nwfs_list_y(const Window *w) {
    return w->y + TITLE_H + NWFS_LIST_Y_OFF;
}

static int nwfs_list_bottom(const Window *w) {
    int y0 = w->y + TITLE_H;
    int ih = w->h - TITLE_H - 1;
    return y0 + ih - NWFS_STATUS_H;
}

static int nwfs_visible_rows(const Window *w) {
    int v = (nwfs_list_bottom(w) - nwfs_list_y(w)) / NWFS_ROW_H;
    if (v < 0) v = 0;
    return v;
}

static void nwfs_dialog_geom(const Window *w, int *dx, int *dy, int *dw, int *dh) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H;
    int iw = w->w - 2, ih = w->h - TITLE_H - 1;
    int width = iw - 100;
    if (width > 500) width = 500;
    if (width < 220) width = iw - 20;
    if (width < 120) width = iw - 4;
    *dw = width;
    *dh = 112;
    *dx = x0 + (iw - width) / 2;
    *dy = y0 + 112;
    if (*dy + *dh > y0 + ih - 66) *dy = y0 + ih - 66 - *dh;
    if (*dy < y0 + 58) *dy = y0 + 58;
}

static void nwfs_dialog_btn_rect(const Window *w, int which, int *bx, int *by, int *bw, int *bh) {
    int dx, dy, dw, dh;
    nwfs_dialog_geom(w, &dx, &dy, &dw, &dh);
    *bw = 72;
    *bh = 24;
    *by = dy + dh - 34;
    if (which == 1) *bx = dx + dw - 12 - *bw;
    else *bx = dx + dw - 12 - *bw - 8 - *bw;
}

static void nwfs_draw_dialog(const Window *w) {
    int dx, dy, dw, dh;
    int okx, oky, okw, okh, cx, cy, cw, chh;
    char title[80], hint[96];

    if (nwfs_mode == NWFS_MODE_NORMAL) return;
    nwfs_dialog_geom(w, &dx, &dy, &dw, &dh);
    nwfs_dialog_btn_rect(w, 1, &okx, &oky, &okw, &okh);
    nwfs_dialog_btn_rect(w, 0, &cx, &cy, &cw, &chh);

    fill_rect(dx + 3, dy + 3, dw, dh, 0x060C16);
    fill_rect(dx, dy, dw, dh, 0x16233B);
    draw_rect(dx, dy, dw, dh, 0x60A5FA);
    draw_bevel_edge(dx, dy, dw, dh, 0x93C5FD, 0x1E3A8A);

    if (nwfs_mode == NWFS_MODE_INPUT) {
        title[0] = 0;
        hint[0] = 0;
        if (nwfs_input_action == NWFS_INPUT_NEW) {
            k_append(title, "New file in /");
            k_append(title, nwfs_dir_name(nwfs_cur_dir));
            k_append(hint, "Name: A-Z 0-9 . _ - (max 11)");
        } else if (nwfs_input_action == NWFS_INPUT_RENAME) {
            k_append(title, "Rename ");
            if (nwfs_sel_valid()) k_append(title, nwfs_files[nwfs_sel].name);
            k_append(hint, "New name (max 11):");
        } else if (nwfs_input_action == NWFS_INPUT_COPY) {
            k_append(title, "Copy ");
            if (nwfs_sel_valid()) k_append(title, nwfs_files[nwfs_sel].name);
            k_append(hint, "Destination: sys/home/cache or dir/name");
        } else {
            k_append(title, "Move ");
            if (nwfs_sel_valid()) k_append(title, nwfs_files[nwfs_sel].name);
            k_append(hint, "Destination: sys/home/cache or dir/name");
        }
        draw_text_t(dx + 12, dy + 10, title, 0xFFFFFF, 1);
        draw_text_t(dx + 12, dy + 26, hint, 0x93C5FD, 1);
        fill_rect(dx + 12, dy + 44, dw - 24, 22, 0x0A1424);
        draw_rect(dx + 12, dy + 44, dw - 24, 22, 0x60A5FA);
        draw_text_n(dx + 18, dy + 51, nwfs_input, (dw - 36) / 8, 0xFFFFFF, 0, 1, 1);
        if (dx + 18 + nwfs_input_len * 8 < dx + dw - 12)
            fill_rect(dx + 18 + nwfs_input_len * 8, dy + 50, 2, 10, 0xFFFFFF);
        draw_bevel_button(cx, cy, cw, chh, "Cancel", 0);
        draw_bevel_button(okx, oky, okw, okh, "OK", 1);
    } else {
        title[0] = 0;
        k_append(title, "Delete ");
        if (nwfs_sel_valid()) k_append(title, nwfs_files[nwfs_sel].name);
        k_append(title, " ?");
        k_strcpy(hint, "Press Enter to delete, or Cancel to keep the file.");
        draw_text_t(dx + 12, dy + 14, title, 0xFFFFFF, 1);
        draw_text_t(dx + 12, dy + 36, hint, 0x93C5FD, 1);
        draw_bevel_button(cx, cy, cw, chh, "Cancel", 0);
        draw_bevel_button(okx, oky, okw, okh, "Delete", 1);
    }
}

void draw_nwfs_explorer(const Window *w) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2, ih = w->h - TITLE_H - 1;
    int vis = nwfs_visible_rows(w);
    int list_y = nwfs_list_y(w);
    int sy = y0 + ih - NWFS_STATUS_H;
    int col_size = x0 + iw - 250;
    int col_type = x0 + iw - 160;
    int col_date = x0 + iw - 100;
    int i, r;
    char buf[128];

    fill_rect(x0, y0, iw, ih, 0x0F1B2E);
    fill_rect(x0, y0, iw, 50, 0x0A1424);
    fill_rect(x0, y0 + 50, iw, 1, 0x2E4468);

    buf[0] = 0;
    k_append(buf, "NWFS Explorer - /");
    k_append(buf, nwfs_dir_name(nwfs_cur_dir));
    draw_text_t(x0 + 12, y0 + 8, buf, 0x93C5FD, 1);

    buf[0] = 0;
    k_append(buf, "Slots ");
    k_append_uint(buf, nwfs_used_slots);
    k_append_ch(buf, '/');
    k_append_uint(buf, NWFS_MAX_FILES);
    k_append(buf, "  Used ");
    k_append_uint(buf, nwfs_bytes_used);
    k_append(buf, " B  Free ");
    k_append_uint(buf, (uint32_t)(NWFS_MAX_FILES - nwfs_used_slots) * NWFS_MAX_SIZE);
    k_append(buf, " B");
    {
        int title_len = 20 + k_strlen(nwfs_dir_name(nwfs_cur_dir));
        int sx = x0 + iw - 12 - k_strlen(buf) * 8;
        if (sx > x0 + 12 + title_len * 8 + 8) draw_text_t(sx, y0 + 8, buf, 0x7C8BA6, 1);
    }

    for (i = 0; i < NWFS_GUI_DIRS; i++) {
        int bx, by, bw, bh;
        char lbl[24];
        nwfs_tab_rect(w, i, &bx, &by, &bw, &bh);
        lbl[0] = 0;
        k_append_ch(lbl, '/');
        k_append(lbl, nwfs_dir_name(NWFS_DIR_IDS[i]));
        k_append_ch(lbl, ' ');
        k_append_uint(lbl, (uint32_t)nwfs_dir_counts[i]);
        k_append_ch(lbl, '/');
        k_append_uint(lbl, (uint32_t)nwfs_dir_quota(NWFS_DIR_IDS[i]));
        draw_bevel_button(bx, by, bw, bh, lbl, NWFS_DIR_IDS[i] == nwfs_cur_dir);
    }

    for (i = 0; i < NWFS_TOOL_COUNT; i++) {
        int bx, by, bw, bh;
        nwfs_tool_rect(w, i, &bx, &by, &bw, &bh);
        draw_bevel_button(bx, by, bw, bh, NWFS_TOOL_LABELS[i], 0);
    }

    /* Disk slot map: [x] system, [p] user/program, [0] free. */
    fill_rect(x0 + 10, y0 + NWFS_SLOT_Y_OFF, iw - 20, NWFS_SLOT_H, 0x0B1628);
    draw_rect(x0 + 10, y0 + NWFS_SLOT_Y_OFF, iw - 20, NWFS_SLOT_H, 0x2E4468);
    for (i = 0; i < NWFS_MAX_FILES; i++) {
        int bx, by, bw, bh;
        uint32_t bc, tc;
        char slot_ch[2];
        nwfs_slot_rect(w, i, &bx, &by, &bw, &bh);
        if (i < NWFS_MAX_FILES && nwfs_slots[i].used) {
            int sys = nwfs_entry_is_sys(&nwfs_slots[i]);
            bc = sys ? 0x1E3A5F : 0x1E4A35;
            tc = sys ? 0x93C5FD : 0x5CE68A;
            slot_ch[0] = sys ? 'x' : 'p';
        } else {
            bc = 0x131F32;
            tc = 0x7C8BA6;
            slot_ch[0] = '0';
        }
        slot_ch[1] = 0;
        fill_rect(bx, by, bw, bh, bc);
        draw_rect(bx, by, bw, bh, tc);
        draw_text_t(bx + 7, by + 5, slot_ch, tc, 1);
    }
    draw_text_t(x0 + 404, y0 + NWFS_SLOT_Y_OFF + 9, "x sys", 0x93C5FD, 1);
    draw_text_t(x0 + 452, y0 + NWFS_SLOT_Y_OFF + 9, "p user", 0x5CE68A, 1);
    draw_text_t(x0 + 508, y0 + NWFS_SLOT_Y_OFF + 9, "0 free", 0x7C8BA6, 1);
    buf[0] = 0;
    k_append(buf, "slots ");
    k_append_uint(buf, nwfs_used_slots);
    k_append_ch(buf, '/');
    k_append_uint(buf, NWFS_MAX_FILES);
    draw_text_t(x0 + 564, y0 + NWFS_SLOT_Y_OFF + 9, buf, 0xC7D2E5, 1);

    fill_rect(x0 + 10, y0 + NWFS_HEADER_Y_OFF, iw - 20, 18, 0x16233B);
    draw_text_t(x0 + 38, y0 + NWFS_HEADER_Y_OFF + 5, "Name", 0x7C8BA6, 1);
    draw_text_t(col_size, y0 + NWFS_HEADER_Y_OFF + 5, "Size", 0x7C8BA6, 1);
    draw_text_t(col_type, y0 + NWFS_HEADER_Y_OFF + 5, "Type", 0x7C8BA6, 1);
    draw_text_t(col_date, y0 + NWFS_HEADER_Y_OFF + 5, "Date", 0x7C8BA6, 1);

    if (vis < 1) vis = 1;
    nwfs_rows_visible = vis;
    if (nwfs_sel >= 0) {
        if (nwfs_sel < nwfs_scroll) nwfs_scroll = nwfs_sel;
        if (nwfs_sel >= nwfs_scroll + vis) nwfs_scroll = nwfs_sel - vis + 1;
    }
    if (nwfs_scroll > nwfs_count - vis) {
        nwfs_scroll = nwfs_count - vis;
        if (nwfs_scroll < 0) nwfs_scroll = 0;
    }

    for (r = 0; r < vis; r++) {
        int idx = nwfs_scroll + r;
        int ry = list_y + r * NWFS_ROW_H;
        const nwfs_entry_t *e;
        int sel;
        uint32_t tc;
        char sbuf[16], dbuf[16];
        int name_max;
        if (idx >= nwfs_count) break;
        e = &nwfs_files[idx];
        sel = (idx == nwfs_sel);
        tc = nwfs_type_color(e->type);
        fill_rect(x0 + 10, ry, iw - 20, 20, sel ? 0x1E4C8A : ((idx & 1) ? 0x101C30 : 0x0F1B2E));
        if (sel) draw_rect(x0 + 10, ry, iw - 20, 20, 0x60A5FA);
        fill_rect(x0 + 18, ry + 3, 14, 14, sel ? 0x12233D : 0x0A1424);
        draw_rect(x0 + 18, ry + 3, 14, 14, tc);
        fill_rect(x0 + 21, ry + 6, 8, 1, tc);
        fill_rect(x0 + 21, ry + 9, 8, 1, tc);
        fill_rect(x0 + 21, ry + 12, 5, 1, tc);
        name_max = (col_size - (x0 + 38) - 8) / 8;
        if (name_max < 1) name_max = 1;
        if (name_max > 55) name_max = 55;
        draw_text_n(x0 + 38, ry + 7, e->name, name_max, sel ? 0xFFFFFF : 0xD7E0EE, 0, 1, 1);
        sbuf[0] = 0;
        k_append_uint(sbuf, (uint32_t)e->size);
        draw_text_t(col_size + 72 - k_strlen(sbuf) * 8, ry + 7, sbuf, sel ? 0xFFFFFF : 0xC7D2E5, 1);
        draw_text_t(col_type, ry + 7, nwfs_type_name(e->type), tc, 1);
        nwfs_fmt_date(e, dbuf);
        draw_text_t(col_date, ry + 7, dbuf, sel ? 0xFFFFFF : 0x9FB3D1, 1);
    }
    if (nwfs_count == 0) {
        const char *empty = "(empty directory)";
        draw_text_t(x0 + (iw - k_strlen(empty) * 8) / 2, list_y + 30, empty, 0x7C8BA6, 1);
    }

    fill_rect(x0 + 10, sy, iw - 20, 1, 0x2E4468);
    if (nwfs_sel_valid()) {
        const nwfs_entry_t *e = &nwfs_files[nwfs_sel];
        char dbuf[16];
        buf[0] = 0;
        k_append(buf, "Selected: ");
        k_append(buf, e->name);
        k_append(buf, "   Type: ");
        k_append(buf, nwfs_type_name(e->type));
        k_append(buf, "   Size: ");
        k_append_uint(buf, (uint32_t)e->size);
        k_append(buf, " B   Date: ");
        nwfs_fmt_date(e, dbuf);
        k_append(buf, dbuf);
        draw_text_n(x0 + 12, sy + 8, buf, (iw - 24) / 8, 0x93C5FD, 0, 1, 1);
    } else {
        draw_text_t(x0 + 12, sy + 8, "No file selected.", 0x8FA6C7, 1);
    }
    draw_text_n(x0 + 12, sy + 24, g_nwfs_msg, (iw - 24) / 8, 0xF6C177, 0, 1, 1);
    draw_text_n(x0 + 12, sy + 40,
                "Enter Open | N New | R Rename | C Copy | M Move | Del Delete | Tab Dir | ^L Refresh",
                (iw - 24) / 8, 0x7C8BA6, 0, 1, 1);

    nwfs_draw_dialog(w);
}

void handle_nwfs_click(Window *w, int mx, int my, int dbl) {
    int x0 = w->x + 1, iw = w->w - 2;
    int i;

    if (nwfs_mode != NWFS_MODE_NORMAL) {
        int okx, oky, okw, okh, cx, cy, cw, chh;
        nwfs_dialog_btn_rect(w, 1, &okx, &oky, &okw, &okh);
        nwfs_dialog_btn_rect(w, 0, &cx, &cy, &cw, &chh);
        if (point_in_rect(mx, my, okx, oky, okw, okh)) {
            if (nwfs_mode == NWFS_MODE_INPUT) nwfs_commit_input();
            else nwfs_delete_now();
        } else if (point_in_rect(mx, my, cx, cy, cw, chh)) {
            if (nwfs_mode == NWFS_MODE_INPUT) nwfs_end_input("Cancelled.");
            else {
                nwfs_mode = NWFS_MODE_NORMAL;
                nwfs_set_msg("Delete cancelled.");
            }
        }
        return;
    }

    for (i = 0; i < NWFS_GUI_DIRS; i++) {
        int bx, by, bw, bh;
        nwfs_tab_rect(w, i, &bx, &by, &bw, &bh);
        if (point_in_rect(mx, my, bx, by, bw, bh)) {
            nwfs_switch_dir(i);
            return;
        }
    }
    for (i = 0; i < NWFS_TOOL_COUNT; i++) {
        int bx, by, bw, bh;
        nwfs_tool_rect(w, i, &bx, &by, &bw, &bh);
        if (point_in_rect(mx, my, bx, by, bw, bh)) {
            switch (i) {
                case 0: nwfs_start_new(); break;
                case 1: nwfs_open_selected(); break;
                case 2: nwfs_start_rename(); break;
                case 3: nwfs_start_copy(); break;
                case 4: nwfs_start_move(); break;
                case 5: nwfs_start_delete(); break;
                case 6: nwfs_check_fs(); break;
                case 7: nwfs_refresh_list(); nwfs_set_msg("List refreshed."); break;
            }
            return;
        }
    }

    for (i = 0; i < NWFS_MAX_FILES; i++) {
        int bx, by, bw, bh;
        nwfs_slot_rect(w, i, &bx, &by, &bw, &bh);
        if (point_in_rect(mx, my, bx, by, bw, bh)) {
            char out[96];
            if (i < NWFS_MAX_FILES && nwfs_slots[i].used) {
                nwfs_entry_t e = nwfs_slots[i];
                if (e.dir != nwfs_cur_dir) {
                    nwfs_cur_dir = e.dir;
                    nwfs_sel = -1;
                    nwfs_scroll = 0;
                    nwfs_refresh_list();
                }
                nwfs_select_name(e.name);
                out[0] = 0;
                k_append(out, "Slot ");
                k_append_uint(out, (uint32_t)i);
                k_append(out, ": ");
                k_append(out, e.name);
                k_append(out, " (");
                k_append_uint(out, (uint32_t)e.size);
                k_append(out, " B)");
                k_strcpy(g_nwfs_msg, out);
            } else {
                out[0] = 0;
                k_append(out, "Slot ");
                k_append_uint(out, (uint32_t)i);
                k_append(out, " is free.");
                k_strcpy(g_nwfs_msg, out);
            }
            return;
        }
    }

    {
        int vis = nwfs_visible_rows(w);
        int list_y = nwfs_list_y(w);
        int r;
        if (vis < 1) return;
        for (r = 0; r < vis; r++) {
            int idx = nwfs_scroll + r;
            int ry = list_y + r * NWFS_ROW_H;
            if (idx >= nwfs_count) break;
            if (point_in_rect(mx, my, x0 + 10, ry, iw - 20, 20)) {
                nwfs_sel = idx;
                if (dbl) nwfs_open_selected();
                return;
            }
        }
    }
}
