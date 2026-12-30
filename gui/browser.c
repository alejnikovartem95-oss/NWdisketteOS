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

#define BR_URL_MAX      128
#define BR_RAW_MAX      16384
#define BR_TEXT_MAX     16384
#define BR_LINE_MAX     128
#define BR_MAX_LINES    512
#define BR_MAX_LINKS    64
#define BR_HISTORY_MAX  8
#define BR_BOOKMARK_COUNT 4

#define BR_NAV_W        21
#define BR_NAV_GAP      2
#define BR_BAR_Y        5
#define BR_BAR_H        20
#define BR_TOP_BOOKMARK 30
#define BR_TOP_STATUS   50
#define BR_TOP_CONTENT  68

typedef struct {
    char url[BR_URL_MAX];
    uint16_t line;
    uint16_t col;
    uint16_t len;
} BrLink;

static char g_br_url[BR_URL_MAX] = "10.0.2.2:8080/index.html";
static char g_br_status[96] = "Ready";
static char g_br_raw[BR_RAW_MAX];
static char g_br_text[BR_TEXT_MAX];
static uint16_t g_br_line_off[BR_MAX_LINES];
static uint16_t g_br_line_len[BR_MAX_LINES];
static uint8_t g_br_line_style[BR_MAX_LINES];
static int g_br_line_count = 0;
static BrLink g_br_links[BR_MAX_LINKS];
static int g_br_link_count = 0;
static char g_br_history[BR_HISTORY_MAX][BR_URL_MAX];
static int g_br_hist_count = 0;
static int g_br_hist_pos = -1;
static int g_br_scroll = 0;
static int g_br_focus_url = 1;
static int g_br_url_cursor = 0; /* index in g_br_url */

static const char *const g_br_bm_label[BR_BOOKMARK_COUNT] = {
    "Home", "Roadmap", "Features", "README"
};
static const char *const g_br_bm_url[BR_BOOKMARK_COUNT] = {
    "10.0.2.2:8080/index.html",
    "10.0.2.2:8080/ROADMAP.md",
    "10.0.2.2:8080/FEATURES.md",
    "10.0.2.2:8080/README.md"
};

static int br_strlen(const char *s) { return k_strlen(s); }

static int br_streq(const char *a, const char *b)
{
    while (*a && *b) { if (*a != *b) return 0; a++; b++; }
    return *a == *b;
}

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

/* Append up to `len` bytes from src to dst at position *pos, keeping NUL. */
static void br_append_n(char *dst, int max, int *pos, const char *src, int len)
{
    int i = 0;
    while (i < len && src[i] && *pos < max - 1) { dst[(*pos)++] = src[i++]; }
    if (max > 0) dst[*pos] = 0;
}

static void br_append(char *dst, int max, int *pos, const char *src)
{
    if (src) br_append_n(dst, max, pos, src, br_strlen(src));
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

/* Resolve an href against the current page URL (basic absolute/root/relative). */
static void br_resolve_url(const char *base, const char *href, char *out, int out_max)
{
    const char *p;
    int pos = 0;

    if (out_max <= 0) return;
    out[0] = 0;
    if (!href) href = "";
    while (*href == ' ' || *href == '\t') href++;
    if (!*href) { br_copy(out, out_max, base); return; }
    if (br_starts_with_nocase(href, "http://")) { br_copy(out, out_max, href); return; }
    if (*href == '#') { br_copy(out, out_max, base); return; }

    /* Treat host:port/... or scheme:... as absolute. */
    for (p = href; *p && *p != '/'; p++) {
        if (*p == ':') { br_copy(out, out_max, href); return; }
    }

    p = base ? base : "";
    if (br_starts_with_nocase(p, "http://")) p += 7;
    {
        const char *slash = 0;
        const char *q = p;
        while (*q) { if (*q == '/') { slash = q; break; } q++; }
        if (*href == '/') {
            int plen = slash ? (int)(slash - base) : (int)br_strlen(base);
            br_append_n(out, out_max, &pos, base, plen);
            br_append(out, out_max, &pos, href);
        } else {
            const char *last = 0;
            q = base ? base : "";
            while (*q) { if (*q == '/') last = q; q++; }
            if (last) br_append_n(out, out_max, &pos, base, (int)(last - base) + 1);
            else {
                br_append(out, out_max, &pos, base);
                if (pos > 0 && out[pos - 1] != '/') br_append(out, out_max, &pos, "/");
            }
            br_append(out, out_max, &pos, href);
        }
    }
    out[pos] = 0;
}

/* ---- Document storage (flat text + small per-line/link metadata) ---- */
static void br_reset_doc(void)
{
    g_br_line_count = 0;
    g_br_link_count = 0;
    memset(g_br_text, 0, sizeof(g_br_text));
}

static void br_add_line_styled(const char *start, int len, uint8_t style)
{
    uint16_t off;
    if (g_br_line_count >= BR_MAX_LINES) return;
    if (len < 0) len = 0;
    if (len > BR_LINE_MAX) len = BR_LINE_MAX;
    off = (uint16_t)((uint32_t)g_br_line_count * (uint32_t)(BR_LINE_MAX + 1));
    if ((int)off + len + 1 > BR_TEXT_MAX) return;
    memcpy(g_br_text + off, start, (size_t)len);
    g_br_text[off + len] = 0;
    g_br_line_off[g_br_line_count] = off;
    g_br_line_len[g_br_line_count] = (uint16_t)len;
    g_br_line_style[g_br_line_count] = style;
    g_br_line_count++;
}

typedef struct {
    char line[BR_LINE_MAX + 1];
    int llen;
    uint8_t style;
    int active;
    char aurl[BR_URL_MAX];
    int arec;
} BrCtx;

static void br_flush_line(BrCtx *c)
{
    if (c->llen > 0) {
        br_add_line_styled(c->line, c->llen, c->style);
        c->llen = 0;
    }
    if (c->arec >= 0) c->arec = -1;
}

static void br_break(BrCtx *c, int blank)
{
    br_flush_line(c);
    if (blank && g_br_line_count > 0 && g_br_line_len[g_br_line_count - 1] != 0)
        br_add_line_styled("", 0, 0);
}

static void br_emit_char(BrCtx *c, char ch)
{
    if (c->llen >= BR_LINE_MAX) br_flush_line(c);
    if (c->active && c->arec == -1) {
        if (g_br_link_count < BR_MAX_LINKS) {
            int idx = g_br_link_count++;
            br_copy(g_br_links[idx].url, BR_URL_MAX, c->aurl);
            g_br_links[idx].line = (uint16_t)g_br_line_count;
            g_br_links[idx].col = (uint16_t)c->llen;
            g_br_links[idx].len = 0;
            c->arec = idx;
        } else {
            c->arec = -2;
        }
    }
    c->line[c->llen++] = ch;
    if (c->active && c->arec >= 0) g_br_links[c->arec].len++;
}

static void br_build_lines_from_text(const char *text, int len)
{
    int i = 0;
    char line[BR_LINE_MAX + 1];
    int llen = 0;

    br_reset_doc();
    if (!text || len <= 0) {
        br_add_line_styled("(empty page)", 12, 0);
        return;
    }

    while (i < len) {
        char c = text[i++];
        if (c == '\r') continue;
        if (c == '\n') {
            line[llen] = 0;
            br_add_line_styled(line, llen, 0);
            llen = 0;
            continue;
        }
        if (c == '\t') c = ' ';
        if ((unsigned char)c < 32) c = ' ';
        if (llen < BR_LINE_MAX) line[llen++] = c;
        if (llen >= BR_LINE_MAX) {
            line[llen] = 0;
            br_add_line_styled(line, llen, 0);
            llen = 0;
        }
    }
    if (llen > 0) {
        line[llen] = 0;
        br_add_line_styled(line, llen, 0);
    }
    if (g_br_line_count == 0) br_add_line_styled("(empty page)", 12, 0);
}

static int br_is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

static char br_tolower(char c)
{
    if (c >= 'A' && c <= 'Z') return (char)(c + 32);
    return c;
}

/* Find href="..." in a tag body (without <>). */
static int br_find_href(const char *tag, int taglen, char *out, int out_max)
{
    int i = 0;
    if (out_max <= 0) return 0;
    out[0] = 0;
    while (i < taglen) {
        int start;
        char name[12];
        int nl = 0;
        while (i < taglen && (br_is_space(tag[i]) || tag[i] == '/')) i++;
        start = i;
        while (i < taglen && tag[i] != '=' && !br_is_space(tag[i]) && tag[i] != '/') i++;
        while (start < i && nl < (int)sizeof(name) - 1) name[nl++] = br_tolower(tag[start++]);
        name[nl] = 0;
        while (i < taglen && br_is_space(tag[i])) i++;
        if (i < taglen && tag[i] == '=') {
            int o = 0;
            char quote = 0;
            i++;
            while (i < taglen && br_is_space(tag[i])) i++;
            if (i < taglen && (tag[i] == '"' || tag[i] == '\'')) { quote = tag[i++]; }
            if (nl == 4 && name[0] == 'h' && name[1] == 'r' && name[2] == 'e' && name[3] == 'f') {
                while (i < taglen) {
                    char c = tag[i];
                    if (quote) { if (c == quote) break; }
                    else if (br_is_space(c) || c == '>') break;
                    if (o < out_max - 1) out[o++] = c;
                    i++;
                }
                out[o] = 0;
                return o > 0;
            }
            /* skip value */
            while (i < taglen) {
                char c = tag[i];
                if (quote) { if (c == quote) { i++; break; } }
                else if (br_is_space(c) || c == '>') break;
                i++;
            }
        } else if (i == start) {
            i++;
        }
    }
    return 0;
}

static void br_handle_tag(BrCtx *c, const char *tag, int taglen)
{
    int p = 0, closing = 0, tn = 0;
    char tname[16];
    char href[BR_URL_MAX];
    char resolved[BR_URL_MAX];

    while (p < taglen && br_is_space(tag[p])) p++;
    if (p < taglen && tag[p] == '/') { closing = 1; p++; }
    while (p < taglen && tn < 15) {
        char tc = tag[p];
        if (br_is_space(tc) || tc == '/' || tc == '>') break;
        tname[tn++] = br_tolower(tc);
        p++;
    }
    tname[tn] = 0;

    if (tn == 2 && tname[0] == 'b' && tname[1] == 'r') {
        br_flush_line(c);
        return;
    }
    if (tn == 1 && tname[0] == 'p') {
        c->style = 0;
        br_break(c, 1);
        return;
    }
    if (tn == 2 && tname[0] == 'h' && tname[1] >= '1' && tname[1] <= '3') {
        if (closing) {
            br_break(c, 1);
            c->style = 0;
        } else {
            br_break(c, 1);
            c->style = (uint8_t)(tname[1] - '0');
        }
        return;
    }
    if ((tn == 2 && tname[0] == 'l' && tname[1] == 'i') ||
        (tn == 3 && tname[0] == 'd' && tname[1] == 'i' && tname[2] == 'v') ||
        (tn == 2 && tname[0] == 't' && tname[1] == 'r')) {
        br_flush_line(c);
        return;
    }
    if (tn == 1 && tname[0] == 'a') {
        if (closing) {
            c->active = 0;
            c->arec = -1;
        } else if (br_find_href(tag, taglen, href, sizeof(href))) {
            br_resolve_url(g_br_url, href, resolved, sizeof(resolved));
            br_copy(c->aurl, sizeof(c->aurl), resolved);
            c->active = 1;
            c->arec = -1;
        } else {
            c->active = 0;
            c->arec = -1;
        }
        return;
    }
}

/* Streaming parser: walks HTML once and emits lines directly (no stripped buffer). */
static void br_parse_html(const char *in, int in_len)
{
    BrCtx c;
    int i = 0;

    memset(&c, 0, sizeof(c));
    c.arec = -1;
    br_reset_doc();
    if (!in || in_len <= 0) {
        br_add_line_styled("(empty page)", 12, 0);
        return;
    }

    while (i < in_len) {
        char ch = in[i++];

        if (ch == '<') {
            char tag[192];
            int tl = 0;
            if (i < in_len && (in[i] == '!' || in[i] == '?')) {
                while (i < in_len && in[i] != '>') i++;
                if (i < in_len) i++;
                continue;
            }
            while (i < in_len && in[i] != '>') {
                if (tl < (int)sizeof(tag) - 1) tag[tl++] = in[i];
                i++;
            }
            if (i < in_len && in[i] == '>') i++;
            tag[tl] = 0;
            br_handle_tag(&c, tag, tl);
            continue;
        }

        if (ch == '\r') continue;

        if (ch == '&') {
            char ent[16];
            int en = 0;
            int j = i;
            while (j < in_len && en < 15 && in[j] != ';' && in[j] != '<' &&
                   !br_is_space(in[j]) && (j - i) < 10) {
                ent[en++] = in[j++];
            }
            ent[en] = 0;
            if (j < in_len && in[j] == ';') {
                char rep = 0;
                if (br_streq(ent, "nbsp")) rep = ' ';
                else if (br_streq(ent, "amp")) rep = '&';
                else if (br_streq(ent, "lt")) rep = '<';
                else if (br_streq(ent, "gt")) rep = '>';
                else if (br_streq(ent, "quot")) rep = '"';
                if (rep) { ch = rep; i = j + 1; }
            }
        }

        if (ch == '\n' || ch == '\t' || ch == ' ') {
            if (c.llen > 0 && c.line[c.llen - 1] != ' ') br_emit_char(&c, ' ');
            continue;
        }
        if ((unsigned char)ch < 32) continue;
        br_emit_char(&c, ch);
    }
    br_flush_line(&c);
    if (g_br_line_count == 0) br_add_line_styled("(empty page)", 12, 0);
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

    if (!raw || raw_len <= 0) {
        br_build_lines_from_text("(no data)", 9);
        return;
    }

    if (is_http) {
        body = br_find_body(raw, raw_len);
        body_len = (int)(raw_len - (body - raw));
        if (body_len < 0) body_len = 0;
    }

    br_parse_html(body, body_len);
    g_br_scroll = 0;
}

static void br_hist_push(const char *url)
{
    int i;
    if (!url || !*url) return;
    if (g_br_hist_count > 0 && g_br_hist_pos >= 0 && g_br_hist_pos < g_br_hist_count &&
        br_streq(g_br_history[g_br_hist_pos], url)) {
        return;
    }
    if (g_br_hist_pos < g_br_hist_count - 1) g_br_hist_count = g_br_hist_pos + 1;
    if (g_br_hist_count < BR_HISTORY_MAX) {
        if (g_br_hist_count < 0) g_br_hist_count = 0;
        br_copy(g_br_history[g_br_hist_count], BR_URL_MAX, url);
        g_br_hist_count++;
        g_br_hist_pos = g_br_hist_count - 1;
    } else {
        for (i = 0; i < BR_HISTORY_MAX - 1; i++)
            br_copy(g_br_history[i], BR_URL_MAX, g_br_history[i + 1]);
        br_copy(g_br_history[BR_HISTORY_MAX - 1], BR_URL_MAX, url);
        g_br_hist_pos = BR_HISTORY_MAX - 1;
        g_br_hist_count = BR_HISTORY_MAX;
    }
}

static void br_load_url(void);

static void br_navigate_url(const char *url, int push_history)
{
    if (!url || !*url) return;
    br_copy(g_br_url, sizeof(g_br_url), url);
    g_br_url_cursor = br_strlen(g_br_url);
    if (push_history) br_hist_push(g_br_url);
    br_load_url();
}

static void br_history_goto(int pos)
{
    if (pos < 0 || pos >= g_br_hist_count) return;
    g_br_hist_pos = pos;
    br_copy(g_br_url, sizeof(g_br_url), g_br_history[pos]);
    g_br_url_cursor = br_strlen(g_br_url);
    br_load_url();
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
    g_br_hist_count = 0;
    g_br_hist_pos = -1;
    br_hist_push(g_br_url);
    br_reset_doc();
    memset(g_br_raw, 0, sizeof(g_br_raw));
    br_set_status("Enter URL and press Go (or Enter)");
    br_build_lines_from_text("NWBrowser - lightweight HTTP browser\n\n"
                             "Default: 10.0.2.2:8080/index.html\n"
                             "Use Go to load a page, or Cache for offline view.\n"
                             "Saved page cache: /cache/last.htm (NWFS)", 190);
}

/* ---- Layout helpers ---- */
static void br_layout(const Window *w, int *x0, int *y0, int *iw, int *ih)
{
    *x0 = w->x + 1;
    *y0 = w->y + TITLE_H;
    *iw = w->w - 2;
    *ih = w->h - TITLE_H - 1;
}

static void br_toolbar_geom(const Window *w,
                            int *url_x, int *url_y, int *url_w,
                            int *back_x, int *fwd_x, int *rel_x,
                            int *go_x, int *go_w, int *cache_x, int *cache_w)
{
    int x0, y0, iw, ih;
    int bx;
    br_layout(w, &x0, &y0, &iw, &ih);
    *url_y = y0 + BR_BAR_Y;
    bx = x0 + 8;
    *back_x = bx;
    *fwd_x = bx + BR_NAV_W + BR_NAV_GAP;
    *rel_x = *fwd_x + BR_NAV_W + BR_NAV_GAP;
    *url_x = *rel_x + BR_NAV_W + 6;

    *cache_w = 46;
    *cache_x = x0 + iw - 8 - *cache_w;
    *go_w = 28;
    *go_x = *cache_x - 4 - *go_w;
    *url_w = *go_x - 6 - *url_x;
    if (*url_w < 40) {
        *cache_w = 0;
        *cache_x = 0;
        *go_x = x0 + iw - 8 - *go_w;
        *url_w = *go_x - 6 - *url_x;
    }
    if (*url_w < 16) *url_w = 16;
}

static void br_bookmark_rect(const Window *w, int i, int *rx, int *ry, int *rw, int *rh)
{
    int x0, y0, iw, ih, j;
    br_layout(w, &x0, &y0, &iw, &ih);
    *rx = x0 + 8;
    *ry = y0 + BR_TOP_BOOKMARK + 2;
    *rh = 16;
    for (j = 0; j < i; j++)
        *rx += br_strlen(g_br_bm_label[j]) * 8 + 16 + 4;
    *rw = br_strlen(g_br_bm_label[i]) * 8 + 16;
}

static void br_content_geom(const Window *w, int *x0, int *iw, int *cy, int *ch,
                            int *visible, int *max_scroll)
{
    int y0, ih;
    br_layout(w, x0, &y0, iw, &ih);
    *cy = y0 + BR_TOP_CONTENT;
    *ch = ih - BR_TOP_CONTENT - 16;
    if (*ch < 16) *ch = 16;
    *visible = *ch / 10;
    if (*visible < 1) *visible = 1;
    *max_scroll = g_br_line_count > *visible ? g_br_line_count - *visible : 0;
}

static void br_draw_segment(int x, int y, const char *src, int start, int len, uint32_t color)
{
    char seg[BR_LINE_MAX + 1];
    int i = 0;
    if (len <= 0) return;
    if (start < 0) start = 0;
    while (i < len && i < BR_LINE_MAX && src[start + i]) { seg[i] = src[start + i]; i++; }
    seg[i] = 0;
    if (i > 0) draw_text_t(x + start * 8, y, seg, color, 1);
}

static void br_draw_url_bar(const Window *w, int x0, int y0, int iw)
{
    const WmThemePalette *t = wm_theme();
    int url_x, url_y, url_w, back_x, fwd_x, rel_x, go_x, go_w, cache_x, cache_w;
    char buf[BR_URL_MAX];
    int max_chars;
    int len;
    int start = 0;
    int i;

    br_toolbar_geom(w, &url_x, &url_y, &url_w, &back_x, &fwd_x, &rel_x,
                    &go_x, &go_w, &cache_x, &cache_w);

    fill_rect(x0, y0, iw, BR_TOP_BOOKMARK, t->content_panel);
    fill_rect(x0, y0 + BR_TOP_BOOKMARK - 1, iw, 1, t->content_border);

    draw_button(back_x, url_y, BR_NAV_W, BR_BAR_H, "<",
                t->content_panel_alt, t->content_border, t->content_text);
    draw_button(fwd_x, url_y, BR_NAV_W, BR_BAR_H, ">",
                t->content_panel_alt, t->content_border, t->content_text);
    draw_button(rel_x, url_y, BR_NAV_W, BR_BAR_H, "R",
                t->content_panel_alt, t->content_border, t->content_text);

    fill_rect(url_x, url_y, url_w, BR_BAR_H, t->content_panel_alt);
    draw_rect(url_x, url_y, url_w, BR_BAR_H,
              g_br_focus_url ? t->content_accent : t->content_border);

    max_chars = (url_w - 8) / 8;
    if (max_chars < 8) max_chars = 8;
    len = br_strlen(g_br_url);
    if (g_br_url_cursor < 0) g_br_url_cursor = 0;
    if (g_br_url_cursor > len) g_br_url_cursor = len;
    if (g_br_url_cursor > max_chars - 1) start = g_br_url_cursor - (max_chars - 1);
    if (start < 0) start = 0;

    {
        int k = 0;
        while (k < max_chars && g_br_url[start + k]) { buf[k] = g_br_url[start + k]; k++; }
        buf[k] = 0;
    }
    draw_text_t(url_x + 4, url_y + 6, buf, t->content_text, 1);

    if (g_br_focus_url) {
        int cx = g_br_url_cursor - start;
        if (cx < 0) cx = 0;
        if (cx > max_chars) cx = max_chars;
        fill_rect(url_x + 4 + cx * 8, url_y + 4, 1, 12, t->content_accent);
    }

    draw_button(go_x, url_y, go_w, BR_BAR_H, "Go",
                t->content_panel_alt, t->content_accent, t->content_text);
    if (cache_w > 0)
        draw_button(cache_x, url_y, cache_w, BR_BAR_H, "Cache",
                    t->content_panel_alt, t->content_border, t->content_text);

    /* Quick bookmarks panel under the address bar */
    fill_rect(x0, y0 + BR_TOP_BOOKMARK, iw, BR_TOP_STATUS - BR_TOP_BOOKMARK,
              t->content_panel_alt);
    fill_rect(x0, y0 + BR_TOP_STATUS - 1, iw, 1, t->content_border);
    for (i = 0; i < BR_BOOKMARK_COUNT; i++) {
        int rx, ry, rw, rh;
        br_bookmark_rect(w, i, &rx, &ry, &rw, &rh);
        if (rx + rw > x0 + iw - 4) break;
        fill_rect(rx, ry, rw, rh, t->content_panel);
        draw_rect(rx, ry, rw, rh, t->content_border);
        draw_text_t(rx + 6, ry + 4, g_br_bm_label[i], t->content_accent, 1);
    }
}

void draw_browser(const Window *w)
{
    const WmThemePalette *t = wm_theme();
    int x0, y0, iw, ih;
    int content_y, content_h;
    int visible, max_scroll;
    int i;
    int y;

    br_layout(w, &x0, &y0, &iw, &ih);
    if (iw <= 0 || ih <= 0) return;

    fill_rect(x0, y0, iw, ih, t->content_bg);
    br_draw_url_bar(w, x0, y0, iw);

    /* status */
    fill_rect(x0, y0 + BR_TOP_STATUS, iw, BR_TOP_CONTENT - BR_TOP_STATUS,
              t->content_panel_alt);
    draw_text_t(x0 + 8, y0 + BR_TOP_STATUS + 5, g_br_status, t->content_accent, 1);

    br_content_geom(w, &x0, &iw, &content_y, &content_h, &visible, &max_scroll);
    (void)ih;

    fill_rect(x0 + 4, content_y - 2, iw - 8, content_h + 4, t->content_bg);
    draw_rect(x0 + 4, content_y - 2, iw - 8, content_h + 4, t->content_border);

    if (g_br_scroll < 0) g_br_scroll = 0;
    if (g_br_scroll > max_scroll) g_br_scroll = max_scroll;

    {
        int max_chars = (iw - 32) / 8;
        if (max_chars < 8) max_chars = 8;
        y = content_y;
        for (i = 0; i < visible && (g_br_scroll + i) < g_br_line_count; i++) {
            int idx = g_br_scroll + i;
            const char *line = g_br_text + g_br_line_off[idx];
            int len = g_br_line_len[idx];
            int pos = 0;
            uint32_t base_color = t->content_text;
            if (g_br_line_style[idx] == 1) base_color = t->content_accent;
            else if (g_br_line_style[idx] == 2) base_color = t->content_text;
            else if (g_br_line_style[idx] == 3) base_color = t->content_dim;
            if (len > max_chars) len = max_chars;

            while (pos < len) {
                int best = -1;
                int bstart = len;
                int k;
                for (k = 0; k < g_br_link_count; k++) {
                    int s;
                    if (g_br_links[k].line != (uint16_t)idx) continue;
                    s = (int)g_br_links[k].col;
                    if (s >= pos && s < len && s < bstart) { best = k; bstart = s; }
                }
                if (best < 0) {
                    br_draw_segment(x0 + 10, y, line, pos, len - pos, base_color);
                    break;
                }
                if (bstart > pos)
                    br_draw_segment(x0 + 10, y, line, pos, bstart - pos, base_color);
                {
                    int llen = (int)g_br_links[best].len;
                    if (llen <= 0) llen = 1;
                    if (bstart + llen > len) llen = len - bstart;
                    br_draw_segment(x0 + 10, y, line, bstart, llen, t->content_accent);
                    pos = bstart + llen;
                }
            }
            y += 10;
        }
    }

    /* Vertical scrollbar on the right */
    {
        int sb_x = x0 + iw - 15;
        int sb_w = 10;
        int track_y = content_y;
        int track_h = content_h;
        int thumb_h;
        int thumb_y;
        fill_rect(sb_x, track_y, sb_w, track_h, t->content_panel_alt);
        draw_rect(sb_x, track_y, sb_w, track_h, t->content_border);
        if (max_scroll > 0 && g_br_line_count > 0) {
            thumb_h = track_h * visible / g_br_line_count;
            if (thumb_h < 12) thumb_h = 12;
            if (thumb_h > track_h) thumb_h = track_h;
            thumb_y = track_y + (track_h - thumb_h) * g_br_scroll / max_scroll;
        } else {
            thumb_h = track_h;
            thumb_y = track_y;
        }
        fill_rect(sb_x + 2, thumb_y + 2, sb_w - 4, thumb_h - 4 > 1 ? thumb_h - 4 : 1,
                  t->content_dim);
    }

    /* bottom help */
    fill_rect(x0, y0 + ih - 16, iw, 16, t->content_panel);
    draw_text_t(x0 + 8, y0 + ih - 12,
                "Enter=Go  Up/Down/Wheel=Scroll  < > R=Nav", t->content_dim, 1);
}

/* ---- Hit testing ---- */
static int br_hit_url(const Window *w, int mx, int my)
{
    int url_x, url_y, url_w, back_x, fwd_x, rel_x, go_x, go_w, cache_x, cache_w;
    br_toolbar_geom(w, &url_x, &url_y, &url_w, &back_x, &fwd_x, &rel_x,
                    &go_x, &go_w, &cache_x, &cache_w);
    return point_in_rect(mx, my, url_x, url_y, url_w, BR_BAR_H);
}

static int br_hit_back(const Window *w, int mx, int my)
{
    int url_x, url_y, url_w, back_x, fwd_x, rel_x, go_x, go_w, cache_x, cache_w;
    br_toolbar_geom(w, &url_x, &url_y, &url_w, &back_x, &fwd_x, &rel_x,
                    &go_x, &go_w, &cache_x, &cache_w);
    return point_in_rect(mx, my, back_x, url_y, BR_NAV_W, BR_BAR_H);
}

static int br_hit_fwd(const Window *w, int mx, int my)
{
    int url_x, url_y, url_w, back_x, fwd_x, rel_x, go_x, go_w, cache_x, cache_w;
    br_toolbar_geom(w, &url_x, &url_y, &url_w, &back_x, &fwd_x, &rel_x,
                    &go_x, &go_w, &cache_x, &cache_w);
    return point_in_rect(mx, my, fwd_x, url_y, BR_NAV_W, BR_BAR_H);
}

static int br_hit_rel(const Window *w, int mx, int my)
{
    int url_x, url_y, url_w, back_x, fwd_x, rel_x, go_x, go_w, cache_x, cache_w;
    br_toolbar_geom(w, &url_x, &url_y, &url_w, &back_x, &fwd_x, &rel_x,
                    &go_x, &go_w, &cache_x, &cache_w);
    return point_in_rect(mx, my, rel_x, url_y, BR_NAV_W, BR_BAR_H);
}

static int br_hit_go(const Window *w, int mx, int my)
{
    int url_x, url_y, url_w, back_x, fwd_x, rel_x, go_x, go_w, cache_x, cache_w;
    br_toolbar_geom(w, &url_x, &url_y, &url_w, &back_x, &fwd_x, &rel_x,
                    &go_x, &go_w, &cache_x, &cache_w);
    return point_in_rect(mx, my, go_x, url_y, go_w, BR_BAR_H);
}

static int br_hit_cache(const Window *w, int mx, int my)
{
    int url_x, url_y, url_w, back_x, fwd_x, rel_x, go_x, go_w, cache_x, cache_w;
    br_toolbar_geom(w, &url_x, &url_y, &url_w, &back_x, &fwd_x, &rel_x,
                    &go_x, &go_w, &cache_x, &cache_w);
    if (cache_w <= 0) return 0;
    return point_in_rect(mx, my, cache_x, url_y, cache_w, BR_BAR_H);
}

static int br_hit_bookmark(const Window *w, int mx, int my)
{
    int i;
    for (i = 0; i < BR_BOOKMARK_COUNT; i++) {
        int rx, ry, rw, rh;
        br_bookmark_rect(w, i, &rx, &ry, &rw, &rh);
        if (point_in_rect(mx, my, rx, ry, rw, rh)) return i;
    }
    return -1;
}

static int br_hit_scrollbar(const Window *w, int mx, int my)
{
    int x0, iw, cy, ch, visible, max_scroll;
    br_content_geom(w, &x0, &iw, &cy, &ch, &visible, &max_scroll);
    (void)visible;
    (void)max_scroll;
    return point_in_rect(mx, my, x0 + iw - 15, cy, 10, ch);
}

void handle_browser_click(Window *w, int mx, int my)
{
    if (!w) return;

    if (br_hit_back(w, mx, my)) {
        g_br_focus_url = 0;
        if (g_br_hist_pos > 0) br_history_goto(g_br_hist_pos - 1);
        return;
    }
    if (br_hit_fwd(w, mx, my)) {
        g_br_focus_url = 0;
        if (g_br_hist_pos + 1 < g_br_hist_count) br_history_goto(g_br_hist_pos + 1);
        return;
    }
    if (br_hit_rel(w, mx, my)) {
        g_br_focus_url = 0;
        br_load_url();
        return;
    }
    if (br_hit_go(w, mx, my)) {
        g_br_focus_url = 0;
        br_navigate_url(g_br_url, 1);
        return;
    }
    if (br_hit_cache(w, mx, my)) {
        g_br_focus_url = 0;
        br_load_cache_view();
        return;
    }
    {
        int bm = br_hit_bookmark(w, mx, my);
        if (bm >= 0) {
            g_br_focus_url = 0;
            br_navigate_url(g_br_bm_url[bm], 1);
            return;
        }
    }
    if (br_hit_url(w, mx, my)) {
        g_br_focus_url = 1;
        g_br_url_cursor = br_strlen(g_br_url);
        return;
    }
    if (br_hit_scrollbar(w, mx, my)) {
        int x0, iw, cy, ch, visible, max_scroll;
        br_content_geom(w, &x0, &iw, &cy, &ch, &visible, &max_scroll);
        g_br_focus_url = 0;
        if (max_scroll > 0 && ch > 1) {
            int rel = my - cy;
            if (rel < 0) rel = 0;
            if (rel >= ch) rel = ch - 1;
            g_br_scroll = rel * max_scroll / (ch - 1);
            if (g_br_scroll < 0) g_br_scroll = 0;
            if (g_br_scroll > max_scroll) g_br_scroll = max_scroll;
        }
        return;
    }
    {
        int x0, iw, cy, ch, visible, max_scroll;
        br_content_geom(w, &x0, &iw, &cy, &ch, &visible, &max_scroll);
        if (mx >= x0 + 4 && mx < x0 + iw - 18 &&
            my >= cy && my < cy + ch) {
            int line_idx = g_br_scroll + (my - cy) / 10;
            int col = (mx - (x0 + 10)) / 8;
            int k;
            if (col >= 0 && line_idx >= 0 && line_idx < g_br_line_count) {
                for (k = 0; k < g_br_link_count; k++) {
                    if (g_br_links[k].line == (uint16_t)line_idx &&
                        col >= (int)g_br_links[k].col &&
                        col < (int)g_br_links[k].col + (int)g_br_links[k].len) {
                        g_br_focus_url = 0;
                        br_navigate_url(g_br_links[k].url, 1);
                        return;
                    }
                }
            }
        }
    }
    g_br_focus_url = 0;
}

void handle_browser_wheel(Window *w, int delta)
{
    int x0, iw, cy, ch, visible, max_scroll;
    if (!w || delta == 0) return;
    br_content_geom(w, &x0, &iw, &cy, &ch, &visible, &max_scroll);
    (void)x0; (void)iw; (void)cy; (void)ch; (void)visible;
    g_br_scroll -= delta * 3;
    if (g_br_scroll < 0) g_br_scroll = 0;
    if (g_br_scroll > max_scroll) g_br_scroll = max_scroll;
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
            br_navigate_url(g_br_url, 1);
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

    if (key == KEY_ENTER) { br_navigate_url(g_br_url, 1); return 1; }
    if (key == KEY_UP) { if (g_br_scroll > 0) g_br_scroll--; return 1; }
    if (key == KEY_DOWN) { if (g_br_scroll < g_br_line_count - 1) g_br_scroll++; return 1; }
    if (key == KEY_PGUP) { g_br_scroll -= 10; if (g_br_scroll < 0) g_br_scroll = 0; return 1; }
    if (key == KEY_PGDN) {
        g_br_scroll += 10;
        if (g_br_scroll > g_br_line_count - 1) g_br_scroll = g_br_line_count - 1;
        if (g_br_scroll < 0) g_br_scroll = 0;
        return 1;
    }
    if (key == KEY_HOME) { g_br_scroll = 0; return 1; }
    if (key == KEY_END) {
        g_br_scroll = g_br_line_count - 1;
        if (g_br_scroll < 0) g_br_scroll = 0;
        return 1;
    }
    return 0;
}
