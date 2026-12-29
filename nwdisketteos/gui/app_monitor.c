#include "apps.h"
#include "mem.h"
#include "nw_ui.h"

/* --- System Monitor ------------------------------------------------------- */
static int g_cpu_hist[48];
static int g_cpu_hist_pos = 0;
static uint32_t g_cpu_hist_last = 0;
static int g_monitor_sel = -1;

static void monitor_cpu_tick(void){
    uint32_t now = g_ticks;
    if ((uint32_t)(now - g_cpu_hist_last) < 200) return;
    g_cpu_hist_last = now;
    /* simple synthetic load: base + activity from windows/ticks */
    {
        int v = 4 + (int)((g_ticks / 37u) % 7u) + g_win_count * 3;
        if (v > 100) v = 100;
        g_cpu_hist[g_cpu_hist_pos % 48] = v;
        g_cpu_hist_pos++;
    }
}

void draw_monitor(const Window *w) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2, ih = w->h - TITLE_H - 1;
    uint32_t total=0, used=0, freeb=0;
    char buf[64];
    int i, y;
    int bar_w = iw - 210;
    kmem_stats(&total, &used, &freeb);
    monitor_cpu_tick();
    if (bar_w < 80) bar_w = 80;
    if (bar_w > 220) bar_w = 220;
    fill_rect(x0, y0, iw, ih, C_CONTENT_BG);

    /* CPU */
    draw_text_t(x0 + 14, y0 + 12, "CPU", 0x9FB3D1, 1);
    {
        int cpu = g_cpu_hist[(g_cpu_hist_pos + 47) % 48];
        draw_progress_bar(x0 + 70, y0 + 10, bar_w, 14, cpu, 0x34D399, 0x1B2D48, 0x2E4468);
        k_itoa(cpu, buf); k_append(buf, "%");
        draw_text_t(x0 + 80 + bar_w, y0 + 12, buf, 0xE5EAF3, 1);
    }
    /* CPU graph */
    draw_text_t(x0 + 14, y0 + 32, "CPU history", 0x7C8BA6, 1);
    fill_rect(x0 + 90, y0 + 30, 48*3, 24, 0x0A1424);
    draw_rect(x0 + 90, y0 + 30, 48*3, 24, 0x2E4468);
    for(i=0;i<48;i++){
        int idx = (g_cpu_hist_pos + i) % 48;
        int v = g_cpu_hist[idx];
        int h = (v * 22) / 100;
        if(h<1) h=1;
        fill_rect(x0 + 91 + i*3, y0 + 31 + (22-h), 2, h, 0x34D399);
    }

    /* RAM */
    draw_text_t(x0 + 14, y0 + 62, "RAM", 0x9FB3D1, 1);
    {
        uint32_t pct = total ? (used * 100u) / total : 0;
        draw_progress_bar(x0 + 70, y0 + 60, bar_w, 14, (int)pct, 0x60A5FA, 0x1B2D48, 0x2E4468);
        buf[0]=0; k_append_uint(buf, used/1024/1024); k_append(buf," / "); k_append_uint(buf,total/1024/1024); k_append(buf," MB");
        draw_text_t(x0 + 80 + bar_w, y0 + 62, buf, 0xE5EAF3, 1);
    }
    buf[0]=0; k_append(buf,"Free: "); k_append_uint(buf, freeb/1024/1024); k_append(buf," MB   Heap 0x00400000-0x20000000");
    draw_text_t(x0 + 14, y0 + 82, buf, 0x8FA6C7, 1);

    /* uptime / system */
    buf[0]=0; k_append(buf,"Uptime: "); fmt_uptime(buf + k_strlen(buf));
    k_append(buf,"   Windows: "); k_append_uint(buf,(uint32_t)g_win_count);
    draw_text_t(x0 + 14, y0 + 100, buf, 0xC7D2E5, 1);

    /* process/window list */
    draw_text_t(x0 + 14, y0 + 122, "Open windows (select + Close):", 0xF6C177, 1);
    y = y0 + 140;
    for(i=0;i<g_win_count && y < y0 + ih - 34; i++){
        Window *tw = &g_windows[i];
        int sel = (g_monitor_sel == i);
        if(!tw->used) continue;
        fill_rect(x0 + 12, y, iw - 24, 18, sel ? 0x1E4C8A : 0x122038);
        if(sel) draw_rect(x0 + 12, y, iw - 24, 18, 0x60A5FA);
        buf[0]=0; k_append(buf, tw->minimized?"[min] ":"[win] "); k_append(buf, tw->title);
        draw_text_t(x0 + 18, y + 5, buf, 0xE5EAF3, 1);
        draw_bevel_button(x0 + iw - 86, y + 1, 60, 16, "Close", 0);
        y += 20;
    }
    if(g_win_count==0) draw_text_t(x0 + 18, y0 + 142, "(no windows)", 0x7C8BA6, 1);
    draw_text_t(x0 + 14, y0 + ih - 18, "kmalloc/kfree heap active. Click row to select, Close to kill.", 0x8FA6C7, 1);
}

void handle_monitor_click(Window *w, int mx, int my){
    int x0=w->x+1, y0=w->y+TITLE_H, iw=w->w-2, ih=w->h-TITLE_H-1;
    int i, y = y0 + 140;
    for(i=0;i<g_win_count && y < y0 + ih - 34; i++){
        if(!g_windows[i].used) continue;
        if(point_in_rect(mx,my,x0 + 12, y, iw - 24, 18)){
            g_monitor_sel = i;
            if(point_in_rect(mx,my,x0 + iw - 86, y + 1, 60, 16)){
                /* force close selected window */
                win_close(i);
                if(g_monitor_sel >= g_win_count) g_monitor_sel = g_win_count - 1;
            }
            return;
        }
        y += 20;
    }
}
