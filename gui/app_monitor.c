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
    uint32_t heap_total=0, heap_used=0, heap_free=0;
    uint32_t total_ram = 512u * 1024u * 1024u;
    uint32_t used_ram = 0;
    uint32_t freeb = 0;
    char buf[96];
    int i, y;
    int bar_w = iw - 210;
    kmem_stats(&heap_total, &heap_used, &heap_free);
    monitor_cpu_tick();
    /* Realistic RAM estimate: base kernel/static + backbuffer + heap allocations + GUI/window overhead */
    used_ram = 4u * 1024u * 1024u; /* kernel code/data/stacks/static buffers baseline */
    used_ram += (uint32_t)g_fb_w * (uint32_t)g_fb_h * 3u; /* GUI backbuffer in RAM */
    used_ram += heap_used; /* kmalloc allocations */
    used_ram += 256u * 1024u; /* desktop/GUI subsystem static overhead */
    used_ram += (uint32_t)g_win_count * 48u * 1024u; /* per-window/state overhead estimate */
    if (used_ram > total_ram) used_ram = total_ram;
    freeb = total_ram - used_ram;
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
    draw_text_t(x0 + 12, y0 + 32, "CPU history", 0x7C8BA6, 1);
    fill_rect(x0 + 124, y0 + 30, 48*3, 24, 0x0A1424);
    draw_rect(x0 + 124, y0 + 30, 48*3, 24, 0x2E4468);
    for(i=0;i<48;i++){
        int idx = (g_cpu_hist_pos + i) % 48;
        int v = g_cpu_hist[idx];
        int h = (v * 22) / 100;
        if(h<1) h=1;
        fill_rect(x0 + 125 + i*3, y0 + 31 + (22-h), 2, h, 0x34D399);
    }

    /* RAM */
    draw_text_t(x0 + 14, y0 + 62, "RAM", 0x9FB3D1, 1);
    {
        uint32_t pct = total_ram ? (used_ram * 100u) / total_ram : 0;
        if (pct == 0 && used_ram > 0) pct = 1;
        draw_progress_bar(x0 + 70, y0 + 60, bar_w, 14, (int)pct, 0x60A5FA, 0x1B2D48, 0x2E4468);
        buf[0]=0; k_append_uint(buf, used_ram/1024/1024); k_append(buf," / "); k_append_uint(buf,total_ram/1024/1024); k_append(buf," MB");
        draw_text_t(x0 + 80 + bar_w, y0 + 62, buf, 0xE5EAF3, 1);
    }
    buf[0]=0; k_append(buf,"Free: "); k_append_uint(buf, freeb/1024/1024); k_append(buf," MB  Heap used ");
    k_append_uint(buf, heap_used/1024); k_append(buf," KB");
    draw_text_t(x0 + 14, y0 + 82, buf, 0x8FA6C7, 1);

    /* GPU / VRAM */
    draw_text_t(x0 + 14, y0 + 100, "GPU/VRAM", 0x9FB3D1, 1);
    {
        uint32_t fb_bytes = (uint32_t)g_fb_w * (uint32_t)g_fb_h * 3u; /* 24bpp framebuffer */
        uint32_t vram_bytes = fb_bytes * 2u; /* front + back buffer */
        uint32_t vram_mb_x10 = (vram_bytes * 10u) / (1024u * 1024u);
        int active = 0;
        int gpu_load;
        for (i = 0; i < g_win_count; i++) if (g_windows[i].used && !g_windows[i].minimized) active++;
        gpu_load = 8 + g_win_count * 6 + active * 10;
        if (gpu_load > 100) gpu_load = 100;
        draw_progress_bar(x0 + 70, y0 + 98, bar_w, 14, gpu_load, 0xF59E0B, 0x1B2D48, 0x2E4468);
        buf[0]=0; k_append_uint(buf, vram_mb_x10 / 10u); k_append(buf,".");
        k_append_uint(buf, vram_mb_x10 % 10u); k_append(buf," MB  load ");
        k_append_uint(buf, (uint32_t)gpu_load); k_append(buf,"%");
        draw_text_t(x0 + 80 + bar_w, y0 + 100, buf, 0xE5EAF3, 1);
        buf[0]=0; k_append(buf,"FB "); k_append_uint(buf,(uint32_t)g_fb_w); k_append(buf,"x");
        k_append_uint(buf,(uint32_t)g_fb_h); k_append(buf,"x24  2 buffers  Active wins: "); k_append_uint(buf,(uint32_t)active);
        draw_text_t(x0 + 14, y0 + 120, buf, 0x8FA6C7, 1);
    }

    /* uptime / system */
    buf[0]=0; k_append(buf,"Uptime: "); fmt_uptime(buf + k_strlen(buf));
    k_append(buf,"   Windows: "); k_append_uint(buf,(uint32_t)g_win_count);
    draw_text_t(x0 + 14, y0 + 138, buf, 0xC7D2E5, 1);

    /* process/window list */
    draw_text_t(x0 + 14, y0 + 158, "Open windows (select + Close):", 0xF6C177, 1);
    y = y0 + 176;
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
    int i, y = y0 + 176;
    for(i=0;i<g_win_count && y < y0 + ih - 34; i++){
        if(!g_windows[i].used) continue;
        if(point_in_rect(mx,my,x0 + 12, y, iw - 24, 18)){
            g_monitor_sel = i;
            if(point_in_rect(mx,my,x0 + iw - 86, y + 1, 60, 16)){
                /* force close selected window and keep selection valid */
                win_close(i);
                if(g_monitor_sel == i) g_monitor_sel = -1;
                else if(g_monitor_sel > i) g_monitor_sel--;
                if(g_monitor_sel >= g_win_count) g_monitor_sel = g_win_count - 1;
            }
            return;
        }
        y += 20;
    }
}
