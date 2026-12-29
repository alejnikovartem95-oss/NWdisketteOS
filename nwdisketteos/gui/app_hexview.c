#include "apps.h"
#include "drivers.h"

/* -------------------------------------------------------------------------- */
/* HexView                                                                    */
/* -------------------------------------------------------------------------- */
static int g_hex_lba = 0;
static uint8_t g_hex_buf[512];
static int g_hex_ok = 0;
static char g_hex_msg[32] = "Ready";

static void hexview_load(void){
    g_hex_ok = fdc_read_lba((uint32_t)g_hex_lba, g_hex_buf, 1);
    if(g_hex_ok) k_strcpy(g_hex_msg, "Sector loaded");
    else { k_strcpy(g_hex_msg, "Read error"); for(int i=0;i<512;i++) g_hex_buf[i]=0; }
}
void hexview_open(void){ g_hex_lba = 0; hexview_load(); }
void hexview_scroll(int delta){ g_hex_lba += delta; if(g_hex_lba < 0) g_hex_lba = 0; if(g_hex_lba > 2879) g_hex_lba = 2879; hexview_load(); }
void hexview_set(int lba){ g_hex_lba = lba; if(g_hex_lba<0) g_hex_lba=0; if(g_hex_lba>2879) g_hex_lba=2879; hexview_load(); }


void draw_hexview(const Window *w){
    int x0=w->x+1,y0=w->y+TITLE_H,iw=w->w-2,ih=w->h-TITLE_H-1;
    char line[80], tmp[8];
    int row;
    fill_rect(x0,y0,iw,ih,0x0B1220);
    draw_text_t(x0+10,y0+8,"HexView - Floppy sector",0xA78BFA,1);
    line[0]=0; k_append(line,"LBA: "); k_append_uint(line,(uint32_t)g_hex_lba); k_append(line," / 2879   ");
    k_append(line, g_hex_ok?"OK":"ERR");
    draw_text_t(x0+10,y0+24,line,0xD7E0EE,1);
    draw_bevel_button(x0+300,y0+6,40,20,"<",0);
    draw_bevel_button(x0+344,y0+6,40,20,">",0);
    draw_bevel_button(x0+388,y0+6,44,20,"-16",0);
    draw_bevel_button(x0+436,y0+6,44,20,"+16",0);
    draw_bevel_button(x0+484,y0+6,40,20,"0",0);
    draw_bevel_button(x0+528,y0+6,52,20,"2879",0);
    draw_text_t(x0+10,y0+44,"Offs  00 01 02 03 04 05 06 07  08 09 0A 0B 0C 0D 0E 0F  ASCII",0x7C8BA6,1);
    for(row=0; row<16; row++){
        int off=row*16;
        int i,p=0;
        /* offset */
        tmp[0]="0123456789ABCDEF"[(off>>4)&0xF]; tmp[1]="0123456789ABCDEF"[off&0xF]; tmp[2]=0;
        line[p++]=tmp[0]; line[p++]=tmp[1]; line[p++]=' '; line[p++]=' ';
        for(i=0;i<16;i++){
            uint8_t v=g_hex_buf[off+i];
            line[p++]="0123456789ABCDEF"[(v>>4)&0xF];
            line[p++]="0123456789ABCDEF"[v&0xF];
            line[p++]=' ';
            if(i==7) line[p++]=' ';
        }
        line[p++]=' ';
        for(i=0;i<16;i++){
            uint8_t v=g_hex_buf[off+i];
            line[p++]=(v>=32 && v<=126)?(char)v:'.';
        }
        line[p]=0;
        draw_text_t(x0+10, y0+58 + row*12, line, 0xC7D2E5, 1);
    }
    line[0]=0; k_append(line,"Keys: Left/Right +-1  PgUp/PgDn +-16  Home/End"); 
    draw_text_t(x0+10, y0+ih-16, line, 0x8FA6C7, 1);
}
void handle_hexview_click(Window *w, int mx, int my){
    int x0=w->x+1,y0=w->y+TITLE_H;
    if(point_in_rect(mx,my,x0+300,y0+6,40,20)){ hexview_scroll(-1); return; }
    if(point_in_rect(mx,my,x0+344,y0+6,40,20)){ hexview_scroll(1); return; }
    if(point_in_rect(mx,my,x0+388,y0+6,44,20)){ hexview_scroll(-16); return; }
    if(point_in_rect(mx,my,x0+436,y0+6,44,20)){ hexview_scroll(16); return; }
    if(point_in_rect(mx,my,x0+484,y0+6,40,20)){ hexview_set(0); return; }
    if(point_in_rect(mx,my,x0+528,y0+6,52,20)){ hexview_set(2879); return; }
}
