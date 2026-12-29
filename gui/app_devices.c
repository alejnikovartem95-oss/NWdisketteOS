#include "apps.h"
#include "drivers.h"
#include "nw_ui.h"
#include "nw_irq.h"
#include "nw_lib.h"

void draw_devices(const Window *w) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2, ih = w->h - TITLE_H - 1;
    int y = y0 + 10, i;
    char out[160], mac[24], ips[20];
    uint32_t ip,mask,gw,dns;
    fill_rect(x0, y0, iw, ih, 0x0F1B2E);
    draw_text_t(x0 + 12, y, "Device Manager / Drivers (detected at boot)", 0x93C5FD, 1); y += 20;
    out[0]=0; k_append(out,"Video: "); k_append_uint(out,(uint32_t)g_fb_w); k_append_ch(out,'x'); k_append_uint(out,(uint32_t)g_fb_h);
    k_append(out,"x"); k_append_uint(out,(uint32_t)(g_fb_bpp_bytes*8)); k_append(out,"  driver=bochs-dispi/vesa (VBE framebuffer)");
    draw_text_t(x0+12, y, out, 0xD7E0EE, 1); y += 16;
    out[0]=0; k_append(out,"Input: PS/2 kbd+mouse");
    if (g_usb_kbd_active) k_append(out," + USB HID keyboard");
    if (g_usb_mouse_active) k_append(out," + USB HID mouse");
    k_append(out, g_usb_uhci_ok ? "  |  USB UHCI: ready" : "  |  USB UHCI: not found");
    draw_text_t(x0+12, y, out, 0xD7E0EE, 1); y += 18;
    draw_text_t(x0+12, y, "PCI devices:", 0xF6C177, 1); y += 16;
    for (i = 0; i < g_pci_count && y < y0 + ih - 90; i++) {
        pci_dev_t *d = &g_pci[i];
        out[0]=0; k_append(out," "); k_append_uint(out,d->bus); k_append_ch(out,':'); k_append_uint(out,d->slot); k_append_ch(out,'.'); k_append_uint(out,d->func);
        k_append(out,"  "); k_append(out,d->label);
        k_append(out,"  drv="); k_append(out,d->driver?d->driver:"none");
        draw_text_t(x0+12, y, out, 0xC7D2E5, 1); y += 14;
    }
    y += 4;
    draw_text_t(x0+12, y, "USB devices:", 0xF6C177, 1); y += 16;
    if (g_usb_count == 0) { draw_text_t(x0+16, y, "(none enumerated - add -device usb-kbd/-device usb-mouse to test)", 0x7C8BA6, 1); y += 14; }
    for (i = 0; i < g_usb_count && y < y0 + ih - 54; i++) {
        usb_dev_t *u = &g_usb[i];
        out[0]=0; k_append(out," addr "); k_append_uint(out,u->addr); k_append(out,": "); k_append(out,u->label);
        k_append(out,"  drv="); k_append(out,u->driver?u->driver:"none");
        draw_text_t(x0+16, y, out, 0xC7D2E5, 1); y += 14;
    }
    y += 4;
    net_get_ip(&ip,&mask,&gw,&dns); net_format_ip(ip,ips);
    out[0]=0; k_append(out,"Network: "); k_append(out, g_nic_ok?g_nic_name:"no NIC");
    if (g_nic_ok) { net_format_mac(g_nic_mac, mac); k_append(out,"  MAC "); k_append(out,mac); k_append(out,"  IP "); k_append(out,ips); }
    draw_text_t(x0+12, y, out, 0x5CE68A, 1); y += 16;
    draw_text_t(x0+12, y, "Wi-Fi note: Realtek RTL8822BU/RTL8821CE are detected, but need firmware +", 0x8FA6C7, 1); y += 14;
    draw_text_t(x0+12, y, "802.11/WPA2 stack (full driver is a next-stage task). Network uses RTL8139 now.", 0x8FA6C7, 1);
}

static const signed char clk_c[60]={0,13,26,39,52,64,75,85,94,103,110,116,121,124,126,127,126,124,121,116,110,103,94,85,75,64,52,39,26,13,0,-13,-26,-39,-52,-63,-75,-85,-94,-103,-110,-116,-121,-124,-126,-127,-126,-124,-121,-116,-110,-103,-94,-85,-75,-64,-52,-39,-26,-13};
static const signed char clk_s[60]={-127,-126,-124,-121,-116,-110,-103,-94,-85,-75,-63,-52,-39,-26,-13,0,13,26,39,52,63,75,85,94,103,110,116,121,124,126,127,126,124,121,116,110,103,94,85,75,63,52,39,26,13,0,-13,-26,-39,-52,-64,-75,-85,-94,-103,-110,-116,-121,-124,-126};
void draw_clock_app(const Window *w){
    int x0=w->x+1,y0=w->y+TITLE_H,iw=w->w-2,ih=w->h-TITLE_H-1;
    int hh,mm,ss,d,mo,yr,wd; char out[64]; int i;
    int cx=x0+110, cy=y0+ih/2+8, r=78;
    rtc_read(&hh,&mm,&ss,&d,&mo,&yr,&wd);
    fill_rect(x0,y0,iw,ih,0x0F1B2E);
    for(i=0;i<60;i++){ int px=cx+(clk_c[i]*r)/127, py=cy+(clk_s[i]*r)/127; uint32_t c=(i%5==0)?0xFFFFFF:0x4B5E78; fill_rect(px-(i%5==0?2:1),py-(i%5==0?2:1),(i%5==0?4:2),(i%5==0?4:2),c); }
    { int hi=((hh%12)*5 + mm/12)%60; int t; for(t=0;t<r-30;t+=2) fill_rect(cx+(clk_c[hi]*t)/127-1, cy+(clk_s[hi]*t)/127-1,3,3,0xFFFFFF); }
    { int t; for(t=0;t<r-14;t+=2) fill_rect(cx+(clk_c[mm%60]*t)/127, cy+(clk_s[mm%60]*t)/127,2,2,0x93C5FD); }
    { int t; for(t=0;t<r-8;t++) fill_rect(cx+(clk_c[ss%60]*t)/127, cy+(clk_s[ss%60]*t)/127,1,1,0xFF7B72); }
    fill_rect(cx-3,cy-3,7,7,0xFBBF24);
    draw_text_t(x0+230,y0+20,"Clock",0xFBBF24,1);
    out[0]=0; if(hh<10)k_append_ch(out,'0'); k_append_uint(out,(uint32_t)hh); k_append_ch(out,':'); if(mm<10)k_append_ch(out,'0'); k_append_uint(out,(uint32_t)mm); k_append_ch(out,':'); if(ss<10)k_append_ch(out,'0'); k_append_uint(out,(uint32_t)ss);
    draw_text_t(x0+230,y0+44,out,0xFFFFFF,2);
    out[0]=0; k_append(out,WDAY_NAMES[wd%7]); k_append(out," "); k_append_uint(out,(uint32_t)d); k_append_ch(out,'.'); k_append_uint(out,(uint32_t)mo); k_append_ch(out,'.'); k_append_uint(out,(uint32_t)yr);
    draw_text_t(x0+230,y0+80,out,0xD7E0EE,1);
    draw_text_t(x0+230,y0+100,"RTC",0x6F86A6,1);
}
