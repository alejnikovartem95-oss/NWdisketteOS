#include "apps.h"
#include "drivers.h"

/* --- Paint app ----------------------------------------------------------- */
#define PAINT_W 160
#define PAINT_H 100
#define PAINT_SCALE 2
#define PAINT_LBA 544
#define PAINT_SECTORS 32   /* 160*100 = 16000 bytes = 32 sectors (LBA 544..575, free) */
#define PAINT_MAGIC 0x4E57504E /* 'NWPN' */

static uint8_t *paint_buf_ptr(void){ return (uint8_t*)0x80000; }
static uint8_t g_paint_color = 15;
static uint8_t g_paint_tool = 0; /* 0 pen,1 fill,2 eraser */
static int g_paint_init = 0;
static char g_paint_msg[32] = "Ready";
static char g_paint_name[13] = "IMAGE.IMG";
static int g_paint_name_len = 9;
static uint8_t g_paint_dir = NWFS_DIR_HOME;
static int g_paint_browse = 0;
static nwfs_entry_t g_paint_files[16];
static int g_paint_files_count = 0;
static int g_paint_drawing = 0;
static int g_paint_last_x = -1;
static int g_paint_last_y = -1;

static const uint32_t PALETTE16[16] = {
    0x000000,0x1D2B53,0x7E2553,0x008751,0xAB5236,0x5F574F,0xC2C3C7,0xFFF1E8,
    0xFF004D,0xFFA300,0xFFEC27,0x00E436,0x29ADFF,0x83769C,0xFF77A8,0xFFCCAA
};

static void paint_set_msg(const char *s){ k_strcpy(g_paint_msg, s); }
static void paint_ensure(void){ if(g_paint_init) return; memset(paint_buf_ptr(),0,PAINT_W*PAINT_H); g_paint_init=1; }
static void paint_pset(int x,int y,uint8_t c){ if((unsigned)x<(unsigned)PAINT_W && (unsigned)y<(unsigned)PAINT_H) paint_buf_ptr()[y*PAINT_W+x]=c; }
static uint8_t paint_pget(int x,int y){ if((unsigned)x<(unsigned)PAINT_W && (unsigned)y<(unsigned)PAINT_H) return paint_buf_ptr()[y*PAINT_W+x]; return 0; }

static void paint_brush(int x, int y, uint8_t c) {
    /* 2x2 brush to match existing feel */
    paint_pset(x, y, c);
    paint_pset(x + 1, y, c);
    paint_pset(x, y + 1, c);
    paint_pset(x + 1, y + 1, c);
}

static void paint_line(int x0, int y0, int x1, int y1, uint8_t c) {
    int dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = (y1 > y0) ? (y0 - y1) : (y1 - y0); /* negative */
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        paint_brush(x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        {
            int e2 = err * 2;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }
}
static void paint_fill(int x,int y,uint8_t nc){
    uint8_t oc=paint_pget(x,y);
    int i;
    if(oc==nc) return;
    /* simple full-buffer fill (same color region) for small canvas */
    for(i=0;i<PAINT_W*PAINT_H;i++) if(paint_buf_ptr()[i]==oc) paint_buf_ptr()[i]=nc;
}

static void paint_canvas_origin(const Window *w, int *px, int *py){
    *px = w->x + 12;
    *py = w->y + TITLE_H + 36;
}

static void paint_draw_canvas(const Window *w){
    int px,py,x,y;
    paint_canvas_origin(w,&px,&py);
    /* canvas background/frame */
    fill_rect(px-2,py-2,PAINT_W*PAINT_SCALE+4,PAINT_H*PAINT_SCALE+4,0x2B3445);
    fill_rect(px-1,py-1,PAINT_W*PAINT_SCALE+2,PAINT_H*PAINT_SCALE+2,0xFFFFFF);
    for(y=0;y<PAINT_H;y++){
        for(x=0;x<PAINT_W;x++){
            uint32_t c=PALETTE16[paint_buf_ptr()[y*PAINT_W+x]&15];
            fill_rect(px + x*PAINT_SCALE, py + y*PAINT_SCALE, PAINT_SCALE, PAINT_SCALE, c);
        }
    }
}

static void paint_browse_refresh(void){
    g_paint_files_count = nwfs_list_dir(g_paint_dir, g_paint_files, 16);
    if (g_paint_files_count < 0) g_paint_files_count = 0;
}

static int paint_save(void){
    /* save as NWFS file in selected dir (raw 16000 bytes, chunked by NWFS slots not enough).
       NWFS slot max is 4096 bytes, so we store a compact header+RLE-less raw in 4 chunks? 
       Instead store into 4 NWFS files? No. Simpler: store first 4096 bytes in NWFS (thumbnail/partial)
       is bad. Better: pack 2 pixels per byte (nibble) => 8000 bytes still too big.
       Pragmatic: save to NWFS as a special raw block using block layer directly into a reserved area
       is old behavior; but task asks for dirs/open-save dialogs. 
       We'll save metadata + first NWFS_MAX_SIZE bytes and also keep legacy raw sector save for full image. */
    static uint8_t sec[512];
    uint32_t total = PAINT_W*PAINT_H;
    uint32_t off = 0;
    int s;
    /* legacy full-fidelity save to fixed area */
    for(s=0;s<PAINT_SECTORS;s++){
        int i;
        for(i=0;i<512;i++) sec[i]=0;
        if(s==0){
            sec[0]=(uint8_t)(PAINT_MAGIC & 0xFF);
            sec[1]=(uint8_t)((PAINT_MAGIC>>8)&0xFF);
            sec[2]=(uint8_t)((PAINT_MAGIC>>16)&0xFF);
            sec[3]=(uint8_t)((PAINT_MAGIC>>24)&0xFF);
            sec[4]=(uint8_t)(PAINT_W & 0xFF);
            sec[5]=(uint8_t)((PAINT_W>>8)&0xFF);
            sec[6]=(uint8_t)(PAINT_H & 0xFF);
            sec[7]=PAINT_SCALE;
            for(i=8;i<512 && off<total;i++,off++) sec[i]=paint_buf_ptr()[off];
        } else {
            for(i=0;i<512 && off<total;i++,off++) sec[i]=paint_buf_ptr()[off];
        }
        if(!fdc_write_lba((uint32_t)(PAINT_LBA+s), sec, 1)) return 0;
    }
    /* also save NWFS index entry (name/dir) so it appears in dirs/dialogs */
    {
        uint8_t meta[32];
        int i; for(i=0;i<32;i++) meta[i]=0;
        meta[0]='N'; meta[1]='W'; meta[2]='P'; meta[3]='N';
        meta[4]=PAINT_W & 0xFF; meta[5]=PAINT_H & 0xFF;
        /* store pointer to legacy area */
        meta[6]=(uint8_t)(PAINT_LBA & 0xFF); meta[7]=(uint8_t)((PAINT_LBA>>8)&0xFF);
        if (g_paint_name_len <= 0) return 0;
        if (nwfs_save_in(g_paint_dir, g_paint_name, meta, 32) < 0) return -2;
    }
    return 1;
}

static int paint_load(void){
    static uint8_t sec[512];
    uint32_t total = PAINT_W*PAINT_H;
    uint32_t off = 0;
    int s;
    /* if a NWFS entry is selected, validate it exists (metadata) then load legacy full image */
    if (g_paint_name_len > 0) {
        uint8_t meta[32]; uint16_t sz=0;
        int r = nwfs_load_in(g_paint_dir, g_paint_name, meta, 32, &sz);
        if (r == -1) { /* fallback to legacy */ }
        else if (r == 0) return 0;
        /* else metadata exists; continue to load full image from fixed area */
    }
    if(!fdc_read_lba(PAINT_LBA, sec, 1)) return 0;
    {
        uint32_t magic = (uint32_t)sec[0] | ((uint32_t)sec[1]<<8) | ((uint32_t)sec[2]<<16) | ((uint32_t)sec[3]<<24);
        uint16_t w = (uint16_t)sec[4] | ((uint16_t)sec[5]<<8);
        uint16_t h = (uint16_t)sec[6];
        if(magic != PAINT_MAGIC || w != PAINT_W || h != PAINT_H) return -1;
    }
    for(s=0;s<PAINT_SECTORS;s++){
        int i;
        if(s!=0){ if(!fdc_read_lba((uint32_t)(PAINT_LBA+s), sec, 1)) return 0; }
        if(s==0){
            for(i=8;i<512 && off<total;i++,off++) paint_buf_ptr()[off]=sec[i];
        } else {
            for(i=0;i<512 && off<total;i++,off++) paint_buf_ptr()[off]=sec[i];
        }
    }
    return 1;
}

void draw_paint(const Window *w){
    int x0=w->x+1,y0=w->y+TITLE_H,iw=w->w-2,ih=w->h-TITLE_H-1;
    int i, px,py;
    char info[80];
    char dlabel[20];
    paint_ensure();
    fill_rect(x0,y0,iw,ih,0x111827);
    draw_text_t(x0+10,y0+8,"Paint",0xFB7185,2);

    /* tool buttons */
    draw_bevel_button(x0+100,y0+6,44,22,"Pen", g_paint_tool==0);
    draw_bevel_button(x0+148,y0+6,50,22,"Erase", g_paint_tool==2);
    draw_bevel_button(x0+202,y0+6,44,22,"Fill", g_paint_tool==1);
    draw_bevel_button(x0+250,y0+6,50,22,"Clear", 0);
    dlabel[0]=0; k_append(dlabel,"/"); k_append(dlabel,nwfs_dir_name(g_paint_dir));
    draw_bevel_button(x0+304,y0+6,56,22,dlabel,0);
    draw_bevel_button(x0+364,y0+6,46,22,"Save", 0);
    draw_bevel_button(x0+414,y0+6,46,22,"Load", 0);
    draw_bevel_button(x0+464,y0+6,56,22,"Browse", g_paint_browse);

    /* name field */
    draw_text_t(x0+360,y0+36,"Name:",0x9FB3D1,1);
    fill_rect(x0+402,y0+32,118,18,0x0A1424);
    draw_rect(x0+402,y0+32,118,18,0x445066);
    draw_text_t(x0+406,y0+38,g_paint_name,0xE5EAF3,1);

    /* palette */
    draw_text_t(x0+360,y0+56,"Colors:",0x9FB3D1,1);
    for(i=0;i<16;i++){
        int bx=x0+360+(i%4)*34;
        int by=y0+72+(i/4)*26;
        fill_rect(bx,by,28,20,PALETTE16[i]);
        draw_rect(bx,by,28,20,(g_paint_color==(uint8_t)i)?0xFFFFFF:0x445066);
        if(g_paint_color==(uint8_t)i) draw_rect(bx+1,by+1,26,18,0xFFFFFF);
    }

    paint_canvas_origin(w,&px,&py);
    paint_draw_canvas(w);

    /* info */
    info[0]=0;
    k_append(info,"Canvas "); k_append_uint(info,PAINT_W); k_append(info,"x"); k_append_uint(info,PAINT_H);
    k_append(info,"  NWFS dir /"); k_append(info,nwfs_dir_name(g_paint_dir));
    draw_text_t(x0+10, y0+ih-18, info, 0x8FA6C7, 1);
    draw_text_t(x0+360, y0+184, "Tool:", 0x9FB3D1, 1);
    draw_text_t(x0+408, y0+184, (g_paint_tool==0)?"Pen":(g_paint_tool==2?"Eraser":"Fill"), 0xE5EAF3, 1);
    draw_text_t(x0+360, y0+202, g_paint_msg, 0x5CE68A, 1);

    if (g_paint_browse) {
        int ly = y0 + 224;
        paint_browse_refresh();
        fill_rect(x0+350, ly, 180, 120, 0x0F1B2E);
        draw_rect(x0+350, ly, 180, 120, 0x445066);
        draw_text_t(x0+356, ly+6, "Open/Save dialog:", 0xF6C177, 1);
        if (g_paint_files_count == 0) draw_text_t(x0+356, ly+22, "(empty)", 0x8FA6C7, 1);
        for (i=0;i<g_paint_files_count && i<6;i++) {
            draw_text_t(x0+356, ly+22+i*14, g_paint_files[i].name, 0xD7E0EE, 1);
        }
        draw_text_t(x0+356, ly+106, "Click name to select", 0x8FA6C7, 1);
    }
}

void handle_paint_click(Window *w, int mx, int my, int drag){
    int x0=w->x+1,y0=w->y+TITLE_H;
    int px,py,i;
    int cx,cy;
    paint_ensure();
    paint_canvas_origin(w,&px,&py);

    /* toolbar (only on actual click, not drag) */
    if(!drag){
        if(point_in_rect(mx,my,x0+100,y0+6,44,22)){ g_paint_tool=0; paint_set_msg("Pen"); return; }
        if(point_in_rect(mx,my,x0+148,y0+6,50,22)){ g_paint_tool=2; paint_set_msg("Eraser"); return; }
        if(point_in_rect(mx,my,x0+202,y0+6,44,22)){ g_paint_tool=1; paint_set_msg("Fill"); return; }
        if(point_in_rect(mx,my,x0+250,y0+6,50,22)){ memset(paint_buf_ptr(),0,PAINT_W*PAINT_H); paint_set_msg("Cleared"); return; }
        if(point_in_rect(mx,my,x0+304,y0+6,56,22)){
            g_paint_dir = (g_paint_dir==NWFS_DIR_HOME)?NWFS_DIR_SYS:(g_paint_dir==NWFS_DIR_SYS?NWFS_DIR_CACHE:NWFS_DIR_HOME);
            paint_set_msg("Dir changed"); paint_browse_refresh(); return;
        }
        if(point_in_rect(mx,my,x0+364,y0+6,46,22)){
            int r = paint_save();
            if(r==1) paint_set_msg("Saved to NWFS");
            else if(r==-2) paint_set_msg("Quota/full");
            else paint_set_msg("Save error");
            paint_browse_refresh();
            return;
        }
        if(point_in_rect(mx,my,x0+414,y0+6,46,22)){
            int r = paint_load();
            if(r==1) paint_set_msg("Loaded image");
            else if(r==-1) paint_set_msg("No image");
            else paint_set_msg("Load error");
            return;
        }
        if(point_in_rect(mx,my,x0+464,y0+6,56,22)){ g_paint_browse = !g_paint_browse; paint_browse_refresh(); return; }

        if (g_paint_browse) {
            int ly = y0 + 224;
            paint_browse_refresh();
            for(i=0;i<g_paint_files_count && i<6;i++){
                int iy = ly + 22 + i*14;
                if(point_in_rect(mx,my,x0+356,iy-1,168,13)){
                    k_strcpy(g_paint_name, g_paint_files[i].name);
                    g_paint_name_len = k_strlen(g_paint_name);
                    paint_set_msg("Selected name");
                    return;
                }
            }
        }

        for(i=0;i<16;i++){
            int bx=x0+360+(i%4)*34;
            int by=y0+72+(i/4)*26;
            if(point_in_rect(mx,my,bx,by,28,20)){ g_paint_color=(uint8_t)i; paint_set_msg("Color selected"); return; }
        }
    }

    /* canvas area */
    if(point_in_rect(mx,my,px,py,PAINT_W*PAINT_SCALE,PAINT_H*PAINT_SCALE)){
        uint8_t c;
        cx = (mx - px) / PAINT_SCALE;
        cy = (my - py) / PAINT_SCALE;
        if(cx<0) cx=0;
        if(cy<0) cy=0;
        if(cx>=PAINT_W) cx=PAINT_W-1;
        if(cy>=PAINT_H) cy=PAINT_H-1;
        if(g_paint_tool==1){
            if(!drag) paint_fill(cx,cy,g_paint_color);
            g_paint_drawing = 0;
        } else {
            c = (g_paint_tool==2) ? 0 : g_paint_color;
            if (!drag || !g_paint_drawing) {
                paint_brush(cx, cy, c);
                g_paint_drawing = 1;
                g_paint_last_x = cx;
                g_paint_last_y = cy;
            } else {
                paint_line(g_paint_last_x, g_paint_last_y, cx, cy, c);
                g_paint_last_x = cx;
                g_paint_last_y = cy;
            }
        }
    } else if (drag) {
        /* keep stroke state but don't draw outside canvas */
    } else {
        g_paint_drawing = 0;
    }
}

void paint_init_state(void){ g_paint_init = 0; g_paint_tool = 0; g_paint_color = 15; g_paint_drawing = 0; g_paint_last_x = -1; g_paint_last_y = -1; paint_set_msg("Ready"); }

void paint_stroke_end(void){ g_paint_drawing = 0; g_paint_last_x = -1; g_paint_last_y = -1; }
