#include "apps.h"
#include "drivers.h"

/* Calc state */
static int calc_acc = 0;
static int calc_cur = 0;
static int calc_has_cur = 0;
static char calc_op = 0;
static int calc_just_eq = 0;

/* --- Calculator ----------------------------------------------------------- */
static const char *const CALC_LABELS[16] = {
    "7", "8", "9", "/",
    "4", "5", "6", "*",
    "1", "2", "3", "-",
    "C", "0", "=", "+"
};

void calc_reset(void) { calc_acc = 0; calc_cur = 0; calc_has_cur = 0; calc_op = 0; calc_just_eq = 0; }
static int calc_apply(int a, int b, char op) {
    if (op == '+') return a + b;
    if (op == '-') return a - b;
    if (op == '*') return a * b;
    if (op == '/') return b == 0 ? 0 : (a / b);
    return b;
}
void calc_press(const char *label) {
    char c = label[0];
    if (c >= '0' && c <= '9') {
        if (calc_just_eq) { calc_acc = 0; calc_op = 0; calc_cur = 0; calc_has_cur = 0; calc_just_eq = 0; }
        calc_cur = calc_cur * 10 + (c - '0');
        if (calc_cur > 999999) calc_cur = 999999;
        calc_has_cur = 1;
        return;
    }
    if (c == 'C') { calc_reset(); return; }
    if (c == '+' || c == '-' || c == '*' || c == '/') {
        if (calc_has_cur) {
            if (calc_op && !calc_just_eq) calc_acc = calc_apply(calc_acc, calc_cur, calc_op);
            else if (!calc_op) calc_acc = calc_cur;
            else calc_acc = calc_apply(calc_acc, calc_cur, calc_op);
        }
        calc_op = c; calc_cur = 0; calc_has_cur = 0; calc_just_eq = 0;
        return;
    }
    if (c == '=') {
        if (calc_op && calc_has_cur) calc_acc = calc_apply(calc_acc, calc_cur, calc_op);
        else if (calc_has_cur) calc_acc = calc_cur;
        calc_cur = calc_acc; calc_has_cur = 1; calc_op = 0; calc_just_eq = 1;
        return;
    }
}

void draw_calc(const Window *w) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2, ih = w->h - TITLE_H - 1;
    char buf[24];
    int i;
    int bx = w->x + 14, by = y0 + 52;
    fill_rect(x0, y0, iw, ih, 0x0F1B2E);
    fill_rect(w->x + 14, y0 + 12, w->w - 28, 30, 0x0A1424);
    draw_rect(w->x + 14, y0 + 12, w->w - 28, 30, 0x2E4468);
    if (calc_has_cur || calc_op == 0) k_itoa(calc_cur, buf);
    else k_itoa(calc_acc, buf);
    draw_text_t(w->x + w->w - 24 - k_strlen(buf) * 8, y0 + 23, buf, 0x5CE68A, 1);
    for (i = 0; i < 16; i++) {
        int r = i / 4, c = i % 4;
        int x = bx + c * 54, y = by + r * 44;
        char ch = CALC_LABELS[i][0];
        uint32_t bg = 0x1B2A44, border = 0x334A6E, fg = 0xE5EAF3;
        if (ch == 'C') { bg = 0x7A2E3A; border = 0xC25A68; fg = 0xFFFFFF; }
        else if (ch == '=') { bg = 0x1E7A56; border = 0x35C08A; fg = 0xFFFFFF; }
        else if (ch == '+' || ch == '-' || ch == '*' || ch == '/') { bg = 0x1E4C8A; border = 0x3B6FC4; fg = 0xFFFFFF; }
        draw_button(x, y, 46, 36, CALC_LABELS[i], bg, border, fg);
    }
}


void handle_calc_click(Window *w, int mx, int my) {
    int i;
    int bx = w->x + 14, by = w->y + TITLE_H + 52;
    for (i = 0; i < 16; i++) {
        int r = i / 4, c = i % 4;
        if (point_in_rect(mx, my, bx + c * 54, by + r * 44, 46, 36)) {
            calc_press(CALC_LABELS[i]);
            return;
        }
    }
}

/* --- Help app ------------------------------------------------------------ */
void draw_help(const Window *w){
    int x0=w->x+1,y0=w->y+TITLE_H, iw=w->w-2, ih=w->h-TITLE_H-1;
    int y=y0+10;
    fill_rect(x0,y0,iw,ih,0x0F1B2E);
    draw_text_t(x0+12,y,"NWdisketteOS v1.9 - Help",0x38BDF8,2); y+=28;
    draw_text_t(x0+12,y,"Terminal (nwsh):",0xF6C177,1); y+=16;
    draw_text_t(x0+12,y," help ls cat rm df fsck echo time date mem cls ver open",0xD7E0EE,1); y+=14;
    draw_text_t(x0+12,y," net ping dns beep div0 panic reboot shutdown",0xD7E0EE,1); y+=20;
    draw_text_t(x0+12,y,"Disk layout:",0xF6C177,1); y+=16;
    draw_text_t(x0+12,y," 0 boot 1-4 stage2 5-784 kernel 1000+ backup",0xC7D2E5,1); y+=14;
    draw_text_t(x0+12,y," 544-575 paint  600-729 NWFS  2879 service rec",0xC7D2E5,1); y+=20;
    draw_text_t(x0+12,y,"NWFS dirs: /sys /home /cache  (quotas, Open/Save dialogs)",0xD7E0EE,1); y+=14;
    draw_text_t(x0+12,y,"Notepad/Paint: choose dir + Browse, Save/Load by name.",0xD7E0EE,1); y+=14;
    draw_text_t(x0+12,y,"Terminal: ls cat rm df fsck clone_test   HexView: arrows",0xD7E0EE,1);
}

void handle_help_click(Window *w, int mx, int my){ (void)w; (void)mx; (void)my; }
