#include "apps.h"
#include "drivers.h"
#include "nw_ui.h"
#include "nw_irq.h"

/* --- Display settings ----------------------------------------------------- */
static const int DISP_PRESETS[7][2] = {
    { 800, 600 }, { 1024, 768 }, { 1280, 720 }, { 1600, 900 }, { 1920, 1080 }, { 2560, 1440 }, { 3840, 2160 }
};
char g_display_msg[72] = "DISPI mode";

#define CFG_LBA 252
int config_save(void){
    static uint8_t buf[512]; int i; for(i=0;i<512;i++) buf[i]=0;
    buf[0]='N';buf[1]='W';buf[2]='C';buf[3]='F'; buf[4]=2;
    buf[5]=(uint8_t)g_theme; buf[6]=g_ss_mode;
    buf[7]=(uint8_t)(g_ss_timeout&0xFF); buf[8]=(uint8_t)(g_ss_timeout>>8);
    buf[9]=(uint8_t)g_speaker_on;
    buf[10]=(uint8_t)(g_kbd_layout ? 1 : 0);
    buf[11]=(uint8_t)(g_desktop_color + 1); /* 0 = theme default, 1..6 = preset */
    if(!g_fdc_ok) return 0;
    return fdc_write_lba(CFG_LBA, buf, 1);
}
int config_load(void){
    static uint8_t buf[512];
    if(!g_fdc_ok) return 0;
    if(!fdc_read_lba(CFG_LBA, buf, 1)) return 0;
    if(buf[0]!='N'||buf[1]!='W'||buf[2]!='C'||buf[3]!='F') return 0;
    if(buf[4]!=1 && buf[4]!=2) return 0;
    if(buf[5]<=2) g_theme=buf[5];
    if(buf[6]<=1) g_ss_mode=buf[6];
    g_ss_timeout = (uint16_t)buf[7] | ((uint16_t)buf[8]<<8);
    if(g_ss_timeout<10 || g_ss_timeout>600) g_ss_timeout=20;
    g_speaker_on = buf[9];
    if(buf[4]>=2 && buf[10]<=1) g_kbd_layout = buf[10];
    if(buf[11]<=6) g_desktop_color = (int)buf[11] - 1;
    return 1;
}

static void display_btn_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2;
    *bw = (iw - 32) / 2; *bh = 24;
    *bx = x0 + 12 + (i % 2) * (*bw + 8);
    *by = y0 + 38 + (i / 2) * 28;
}
static void theme_btn_rect(const Window *w, int i, int *bx, int *by, int *bw, int *bh) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2;
    *bw = (iw - 40) / 3; *bh = 24;
    *bx = x0 + 12 + i * (*bw + 8);
    *by = y0 + 168;
}

void draw_display(const Window *w) {
    int x0 = w->x + 1, y0 = w->y + TITLE_H, iw = w->w - 2, ih = w->h - TITLE_H - 1;
    int i; char out[72]; static const char *tn[3] = { "Classic", "Dark Night", "Retro Diskette" };
    fill_rect(x0, y0, iw, ih, 0x0F1B2E);
    out[0]=0; k_append(out,"Mode "); k_append_uint(out,(uint32_t)g_fb_w); k_append_ch(out,'x'); k_append_uint(out,(uint32_t)g_fb_h);
    k_append(out,"  UI "); k_append_uint(out,(uint32_t)g_sw); k_append_ch(out,'x'); k_append_uint(out,(uint32_t)g_sh);
    draw_text_t(x0+12,y0+10,out,0x93C5FD,1);
    draw_text_t(x0+12,y0+24,"Resolution:",0xF6C177,1);
    for (i=0;i<8;i++){ int bx,by,bw,bh; char lbl[20]; int cur=0;
        display_btn_rect(w,i,&bx,&by,&bw,&bh);
        if(i<7){ lbl[0]=0; k_append_uint(lbl,(uint32_t)DISP_PRESETS[i][0]); k_append_ch(lbl,'x'); k_append_uint(lbl,(uint32_t)DISP_PRESETS[i][1]); cur=(g_fb_w==DISP_PRESETS[i][0]&&g_fb_h==DISP_PRESETS[i][1]); }
        else { lbl[0]=0; k_append(lbl,"Native "); k_append_uint(lbl,(uint32_t)g_native_w); k_append_ch(lbl,'x'); k_append_uint(lbl,(uint32_t)g_native_h); cur=(g_fb_w==g_native_w&&g_fb_h==g_native_h); }
        draw_bevel_button(bx,by,bw,bh,lbl,cur);
    }
    draw_text_t(x0+12,y0+154,"Theme:",0xF6C177,1);
    for(i=0;i<3;i++){ int bx,by,bw,bh; theme_btn_rect(w,i,&bx,&by,&bw,&bh); draw_bevel_button(bx,by,bw,bh,tn[i],g_theme==i); }
    /* screensaver + config */
    out[0]=0; k_append(out,"SS: "); k_append_uint(out,(uint32_t)g_ss_timeout); k_append(out,"s");
    draw_text_t(x0+124,y0+208,out,0xD7E0EE,1);
    draw_bevel_button(x0+220,y0+200,50,24,"20s",g_ss_timeout==20);
    draw_bevel_button(x0+276,y0+200,50,24,"60s",g_ss_timeout==60);
    /* PC Speaker toggle */
    draw_bevel_button(x0+12,y0+200,104,24,g_speaker_on ? "Speaker: ON" : "Speaker: OFF", g_speaker_on);
    draw_bevel_button(x0+12,y0+234,80,24,"SaveCfg",0);
    draw_bevel_button(x0+100,y0+234,80,24,"LoadCfg",0);
    draw_text_t(x0+190,y0+242,g_display_msg,0x8FA6C7,1);
    (void)ih;
}

void handle_display_click(Window *w, int mx, int my) {
    int i,x0=w->x+1,y0=w->y+TITLE_H;
    for (i=0;i<8;i++){ int bx,by,bw,bh,nw,nh; display_btn_rect(w,i,&bx,&by,&bw,&bh);
        if(!point_in_rect(mx,my,bx,by,bw,bh)) continue;
        if(i<7){ nw=DISP_PRESETS[i][0]; nh=DISP_PRESETS[i][1]; } else { nw=g_native_w; nh=g_native_h; }
        if(video_set_mode(nw,nh)){ g_display_msg[0]=0; k_append(g_display_msg,"Mode "); k_append_uint(g_display_msg,(uint32_t)nw); k_append_ch(g_display_msg,'x'); k_append_uint(g_display_msg,(uint32_t)nh); g_mode_changed=1; }
        else k_strcpy(g_display_msg,"Failed");
        return;
    }
    for(i=0;i<3;i++){ int bx,by,bw,bh; theme_btn_rect(w,i,&bx,&by,&bw,&bh); if(!point_in_rect(mx,my,bx,by,bw,bh)) continue; wm_set_theme(i); k_strcpy(g_display_msg, i==0?"Classic":(i==1?"Dark Night":"Retro Diskette")); return; }
    if(point_in_rect(mx,my,x0+220,y0+200,50,24)){ g_ss_timeout=20; k_strcpy(g_display_msg,"SS 20s"); return; }
    if(point_in_rect(mx,my,x0+276,y0+200,50,24)){ g_ss_timeout=60; k_strcpy(g_display_msg,"SS 60s"); return; }
    /* PC Speaker toggle */
    if(point_in_rect(mx,my,x0+12,y0+200,104,24)){ 
        g_speaker_on = !g_speaker_on;
        if (g_speaker_on) speaker_beep(440, 100); else speaker_off();
        k_strcpy(g_display_msg, g_speaker_on?"Speaker: ON":"Speaker: OFF"); 
        return; 
    }

    if(point_in_rect(mx,my,x0+12,y0+234,80,24)){ k_strcpy(g_display_msg, config_save()?"Saved.":"Save err"); return; }
    if(point_in_rect(mx,my,x0+100,y0+234,80,24)){ k_strcpy(g_display_msg, config_load()?"Loaded.":"Load err"); return; }
}
