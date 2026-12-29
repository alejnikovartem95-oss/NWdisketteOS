#include "browser.h"
#include "nw_ui.h"
#include "nw_video.h"
#include "nw_input.h"
#include "nw_lib.h"
#include "nw_shell.h"
#include "nwfs.h"
#include "net.h"
#include "drivers.h"

#include <stddef.h>
#include <stdint.h>

extern void *memcpy(void *dst, const void *src, size_t n);
extern void *memset(void *dst, int c, size_t n);

#define BR_URL_MAX   128
#define BR_RAW_MAX   16384
#define BR_TEXT_MAX  16384
#define BR_LINE_MAX  128
#define BR_MAX_LINES 512

static char g_br_url[BR_URL_MAX] = "10.0.2.2:8080/index.html";
static char g_br_status[96] = "Ready";
static char g_br_raw[BR_RAW_MAX];
static char g_br_text[BR_TEXT_MAX];
static uint16_t g_br_line_off[BR_MAX_LINES];
static uint16_t g_br_line_len[BR_MAX_LINES];
static int g_br_line_count = 0;
static int g_br_scroll = 0;
static int g_br_focus_url = 1;
static int g_br_url_cursor = 0; /* index in g_br_url */

static int br_strlen(const char *s) { return k_strlen(s); }

static void br_set_status(const char *s)
{
    int i = 0;
    if (!s) s = "";
    while (s[i] && i < (int)sizeof(g_br_status) - 1) { g_br_status[i] = s[i]; i++; }
    g_br_status[i] = 0;
}

static void br_copy(char *dst, int max, const char *src)
{
    int i = 0;
    if (max <= 0) return;
    if (!src) src = "";
    while (src[i] && i < max - 1) { dst[i] = src[i]; i++; }
    dst[i] = 0;
}

static int br_starts_with_nocase(const char *s, const char *p)
{
    while (*p) {
        char a = *s;
        char b = *p;
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b) return 0;
        s++; p++;
    }
    return 1;
}

static void br_parse_url(const char *url, char *host_ip, int host_max, uint16_t *port, char *path, int path_max)
{
    const char *p = url;
    const char *host_start;
    const char *host_end;
    const char *port_start = 0;
    const char *path_start = 0;
    int i;

    br_copy(host_ip, host_max, "10.0.2.2");
    *port = 80;
    br_copy(path, path_max, "/");

    if (!p) return;
    while (*p == ' ') p++;
    if (br_starts_with_nocase(p, "http://")) p += 7;

    host_start = p;
    while (*p && *p != ':' && *p != '/' && *p != ' ') p++;
    host_end = p;

    if (*p == ':') {
        port_start = p + 1;
        p++;
        while (*p >= '0' && *p <= '9') p++;
    }
    if (*p == '/') path_start = p;
    else if (*p == 0 || *p == ' ') path_start = "/";

    /* host */
    i = 0;
    while (host_start < host_end && i < host_max - 1) host_ip[i++] = *host_start++;
    if (i == 0) br_copy(host_ip, host_max, "10.0.2.2");
    else host_ip[i] = 0;

    /* port */
    if (port_start) {
        uint32_t v = 0;
        const char *q = port_start;
        while (*q >= '0' && *q <= '9') { v = v * 10 + (uint32_t)(*q - '0'); q++; if (v > 65535) { v = 65535; break; } }
        if (v > 0 && v <= 65535) *port = (uint16_t)v;
    }

    /* path */
    if (path_start && *path_start == '/') br_copy(path, path_max, path_start);
    else br_copy(path, path_max, "/");
}

static void br_add_line(const char *start, int len)
{
    uint16_t off;
    if (g_br_line_count >= BR_MAX_LINES) return;
    if (len < 0) len = 0;
    if (len > BR_LINE_MAX) len = BR_LINE_MAX;
    off = (uint16_t)g_br_line_count * (uint16_t)(BR_LINE_MAX + 1);
    if ((int)off + len + 1 > BR_TEXT_MAX) return;
    memcpy(g_br_text + off, start, (size_t)len);
    g_br_text[off + len] = 0;
    g_br_line_off[g_br_line_count] = off;
    g_br_line_len[g_br_line_count] = (uint16_t)len;
    g_br_line_count++;
}

static void br_build_lines_from_text(const char *text, int len)
{
    int i = 0;
    char line[BR_LINE_MAX + 1];
    int llen = 0;

    g_br_line_count = 0;
    memset(g_br_text, 0, sizeof(g_br_text));
    if (!text || len <= 0) {
        br_add_line("(empty page)", 12);
        return;
    }

    while (i < len) {
        char c = text[i++];
        if (c == '\r') continue;
        if (c == '\n') {
            line[llen] = 0;
            br_add_line(line, llen);
            llen = 0;
            continue;
        }
        if (c == '\t') c = ' ';
        if ((unsigned char)c < 32 && c != 0) c = ' ';
        if (llen < BR_LINE_MAX) line[llen++] = c;
        if (llen >= BR_LINE_MAX) {
            line[llen] = 0;
            br_add_line(line, llen);
            llen = 0;
        }
    }
    if (llen > 0) {
        line[llen] = 0;
        br_add_line(line, llen);
    }
    if (g_br_line_count == 0) br_add_line("(empty page)", 12);
}

static int br_is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

static void br_strip_html(const char *in, int in_len, char *out, int out_max)
{
    int i = 0, o = 0;
    int in_tag = 0;
    int last_was_space = 0;
    int last_was_nl = 1;
    char tag[16];
    int tag_len = 0;

    if (out_max <= 0) return;
    out[0] = 0;
    if (!in || in_len <= 0) return;

    while (i < in_len && o < out_max - 1) {
        char c = in[i++];

        if (in_tag) {
            if (c == '>') {
                int is_br = 0;
                int is_p = 0;
                int is_h = 0;
                int is_block = 0;
                int j = 0;
                /* normalize tag name */
                while (j < tag_len && (tag[j] == ' ' || tag[j] == '\t' || tag[j] == '\r' || tag[j] == '\n')) j++;
                {
                    int k = 0;
                    char tname[16];
                    int tn = 0;
                    int closing = 0;
                    k = j;
                    if (k < tag_len && tag[k] == '/') { closing = 1; k++; }
                    while (k < tag_len && tn < 15) {
                        char tc = tag[k];
                        if (tc == ' ' || tc == '\t' || tc == '\r' || tc == '\n' || tc == '/') break;
                        if (tc >= 'A' && tc <= 'Z') tc = (char)(tc + 32);
                        tname[tn++] = tc;
                        k++;
                    }
                    tname[tn] = 0;
                    if (tn == 2 && tname[0] == 'b' && tname[1] == 'r') is_br = 1;
                    if (tn == 1 && tname[0] == 'p') is_p = 1;
                    if (tn == 2 && tname[0] == 'h' && (tname[1] == '1' || tname[1] == '2' || tname[1] == '3')) is_h = 1;
                    if (tn == 2 && tname[0] == 'l' && tname[1] == 'i') is_block = 1;
                    if (tn == 3 && tname[0] == 'd' && tname[1] == 'i' && tname[2] == 'v') is_block = 1;
                    if (tn == 2 && tname[0] == 't' && tname[1] == 'r') is_block = 1;
                    /* skip script/style content crudely */
                    (void)closing;
                }
                if (is_br) {
                    if (o < out_max - 1) { out[o++] = '\n'; last_was_nl = 1; last_was_space = 0; }
                } else if (is_p || is_h || is_block) {
                    if (!last_was_nl && o < out_max - 1) { out[o++] = '\n'; }
                    if (!last_was_nl && o < out_max - 1) { out[o++] = '\n'; last_was_nl = 1; last_was_space = 0; }
                }
                in_tag = 0;
                tag_len = 0;
            } else {
                if (tag_len < (int)sizeof(tag) - 1) tag[tag_len++] = c;
            }
            continue;
        }

        if (c == '<') {
            in_tag = 1;
            tag_len = 0;
            continue;
        }

        if (c == '&') {
            /* basic entities */
            char ent[16];
            int en = 0;
            int j = i;
            while (j < in_len && en < 15 && in[j] != ';' && !br_is_space(in[j]) && in[j] != '<' && (j - i) < 10) {
                ent[en++] = in[j++];
            }
            ent[en] = 0;
            if (j < in_len && in[j] == ';') {
                char rep = 0;
                if (ent[0] == 'n' && ent[1] == 'b' && ent[2] == 's' && ent[3] == 'p' && ent[4] == 0) rep = ' ';
                else if (ent[0] == 'a' && ent[1] == 'm' && ent[2] == 'p' && ent[3] == 0) rep = '&';
                else if (ent[0] == 'l' && ent[1] == 't' && ent[2] == 0) rep = '<';
                else if (ent[0] == 'g' && ent[1] == 't' && ent[2] == 0) rep = '>';
                else if (ent[0] == 'q' && ent[1] == 'u' && ent[2] == 'o' && ent[3] == 't' && ent[4] == 0) rep = '"';
                if (rep) { c = rep; i = j + 1; }
            }
        }

        if (c == '\r') continue;
        if (c == '\n' || c == '\t' || c == ' ') {
            if (!last_was_space && !last_was_nl && o < out_max - 1) {
                out[o++] = ' ';
                last_was_space = 1;
            }
            continue;
        }

        if ((unsigned char)c < 32) continue;
        out[o++] = c;
        last_was_space = 0;
        last_was_nl = 0;
    }
    out[o] = 0;
}

static const char *br_find_body(const char *buf, int len)
{
    int i;
    /* find \r\n\r\n */
    for (i = 0; i + 3 < len; i++) {
        if (buf[i] == '\r' && buf[i + 1] == '\n' && buf[i + 2] == '\r' && buf[i + 3] == '\n')
            return buf + i + 4;
    }
    /* fallback \n\n */
    for (i = 0; i + 1 < len; i++) {
        if (buf[i] == '\n' && buf[i + 1] == '\n')
            return buf + i + 2;
    }
    return buf;
}

static void br_save_cache(const char *data, int len)
{
    uint16_t sz;
    if (!data || len <= 0) return;
    sz = (uint16_t)len;
    if (len > NWFS_MAX_SIZE) sz = (uint16_t)NWFS_MAX_SIZE;
    /* Save as /cache/last.htm */
    (void)nwfs_save_in(NWFS_DIR_CACHE, "last.htm", data, sz);
}

static int br_load_cache(void)
{
    uint16_t sz = 0;
    int r;
    memset(g_br_raw, 0, sizeof(g_br_raw));
    r = nwfs_load_in(NWFS_DIR_CACHE, "last.htm", g_br_raw, (uint16_t)(sizeof(g_br_raw) - 1), &sz);
    if (r != 1) return -1;
    g_br_raw[sz] = 0;
    return (int)sz;
}

static void br_render_from_raw(const char *raw, int raw_len, int is_http)
{
    const char *body = raw;
    int body_len = raw_len;
    static char stripped[BR_TEXT_MAX];

    if (!raw || raw_len <= 0) {
        br_build_lines_from_text("(no data)", 9);
        return;
    }

    if (is_http) {
        body = br_find_body(raw, raw_len);
        body_len = (int)(raw_len - (body - raw));
        if (body_len < 0) body_len = 0;
    }

    memset(stripped, 0, sizeof(stripped));
    br_strip_html(body, body_len, stripped, (int)sizeof(stripped) - 1);
    br_build_lines_from_text(stripped, br_strlen(stripped));
    g_br_scroll = 0;
}

static void br_load_url(void)
{
    char host[64];
    char path[128];
    uint16_t port = 80;
    int n;

    br_parse_url(g_br_url, host, sizeof(host), &port, path, sizeof(path));

    {
        char msg[96];
        br_copy(msg, sizeof(msg), "Loading ");
        /* append host */
        {
            int l = br_strlen(msg);
            int i = 0;
            while (host[i] && l < (int)sizeof(msg) - 1) msg[l++] = host[i++];
            msg[l] = 0;
        }
        br_copy(g_br_status, sizeof(g_br_status), msg);
    }

    memset(g_br_raw, 0, sizeof(g_br_raw));
    n = http_get(host, port, path, g_br_raw, (int)sizeof(g_br_raw) - 1);
    if (n < 0) {
        br_set_status("Connection timeout / HTTP error");
        br_build_lines_from_text("Failed to load page (connection timeout / HTTP error).\n"
                                 "Check that QEMU user networking is active and host serves:\n"
                                 "  10.0.2.2:8080/index.html or /ROADMAP.md\n"
                                 "Try: python3 -m http.server 8080 --bind 127.0.0.1",
                                 240);
        g_br_scroll = 0;
        return;
    }

    g_br_raw[n] = 0;
    if (n == 0) {
        br_set_status("HTTP error: empty response");
        br_build_lines_from_text("Server connected but returned an empty response.", 49);
        g_br_scroll = 0;
        return;
    }

    /* Save last loaded page to /cache/last.htm (truncate to NWFS max) */
    {
        const char *body = br_find_body(g_br_raw, n);
        int body_len = (int)(n - (body - g_br_raw));
        if (body_len < 0) body_len = 0;
        br_save_cache(body, body_len);
    }

    br_render_from_raw(g_br_raw, n, 1);

    {
        char msg[96];
        int l = 0;
        const char *pfx = "Loaded bytes: ";
        while (*pfx && l < (int)sizeof(msg) - 1) msg[l++] = *pfx++;
        /* append number */
        {
            char num[16];
            int i = 0, j;
            unsigned int v = (unsigned int)n;
            if (v == 0) num[i++] = '0';
            else {
                char tmp[16];
                int t = 0;
                while (v > 0 && t < 15) { tmp[t++] = (char)('0' + (v % 10)); v /= 10; }
                while (t > 0) num[i++] = tmp[--t];
            }
            num[i] = 0;
            for (j = 0; num[j] && l < (int)sizeof(msg) - 1; j++) msg[l++] = num[j];
        }
        msg[l] = 0;
        br_set_status(msg);
    }
}

static void br_load_cache_view(void)
{
    int n = br_load_cache();
    if (n < 0) {
        br_set_status("Cache empty (/cache/last.htm)");
        br_build_lines_from_text("No cached page found.\nPress Go to load a page first.", 55);
        g_br_scroll = 0;
        return;
    }
    br_render_from_raw(g_br_raw, n, 0);
    br_set_status("Loaded from cache: /cache/last.htm");
}

void browser_open(void)
{
    br_copy(g_br_url, sizeof(g_br_url), "10.0.2.2:8080/index.html");
    g_br_url_cursor = br_strlen(g_br_url);
    g_br_focus_url = 1;
    g_br_scroll = 0;
    g_br_line_count = 0;
    memset(g_br_raw, 0, sizeof(g_br_raw));
    memset(g_br_text, 0, sizeof(g_br_text));
    br_set_status("Enter URL and press Go (or Enter)");
    br_build_lines_from_text("NWBrowser - lightweight HTTP browser\n\n"
                             "Default: 10.0.2.2:8080/index.html\n"
                             "Use Go to load a page, or Cache for offline view.\n"
                             "Saved page cache: /cache/last.htm (NWFS)", 190);
}

static void br_draw_url_bar(const Window *w, int x0, int y0, int iw)
{
    int url_x = x0 + 8;
    int url_y = y0 + 8;
    int url_w = iw - 8 - 70 - 70 - 12;
    int go_x;
    int cache_x;
    char buf[BR_URL_MAX];
    int max_chars;
    int len;
    int start = 0;

    if (url_w < 120) url_w = 120;
    go_x = url_x + url_w + 6;
    cache_x = go_x + 64;

    fill_rect(x0, y0, iw, 34, 0x1E293B);
    draw_text_t(url_x, y0 - 0 + 10, "", 0x000000, 1); /* no-op spacing safety */

    fill_rect(url_x, url_y, url_w, 20, g_br_focus_url ? 0xFFFFFF : 0xF1F5F9);
    draw_rect(url_x, url_y, url_w, 20, g_br_focus_url ? 0x38BDF8 : 0x64748B);

    max_chars = (url_w - 8) / 8;
    if (max_chars < 8) max_chars = 8;
    len = br_strlen(g_br_url);
    if (g_br_url_cursor < 0) g_br_url_cursor = 0;
    if (g_br_url_cursor > len) g_br_url_cursor = len;
    if (g_br_url_cursor > max_chars - 1) start = g_br_url_cursor - (max_chars - 1);
    if (start < 0) start = 0;

    {
        int i = 0;
        while (i < max_chars && g_br_url[start + i]) { buf[i] = g_br_url[start + i]; i++; }
        buf[i] = 0;
    }
    draw_text_t(url_x + 4, url_y + 6, buf, 0x0F172A, 1);

    if (g_br_focus_url) {
        int cx = g_br_url_cursor - start;
        if (cx < 0) cx = 0;
        if (cx > max_chars) cx = max_chars;
        fill_rect(url_x + 4 + cx * 8, url_y + 4, 1, 12, 0x0F172A);
    }

    draw_button(go_x, url_y, 58, 20, "Go", 0x2563EB, 0x60A5FA, 0xFFFFFF);
    draw_button(cache_x, url_y, 64, 20, "Cache", 0x334155, 0x94A3B8, 0xFFFFFF);
}

void draw_browser(const Window *w)
{
    int x0 = w->x + 1;
    int y0 = w->y + TITLE_H;
    int iw = w->w - 2;
    int ih = w->h - TITLE_H - 1;
    int content_y;
    int content_h;
    int max_lines;
    int i;
    int y;

    if (iw <= 0 || ih <= 0) return;

    fill_rect(x0, y0, iw, ih, 0x0F1B2E);
    br_draw_url_bar(w, x0, y0, iw);

    /* status */
    fill_rect(x0, y0 + 34, iw, 18, 0x111827);
    draw_text_t(x0 + 8, y0 + 39, g_br_status, 0x93C5FD, 1);

    content_y = y0 + 56;
    content_h = ih - 56 - 18;
    if (content_h < 16) content_h = 16;

    fill_rect(x0 + 4, content_y - 2, iw - 8, content_h + 4, 0x0B1220);
    draw_rect(x0 + 4, content_y - 2, iw - 8, content_h + 4, 0x334155);

    max_lines = content_h / 10;
    if (max_lines < 1) max_lines = 1;
    if (g_br_scroll < 0) g_br_scroll = 0;
    if (g_br_scroll > g_br_line_count - 1) g_br_scroll = g_br_line_count - 1;
    if (g_br_scroll < 0) g_br_scroll = 0;

    y = content_y;
    for (i = 0; i < max_lines && (g_br_scroll + i) < g_br_line_count; i++) {
        int idx = g_br_scroll + i;
        const char *line = g_br_text + g_br_line_off[idx];
        /* simple heading highlight: lines that are short and were separated are just text; we can't detect tags now.
           But we keep rendering readable text as requested. */
        draw_text_t(x0 + 10, y, line, 0xD7E0EE, 1);
        y += 10;
    }

    /* bottom help */
    fill_rect(x0, y0 + ih - 16, iw, 16, 0x111827);
    draw_text_t(x0 + 8, y0 + ih - 12, "Enter=Go  Up/Down=Scroll  Cache=offline", 0x8FA6C7, 1);

    /* scrollbar indicator */
    if (g_br_line_count > max_lines) {
        int bar_h = content_h;
        int thumb_h = bar_h * max_lines / g_br_line_count;
        int thumb_y;
        if (thumb_h < 10) thumb_h = 10;
        thumb_y = content_y + (bar_h - thumb_h) * g_br_scroll / (g_br_line_count - max_lines);
        fill_rect(x0 + iw - 10, content_y, 4, bar_h, 0x1E293B);
        fill_rect(x0 + iw - 10, thumb_y, 4, thumb_h, 0x64748B);
    }
}

static int br_hit_url(const Window *w, int mx, int my)
{
    int x0 = w->x + 1;
    int y0 = w->y + TITLE_H;
    int iw = w->w - 2;
    int url_x = x0 + 8;
    int url_y = y0 + 8;
    int url_w = iw - 8 - 70 - 70 - 12;
    if (url_w < 120) url_w = 120;
    return point_in_rect(mx, my, url_x, url_y, url_w, 20);
}

static int br_hit_go(const Window *w, int mx, int my)
{
    int x0 = w->x + 1;
    int y0 = w->y + TITLE_H;
    int iw = w->w - 2;
    int url_x = x0 + 8;
    int url_y = y0 + 8;
    int url_w = iw - 8 - 70 - 70 - 12;
    int go_x;
    if (url_w < 120) url_w = 120;
    go_x = url_x + url_w + 6;
    return point_in_rect(mx, my, go_x, url_y, 58, 20);
}

static int br_hit_cache(const Window *w, int mx, int my)
{
    int x0 = w->x + 1;
    int y0 = w->y + TITLE_H;
    int iw = w->w - 2;
    int url_x = x0 + 8;
    int url_y = y0 + 8;
    int url_w = iw - 8 - 70 - 70 - 12;
    int go_x;
    int cache_x;
    if (url_w < 120) url_w = 120;
    go_x = url_x + url_w + 6;
    cache_x = go_x + 64;
    return point_in_rect(mx, my, cache_x, url_y, 64, 20);
}

void handle_browser_click(Window *w, int mx, int my)
{
    if (!w) return;
    if (br_hit_go(w, mx, my)) {
        g_br_focus_url = 0;
        br_load_url();
        return;
    }
    if (br_hit_cache(w, mx, my)) {
        g_br_focus_url = 0;
        br_load_cache_view();
        return;
    }
    if (br_hit_url(w, mx, my)) {
        g_br_focus_url = 1;
        g_br_url_cursor = br_strlen(g_br_url);
        return;
    }
    g_br_focus_url = 0;
}

int handle_browser_key(int key, char ch)
{
    char c = key_to_char(key, ch);

    if (g_br_focus_url) {
        if (key == KEY_BACKSPACE) {
            int len = br_strlen(g_br_url);
            if (g_br_url_cursor > 0 && len > 0) {
                int i;
                for (i = g_br_url_cursor - 1; i < len; i++) g_br_url[i] = g_br_url[i + 1];
                g_br_url_cursor--;
            }
            return 1;
        }
        if (key == KEY_ENTER) {
            g_br_focus_url = 0;
            br_load_url();
            return 1;
        }
        if (key == KEY_LEFT) {
            if (g_br_url_cursor > 0) g_br_url_cursor--;
            return 1;
        }
        if (key == KEY_RIGHT) {
            int len = br_strlen(g_br_url);
            if (g_br_url_cursor < len) g_br_url_cursor++;
            return 1;
        }
        if (key == KEY_HOME) { g_br_url_cursor = 0; return 1; }
        if (key == KEY_END) { g_br_url_cursor = br_strlen(g_br_url); return 1; }
        if (c >= 32 && c <= 126) {
            int len = br_strlen(g_br_url);
            if (len < BR_URL_MAX - 1) {
                int i;
                for (i = len; i >= g_br_url_cursor; i--) g_br_url[i + 1] = g_br_url[i];
                g_br_url[g_br_url_cursor] = c;
                g_br_url_cursor++;
            }
            return 1;
        }
        return 0;
    }

    if (key == KEY_ENTER) { br_load_url(); return 1; }
    if (key == KEY_UP) { if (g_br_scroll > 0) g_br_scroll--; return 1; }
    if (key == KEY_DOWN) { if (g_br_scroll < g_br_line_count - 1) g_br_scroll++; return 1; }
    if (key == KEY_PGUP) { g_br_scroll -= 10; if (g_br_scroll < 0) g_br_scroll = 0; return 1; }
    if (key == KEY_PGDN) { g_br_scroll += 10; if (g_br_scroll > g_br_line_count - 1) g_br_scroll = g_br_line_count - 1; if (g_br_scroll < 0) g_br_scroll = 0; return 1; }
    if (key == KEY_HOME) { g_br_scroll = 0; return 1; }
    if (key == KEY_END) { g_br_scroll = g_br_line_count - 1; if (g_br_scroll < 0) g_br_scroll = 0; return 1; }
    return 0;
}
