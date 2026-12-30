#include "apps.h"
#include "nw_irq.h"
#include "nw_ui.h"
#include "nw_shell.h"
#include "nwfs.h"

#define FILE_COUNT 6
#define FILE_DIR_COUNT 3
typedef struct { const char *name; int size; const char *kind; const char *content; } DiskFile;
static const DiskFile DISK_FILES[FILE_COUNT] = {
    { "AUTOEXEC.BAT", 128, "BAT", "@ECHO OFF\nPROMPT $P$G\nSET NWOS=1.9\nLOAD HIGH NWMOUSE.SYS\nNWOS SHELL A:\\\n" },
    { "CONFIG.SYS", 96, "SYS", "FILES=30\nBUFFERS=20\nDEVICE=A:\\NWMOUSE.SYS\nSHELL=A:\\COMMAND.COM\n" },
    { "README.TXT", 256, "TXT", "NWdisketteOS v1.0\nTiny 32-bit OS on 1.44MB floppy.\nTry: help, ls, net, ping, beep, div0.\n" },
    { "NWOS.BIN", 26112, "BIN", 0 },
    { "NWOS.OVL", 8192, "OVL", 0 },
    { "COMMAND.COM", 4096, "COM", 0 }
};
static const char *const FILE_DIRS[FILE_DIR_COUNT] = { "sys", "home", "cache" };
static const uint8_t FILE_DIR_IDS[FILE_DIR_COUNT] = { NWFS_DIR_SYS, NWFS_DIR_HOME, NWFS_DIR_CACHE };
int files_sel = -1;

char g_files_msg[96] = "Enter opens. Del deletes NWFS file.";
static nwfs_entry_t g_files_nwfs[NWFS_MAX_FILES];
static int g_files_nwfs_count = 0;

void files_refresh_saved(void){
    g_files_nwfs_count = nwfs_list(g_files_nwfs, NWFS_MAX_FILES);
}

static int files_total_count(void){ return FILE_DIR_COUNT + FILE_COUNT + g_files_nwfs_count; }

static void files_open_selected(void) {
    if (files_sel < 0) { k_strcpy(g_files_msg, "Select a file first."); return; }
    if (files_sel < FILE_DIR_COUNT) {
        char out[72]; out[0]=0;
        k_append(out, "Folder /"); k_append(out, FILE_DIRS[files_sel]);
        k_append(out, "  quota="); k_append_uint(out, (uint32_t)nwfs_dir_quota(FILE_DIR_IDS[files_sel]));
        k_append(out, "  used="); k_append_uint(out, (uint32_t)nwfs_dir_count(FILE_DIR_IDS[files_sel]));
        k_strcpy(g_files_msg, out);
        return;
    }
    if (files_sel < FILE_DIR_COUNT + FILE_COUNT) {
        int fi = files_sel - FILE_DIR_COUNT;
        if (!DISK_FILES[fi].content) {
            char out[72]; out[0] = 0;
            k_append(out, DISK_FILES[fi].name); k_append(out, " is a binary file - cannot open.");
            k_strcpy(g_files_msg, out);
            return;
        }
        {
            char out[72]; out[0] = 0;
            k_append(out, "Reading "); k_append(out, DISK_FILES[fi].name); k_append(out, " from A:...");
            k_strcpy(g_files_msg, out);
        }
        floppy_io_delay((uint32_t)DISK_FILES[fi].size, 0);
        k_strcpy(g_files_msg, "Opened in Notepad.");
        open_app(APP_NOTEPAD);
        note_set_text(DISK_FILES[fi].content);
        k_strcpy(note_name, "NOTE.TXT"); note_name_len = 8;
        return;
    }
    {
        int si = files_sel - FILE_DIR_COUNT - FILE_COUNT;
        if (si >= 0 && si < g_files_nwfs_count) {
            static uint8_t buf[NOTE_MAX];
            uint16_t sz = 0;
            int r = nwfs_load_in(g_files_nwfs[si].dir, g_files_nwfs[si].name, buf, NOTE_MAX-1, &sz);
            if (r == 1) {
                buf[sz] = 0;
                open_app(APP_NOTEPAD);
                note_set_text((const char*)buf);
                k_strcpy(note_name, g_files_nwfs[si].name);
                note_name_len = k_strlen(note_name);
                k_strcpy(g_note_msg, "Loaded note");
                k_strcpy(g_files_msg, "Loaded NWFS file.");
            } else {
                k_strcpy(g_files_msg, "Load error.");
            }
        }
    }
}

static void files_delete_selected(void){
    int si;
    if (files_sel < FILE_DIR_COUNT + FILE_COUNT) { k_strcpy(g_files_msg, "Only NWFS files can be deleted."); return; }
    si = files_sel - FILE_DIR_COUNT - FILE_COUNT;
    if (si < 0 || si >= g_files_nwfs_count) { k_strcpy(g_files_msg, "Select a NWFS file."); return; }
    if (nwfs_delete_in(g_files_nwfs[si].dir, g_files_nwfs[si].name) == 1) {
        k_strcpy(g_files_msg, "Deleted NWFS file.");
        files_refresh_saved();
        if (files_sel >= files_total_count()) files_sel = files_total_count() - 1;
    } else {
        k_strcpy(g_files_msg, "Delete error.");
    }
}

void draw_files(const Window *w) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2, ih = w->h - TITLE_H - 1;
    int r, rowy;
    char buf[48];
    fill_rect(x0, y0, iw, ih, 0x0F1B2E);
    fill_rect(x0 + 8, y0 + 8, iw - 16, 24, 0x0A1424);
    draw_rect(x0 + 8, y0 + 8, iw - 16, 24, 0x2E4468);
    draw_text_t(x0 + 16, y0 + 16, "A:\\", 0x5CE68A, 1);
    buf[0]=0; k_append(buf,"1.44MB NWFS  objects: "); k_append_uint(buf,(uint32_t)files_total_count());
    draw_text_t(x0 + 44, y0 + 16, buf, 0x9FB3D1, 1);
    fill_rect(x0 + 8, y0 + 38, iw - 16, 16, 0x16233B);
    draw_text_t(x0 + 30, y0 + 42, "Name", 0x7C8BA6, 1);
    draw_text_t(x0 + iw - 170, y0 + 42, "Size", 0x7C8BA6, 1);
    draw_text_t(x0 + iw - 100, y0 + 42, "Type", 0x7C8BA6, 1);
    draw_text_t(x0 + iw - 52, y0 + 42, "Dir", 0x7C8BA6, 1);
    rowy = y0 + 58;
    for (r = 0; r < FILE_DIR_COUNT; r++) {
        int ry = rowy + r * 22;
        int sel = (r == files_sel);
        char namebuf[24];
        if (ry + 22 > y0 + ih - 24) break;
        fill_rect(x0 + 8, ry, iw - 16, 20, sel ? 0x1E4C8A : (r & 1 ? 0x101C30 : 0x0F1B2E));
        if (sel) draw_rect(x0 + 8, ry, iw - 16, 20, 0x60A5FA);
        namebuf[0]=0; k_append(namebuf, "["); k_append(namebuf, FILE_DIRS[r]); k_append(namebuf, "]");
        draw_text_t(x0 + 14, ry + 6, namebuf, sel ? 0xFFFFFF : 0xFBBF24, 1);
        draw_text_t(x0 + iw - 100, ry + 6, "DIR", 0x5CE68A, 1);
        draw_text_t(x0 + iw - 52, ry + 6, "/", 0x9FB3D1, 1);
    }
    for (r = 0; r < FILE_COUNT; r++) {
        int idx = FILE_DIR_COUNT + r;
        int ry = rowy + idx * 22;
        int sel = (idx == files_sel);
        if (ry + 22 > y0 + ih - 24) break;
        fill_rect(x0 + 8, ry, iw - 16, 20, sel ? 0x1E4C8A : (idx & 1 ? 0x101C30 : 0x0F1B2E));
        if (sel) draw_rect(x0 + 8, ry, iw - 16, 20, 0x60A5FA);
        draw_text_t(x0 + 14, ry + 6, DISK_FILES[r].name, sel ? 0xFFFFFF : 0xD7E0EE, 1);
        k_utoa((uint32_t)DISK_FILES[r].size, buf);
        draw_text_t(x0 + iw - 170 + (54 - k_strlen(buf) * 8), ry + 6, buf, sel ? 0xFFFFFF : 0xC7D2E5, 1);
        draw_text_t(x0 + iw - 100, ry + 6, DISK_FILES[r].kind, 0x5CE68A, 1);
        draw_text_t(x0 + iw - 52, ry + 6, "sys", 0x9FB3D1, 1);
    }
    for (r = 0; r < g_files_nwfs_count; r++) {
        int idx = FILE_DIR_COUNT + FILE_COUNT + r;
        int ry = rowy + idx * 22;
        int sel = (idx == files_sel);
        const char *kind = (g_files_nwfs[r].type==NWFS_T_BIN)?"BIN":(g_files_nwfs[r].type==NWFS_T_IMG?"IMG":(g_files_nwfs[r].type==NWFS_T_SYS?"SYS":"TXT"));
        if (ry + 22 > y0 + ih - 24) break;
        fill_rect(x0 + 8, ry, iw - 16, 20, sel ? 0x1E4C8A : (idx & 1 ? 0x101C30 : 0x0F1B2E));
        if (sel) draw_rect(x0 + 8, ry, iw - 16, 20, 0x60A5FA);
        draw_text_t(x0 + 14, ry + 6, g_files_nwfs[r].name, sel ? 0xFFFFFF : 0xD7E0EE, 1);
        k_utoa((uint32_t)g_files_nwfs[r].size, buf);
        draw_text_t(x0 + iw - 170 + (54 - k_strlen(buf) * 8), ry + 6, buf, sel ? 0xFFFFFF : 0xC7D2E5, 1);
        draw_text_t(x0 + iw - 100, ry + 6, kind, 0xFBBF24, 1);
        draw_text_t(x0 + iw - 52, ry + 6, nwfs_dir_name(g_files_nwfs[r].dir), 0x9FB3D1, 1);
    }
    draw_text_t(x0 + 12, y0 + ih - 18, g_files_msg, 0x8FA6C7, 1);
}

void handle_files_click(Window *w, int mx, int my, int dbl) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2, ih = w->h - TITLE_H - 1;
    int r, total;
    if (mx < x0 + 8 || mx > x0 + iw - 8) return;
    total = files_total_count();
    for (r = 0; r < total; r++) {
        int ry = y0 + 58 + r * 22;
        if (ry + 22 > y0 + ih - 24) break; /* keep hit-testing in sync with draw_files */
        if (point_in_rect(mx, my, x0 + 8, ry, iw - 16, 20)) {
            if (files_sel == r && dbl) files_open_selected();
            else if (dbl) { files_sel = r; files_open_selected(); }
            else { files_sel = r; }
            return;
        }
    }
}

int handle_files_key(int key, char ch) {
    char c = key_to_char(key, ch);
    int total = files_total_count();
    if (total <= 0) return 0;
    if (key == KEY_DOWN) { files_sel = (files_sel + 1) % total; return 1; }
    if (key == KEY_UP) { files_sel = (files_sel <= 0) ? total - 1 : files_sel - 1; return 1; }
    if (key == KEY_ENTER) { files_open_selected(); return 1; }
    if (key == KEY_DELETE || c == 'd' || c == 'D') { files_delete_selected(); return 1; }
    /* Support Russian file names: Cyrillic chars in range 0xC0-0xFF */
    if (c >= 0xC0 && c <= 0xFF && note_name_len < NOTE_NAME_MAX - 1) {
        /* Store as-is, shell/rendring will handle CP866 mapping */
        if (note_name_len < NOTE_NAME_MAX - 1) {
            note_name[note_name_len++] = c;
            note_name[note_name_len] = 0;
        }
        return 1;
    }
    return 0;
}
