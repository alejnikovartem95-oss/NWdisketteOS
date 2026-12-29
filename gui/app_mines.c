#include "apps.h"
#include "nw_irq.h"

/* Minesweeper state */
#define MINE_N 9
#define MINE_CELLS (MINE_N * MINE_N)
#define MINE_COUNT 10
static uint8_t mine_grid[MINE_CELLS];   /* 1 = mine */
static uint8_t mine_state[MINE_CELLS];  /* 0 hidden, 1 revealed, 2 flagged */
static int mine_ready = 0, mine_over = 0, mine_win = 0, mine_flags = 0;
static uint32_t mine_seed = 0x12345u;

/* --- Minesweeper ---------------------------------------------------------- */
static uint32_t mine_rand(void) {
    mine_seed = mine_seed * 1664525u + 1013904223u;
    return mine_seed >> 8;
}
void mines_reset(void) {
    int i;
    for (i = 0; i < MINE_CELLS; i++) { mine_grid[i] = 0; mine_state[i] = 0; }
    mine_ready = 0; mine_over = 0; mine_win = 0; mine_flags = 0;
    mine_seed = (g_ticks ^ 0x9E3779B9u) + 0x12345u;
    if (mine_seed == 0) mine_seed = 0x12345u;
}
static int mine_adj(int idx) {
    int r = idx / MINE_N, c = idx % MINE_N, dr, dc, n = 0;
    for (dr = -1; dr <= 1; dr++) for (dc = -1; dc <= 1; dc++) {
        int rr, cc;
        if (!dr && !dc) continue;
        rr = r + dr; cc = c + dc;
        if (rr < 0 || rr >= MINE_N || cc < 0 || cc >= MINE_N) continue;
        if (mine_grid[rr * MINE_N + cc]) n++;
    }
    return n;
}
static void mine_place(int safe) {
    int placed = 0;
    while (placed < MINE_COUNT) {
        int p = (int)(mine_rand() % MINE_CELLS);
        if (p == safe || mine_grid[p]) continue;
        mine_grid[p] = 1; placed++;
    }
    mine_ready = 1;
}
static void mine_open_cell(int idx) {
    int q[MINE_CELLS], qh = 0, qt = 0, revealed = 0, i;
    if (mine_over || idx < 0 || idx >= MINE_CELLS) return;
    if (mine_state[idx] != 0) return;
    if (!mine_ready) mine_place(idx);
    if (mine_grid[idx]) { mine_state[idx] = 1; mine_over = 1; mine_win = 0; return; }
    mine_state[idx] = 1;
    q[qt++] = idx;
    while (qh < qt) {
        int c = q[qh++];
        int r, cc, dr, dc;
        if (mine_adj(c) != 0) continue;
        r = c / MINE_N; cc = c % MINE_N;
        for (dr = -1; dr <= 1; dr++) for (dc = -1; dc <= 1; dc++) {
            int rr = r + dr, c2 = cc + dc;
            if ((!dr && !dc) || rr < 0 || rr >= MINE_N || c2 < 0 || c2 >= MINE_N) continue;
            { int ni = rr * MINE_N + c2; if (mine_state[ni] == 0 && !mine_grid[ni]) { mine_state[ni] = 1; q[qt++] = ni; } }
        }
    }
    for (i = 0; i < MINE_CELLS; i++) if (mine_state[i] == 1) revealed++;
    if (revealed == MINE_CELLS - MINE_COUNT) { mine_over = 1; mine_win = 1; }
}
static void mine_grid_geom(const Window *w, int *gx, int *gy) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2;
    *gx = x0 + (iw - MINE_N * 22) / 2;
    *gy = y0 + 50;
}
void handle_mines_click(Window *w, int mx, int my, int right) {
    int gx, gy, c, r, idx;
    int bx, by, bw = MINE_N * 22, bh = 24;
    mine_grid_geom(w, &gx, &gy);
    bx = gx; by = gy + MINE_N * 22 + 10;
    if (!right && point_in_rect(mx, my, bx, by, bw, bh)) { mines_reset(); return; }
    if (!point_in_rect(mx, my, gx, gy, MINE_N * 22, MINE_N * 22)) return;
    c = (mx - gx) / 22; r = (my - gy) / 22;
    if (c < 0 || c >= MINE_N || r < 0 || r >= MINE_N) return;
    idx = r * MINE_N + c;
    if (mine_over) return;
    if (right) {
        if (mine_state[idx] == 0) { mine_state[idx] = 2; mine_flags++; }
        else if (mine_state[idx] == 2) { mine_state[idx] = 0; mine_flags--; }
    } else {
        if (mine_state[idx] == 0) mine_open_cell(idx);
    }
}
void draw_mines(const Window *w) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2, ih = w->h - TITLE_H - 1;
    int gx, gy, r, c, i;
    char buf[32];
    static const uint32_t NUM_COLS[9] = {
        0x0F172A, 0x1D4ED8, 0x15803D, 0xDC2626, 0x4338CA,
        0x991B1B, 0x0E7490, 0x111827, 0x6B7280
    };
    fill_rect(x0, y0, iw, ih, 0x0F1B2E);
    mine_grid_geom(w, &gx, &gy);
    k_itoa(MINE_COUNT - mine_flags, buf);
    draw_text_t(x0 + 14, y0 + 14, "Mines:", 0x9FB3D1, 1);
    draw_text_t(x0 + 62, y0 + 14, buf, 0xFF7B72, 1);
    if (mine_over) draw_text_t(x0 + iw - 88, y0 + 14, mine_win ? "YOU WIN!" : "BOOM!", mine_win ? 0x5CE68A : 0xFF7B72, 1);
    else draw_text_t(x0 + iw - 112, y0 + 14, "L-click open", 0x6F86A6, 1);
    for (i = 0; i < MINE_CELLS; i++) {
        int cx = gx + (i % MINE_N) * 22, cy = gy + (i / MINE_N) * 22;
        int st = mine_state[i];
        if (st == 1) {
            int adj = mine_adj(i);
            fill_rect(cx + 1, cy + 1, 20, 20, (mine_grid[i] && mine_over) ? 0xEF4444 : 0x1B2A44);
            draw_rect(cx, cy, 22, 22, 0x334A6E);
            if (mine_grid[i]) draw_text_t(cx + 7, cy + 7, "*", 0xFFFFFF, 1);
            else if (adj > 0) {
                char nb[2]; nb[0] = (char)('0' + adj); nb[1] = 0;
                draw_text_t(cx + 7, cy + 7, nb, NUM_COLS[adj], 1);
            }
        } else {
            fill_rect(cx + 1, cy + 1, 20, 20, 0xB8C4D6);
            fill_rect(cx + 1, cy + 1, 20, 2, 0xE5EBF5);
            fill_rect(cx + 1, cy + 1, 2, 20, 0xE5EBF5);
            fill_rect(cx + 1, cy + 19, 20, 2, 0x64748B);
            fill_rect(cx + 19, cy + 1, 2, 20, 0x64748B);
            draw_rect(cx, cy, 22, 22, 0x334155);
            if (st == 2) {
                if (mine_over && !mine_win && !mine_grid[i]) draw_text_t(cx + 7, cy + 7, "X", 0xDC2626, 1);
                else { fill_rect(cx + 9, cy + 5, 3, 11, 0xDC2626); fill_rect(cx + 6, cy + 7, 9, 6, 0xDC2626); }
            }
        }
    }
    {
        int bx = gx, bw = MINE_N * 22, by = gy + MINE_N * 22 + 10;
        draw_bevel_button(bx, by, bw, 24, "New Game (R)", 0);
    }
    (void)r; (void)c;
}
