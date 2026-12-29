#include "apps.h"
#include "nw_shell.h"
#include "nw_ui.h"

char note_buf[NOTE_MAX];
int note_len = 0;
char note_name[NOTE_NAME_MAX] = "NOTE.TXT";
int note_name_len = 8;
int note_name_focus = 0;
char g_note_msg[48] = "Ready";
static uint8_t note_dir = NWFS_DIR_HOME;
static int note_browse = 0;
static nwfs_entry_t note_browse_files[16];
static int note_browse_count = 0;

/* --- Notepad -------------------------------------------------------------- */
void note_set_text(const char *t) {
    int n = 0;
    if (!t) t = "";
    while (t[n] && n < NOTE_MAX - 1) { note_buf[n] = t[n]; n++; }
    note_buf[n] = 0; note_len = n;
}

static void note_browse_refresh(void) {
    note_browse_count = nwfs_list_dir(note_dir, note_browse_files, 16);
    if (note_browse_count < 0) note_browse_count = 0;
}

void draw_notepad(const Window *w) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2, ih = w->h - TITLE_H - 1;
    int x = x0 + 14, y = y0 + 56;
    int col = 0, row = 0, i;
    int max_cols = (iw - 28) / 8;
    char dirlbl[24];
    fill_rect(x0, y0, iw, ih, 0xF8FAFC);
    fill_rect(x0, y0, iw, 44, 0xE2E8F0);
    draw_text_t(x0 + 10, y0 + 8, "Name:", 0x334155, 1);
    fill_rect(x0 + 54, y0 + 4, 120, 20, note_name_focus ? 0xFFFFFF : 0xF1F5F9);
    draw_rect(x0 + 54, y0 + 4, 120, 20, note_name_focus ? 0x2563EB : 0x94A3B8);
    draw_text_t(x0 + 58, y0 + 10, note_name, 0x0F172A, 1);
    dirlbl[0]=0; k_append(dirlbl, "/"); k_append(dirlbl, nwfs_dir_name(note_dir));
    draw_bevel_button(x0 + 178, y0 + 4, 54, 20, dirlbl, 0);
    draw_bevel_button(x0 + 236, y0 + 4, 46, 20, "Save", 0);
    draw_bevel_button(x0 + 286, y0 + 4, 46, 20, "Load", 0);
    draw_bevel_button(x0 + 336, y0 + 4, 46, 20, "Browse", note_browse);
    draw_bevel_button(x0 + 386, y0 + 4, 40, 20, "New", 0);
    draw_text_t(x0 + 432, y0 + 10, g_note_msg, 0x475569, 1);
    draw_text_t(x0 + 10, y0 + 30, "NWFS dirs: /sys /home /cache  (Save/Load uses selected dir)", 0x64748B, 1);

    if (note_browse) {
        int ly = y0 + 56;
        fill_rect(x0 + 10, ly - 4, iw - 20, 90, 0xF1F5F9);
        draw_rect(x0 + 10, ly - 4, iw - 20, 90, 0x94A3B8);
        draw_text_t(x0 + 16, ly, "Open/Save dialog - files in selected dir:", 0x334155, 1);
        note_browse_refresh();
        if (note_browse_count == 0) draw_text_t(x0 + 16, ly + 16, "(empty)", 0x64748B, 1);
        for (i = 0; i < note_browse_count && i < 5; i++) {
            char line[48]; line[0]=0; k_append(line, note_browse_files[i].name);
            k_append(line, "  ("); k_append_uint(line, note_browse_files[i].size); k_append(line, "b)");
            draw_text_t(x0 + 20, ly + 16 + i * 14, line, 0x0F172A, 1);
        }
        draw_text_t(x0 + 16, ly + 76, "Click a filename to select it.", 0x475569, 1);
        y = ly + 96;
    }

    for (i = 0; i < note_len; i++) {
        char c = note_buf[i];
        if (c == '\n') { row++; col = 0; continue; }
        if (col >= max_cols) { row++; col = 0; }
        if (y + row * 12 > y0 + ih - 18) break;
        if (c == '\t') c = ' ';
        draw_char_ex(x + col * 8, y + row * 12, c, 0x0F172A, 0xF8FAFC, 1, 0);
        col++;
    }
    if (!note_name_focus && y + row * 12 <= y0 + ih - 18) fill_rect(x + col * 8, y + row * 12 + 7, 7, 2, 0x2563EB);
    draw_text_t(x0 + 14, y0 + ih - 14, "Ctrl+S save, Ctrl+L load. Dir button cycles /sys,/home,/cache.", 0x64748B, 1);
}

void handle_notepad_click(Window *w, int mx, int my) {
    int x0=w->x+1,y0=w->y+TITLE_H, iw=w->w-2;
    if(point_in_rect(mx,my,x0+54,y0+4,120,20)){ note_name_focus=1; return; }
    if(point_in_rect(mx,my,x0+178,y0+4,54,20)){
        note_dir = (note_dir == NWFS_DIR_HOME) ? NWFS_DIR_SYS : (note_dir == NWFS_DIR_SYS ? NWFS_DIR_CACHE : NWFS_DIR_HOME);
        k_strcpy(g_note_msg, "Dir changed"); note_name_focus=0; note_browse_refresh(); return;
    }
    if(point_in_rect(mx,my,x0+236,y0+4,46,20)){
        int r;
        note_name_focus=0;
        if(note_name_len<=0){ k_strcpy(g_note_msg,"Set name"); return; }
        r = nwfs_save_in(note_dir, note_name, note_buf, (uint16_t)note_len);
        if(r==1) k_strcpy(g_note_msg,"Saved");
        else if(r==-1) k_strcpy(g_note_msg,"Table full");
        else if(r==-2) k_strcpy(g_note_msg,"Quota full");
        else k_strcpy(g_note_msg,"Save error");
        note_browse_refresh();
        return;
    }
    if(point_in_rect(mx,my,x0+286,y0+4,46,20)){
        uint16_t sz=0; int r;
        note_name_focus=0;
        if(note_name_len<=0){ k_strcpy(g_note_msg,"Set name"); return; }
        r = nwfs_load_in(note_dir, note_name, note_buf, NOTE_MAX-1, &sz);
        if(r==1){ note_len=(int)sz; note_buf[note_len]=0; k_strcpy(g_note_msg,"Loaded"); }
        else if(r==-1) k_strcpy(g_note_msg,"Not found");
        else k_strcpy(g_note_msg,"Load error");
        return;
    }
    if(point_in_rect(mx,my,x0+336,y0+4,46,20)){ note_browse = !note_browse; note_browse_refresh(); note_name_focus=0; return; }
    if(point_in_rect(mx,my,x0+386,y0+4,40,20)){ note_len=0; note_buf[0]=0; note_name_focus=0; k_strcpy(g_note_msg,"New"); return; }

    if (note_browse) {
        int ly = y0 + 56;
        int i;
        note_browse_refresh();
        for (i = 0; i < note_browse_count && i < 5; i++) {
            int iy = ly + 16 + i * 14;
            if (point_in_rect(mx,my,x0+16, iy-1, iw-40, 13)) {
                k_strcpy(note_name, note_browse_files[i].name);
                note_name_len = k_strlen(note_name);
                note_name_focus = 0;
                k_strcpy(g_note_msg, "Selected");
                return;
            }
        }
    }
    note_name_focus=0;
}

int handle_notepad_key(int key, char ch) {
    char c = key_to_char(key, ch);
    if (note_name_focus) {
        if (key == KEY_BACKSPACE) { if (note_name_len > 0) { note_name_len--; note_name[note_name_len] = 0; } return 1; }
        if (key == KEY_ENTER || key == KEY_ESC) { note_name_focus = 0; return 1; }
        if (c && c >= 32 && c <= 126 && note_name_len < NOTE_NAME_MAX - 1) {
            char cc = c;
            if (cc >= 'a' && cc <= 'z') cc = (char)(cc - 32);
            if ((cc >= 'A' && cc <= 'Z') || (cc >= '0' && cc <= '9') || cc == '.' || cc == '_' || cc == '-') {
                note_name[note_name_len++] = cc; note_name[note_name_len] = 0;
            }
            return 1;
        }
        return 0;
    }
    if (key == KEY_BACKSPACE) {
        if (note_len > 0) { note_len--; note_buf[note_len] = 0; }
        return 1;
    }
    if (key == KEY_ENTER) {
        if (note_len < NOTE_MAX - 1) { note_buf[note_len++] = '\n'; note_buf[note_len] = 0; }
        return 1;
    }
    if (note_name_focus) {
        if (key == KEY_BACKSPACE) { if (note_name_len > 0) { note_name_len--; note_name[note_name_len] = 0; } return 1; }
        if (key == KEY_ENTER || key == KEY_ESC) { note_name_focus = 0; return 1; }
        if (c && c >= 32 && c <= 126 && note_name_len < NOTE_NAME_MAX - 1) {
            char cc = c;
            if (cc >= 'a' && cc <= 'z') cc = (char)(cc - 32);
            if ((cc >= 'A' && cc <= 'Z') || (cc >= '0' && cc <= '9') || cc == '.' || cc == '_' || cc == '-') {
                note_name[note_name_len++] = cc; note_name[note_name_len] = 0;
            }
            return 1;
        }
        return 0;
    }
    if (key == KEY_BACKSPACE) {
        if (note_len > 0) { note_len--; note_buf[note_len] = 0; }
        return 1;
    }
    if (key == KEY_ENTER) {
        if (note_len < NOTE_MAX - 1) { note_buf[note_len++] = '\n'; note_buf[note_len] = 0; }
        return 1;
    }
    if (c && note_len < NOTE_MAX - 1 && (uint8_t)c >= 32 && (uint8_t)c != 127) {
        /* Support Cyrillic: direct CP1251->CP866 mapping for Russian letters */
        if (g_kbd_layout && (uint8_t)c >= 0xC0 && (uint8_t)c <= 0xDF) {
            /* Cyrillic capital letters in source - map to CP866 */
            note_buf[note_len++] = (uint8_t)(c - 0xC0 + 0x80);
        } else if (!g_kbd_layout && (uint8_t)c >= 0xE0 && (uint8_t)c <= 0xFF) {
            /* Cyrillic small letters in source - map to CP866 */
            note_buf[note_len++] = (uint8_t)(c - 0xE0 + 0x80);
        } else {
            note_buf[note_len++] = c;
        }
        note_buf[note_len] = 0;
        return 1;
    }
    return 0;
}
