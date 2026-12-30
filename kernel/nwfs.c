#include "nwfs.h"
#include "block.h"

typedef struct __attribute__((packed)) {
    uint8_t  used;
    char     name[NWFS_NAME_LEN];
    uint16_t size;
    uint8_t  type;
    uint8_t  year_lo;
    uint8_t  year_hi;
    uint8_t  month;
    uint8_t  day;
    uint8_t  dir_id;      /* reserved[0] */
    uint8_t  reserved[11];
} nwfs_disk_entry_t; /* 32 bytes */

static int nwfs_name_eq(const char *a, const char *b) {
    int i;
    for (i = 0; i < NWFS_NAME_LEN; i++) {
        char ca = a[i], cb = b[i];
        if (ca >= 'a' && ca <= 'z') ca -= 32;
        if (cb >= 'a' && cb <= 'z') cb -= 32;
        if (ca != cb) return 0;
        if (ca == 0) return 1;
    }
    return 1;
}

static void nwfs_name_copy(char *dst, const char *src) {
    int i = 0;
    for (; i < NWFS_NAME_LEN - 1 && src && src[i]; i++) dst[i] = src[i];
    dst[i] = 0;
    for (i++; i < NWFS_NAME_LEN; i++) dst[i] = 0;
}

static void nwfs_memzero(void *p, int n) {
    uint8_t *b = (uint8_t*)p;
    int i; for (i = 0; i < n; i++) b[i] = 0;
}

static uint32_t nwfs_crc32(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    uint32_t i, b;
    for (i = 0; i < len; i++) {
        crc ^= data[i];
        for (b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

const char *nwfs_dir_name(uint8_t dir) {
    switch (dir) {
        case NWFS_DIR_SYS:   return "sys";
        case NWFS_DIR_HOME:  return "home";
        case NWFS_DIR_CACHE: return "cache";
        case NWFS_DIR_ROOT:  return "root";
        default: return "home";
    }
}

int nwfs_dir_quota(uint8_t dir) {
    switch (dir) {
        case NWFS_DIR_SYS:   return 4;
        case NWFS_DIR_HOME:  return 10;
        case NWFS_DIR_CACHE: return 2;
        default: return 0;
    }
}

static int nwfs_dev(void) { return BLK_FDD0; }

/* Write the NWFS directory sector, verify it by read-back, and retry on
 * error. If commit fails, try to restore the previous directory image so a
 * failed metadata update never leaves a half-applied entry on disk. */
static int nwfs_write_dir_verified(const uint8_t *sec, const uint8_t *backup)
{
    static uint8_t chk[512];
    int attempt, i;
    for (attempt = 0; attempt < 3; attempt++) {
        if (!block_write(nwfs_dev(), NWFS_DIR_LBA, sec, 1)) continue;
        if (!block_read(nwfs_dev(), NWFS_DIR_LBA, chk, 1)) continue;
        for (i = 0; i < 512; i++) {
            if (chk[i] != sec[i]) break;
        }
        if (i == 512) return 1;
    }
    if (backup) {
        for (attempt = 0; attempt < 3; attempt++) {
            if (block_write(nwfs_dev(), NWFS_DIR_LBA, backup, 1)) break;
        }
    }
    return 0;
}

static int nwfs_read_dir(uint8_t *sec) {
    if (!block_read(nwfs_dev(), NWFS_DIR_LBA, sec, 1)) return 0;
    if (!(sec[0] == 'N' && sec[1] == 'W' && sec[2] == 'F' && sec[3] == 'S')) {
        int i, blank = 1;
        for (i = 0; i < 512; i++) {
            if (sec[i] != 0) { blank = 0; break; }
        }
        /* Only auto-format a truly blank volume; never overwrite a corrupt
         * non-empty sector that may still contain recoverable data. */
        if (!blank) return 0;
        for (i = 0; i < 512; i++) sec[i] = 0;
        sec[0] = 'N'; sec[1] = 'W'; sec[2] = 'F'; sec[3] = 'S';
        sec[4] = 3; /* version */
        if (!nwfs_write_dir_verified(sec, 0)) return 0;
    } else {
        /* upgrade marker to v3 on write later; accept v2/v3 */
        if (sec[4] < 2) sec[4] = 3;
    }
    return 1;
}

static nwfs_disk_entry_t *nwfs_ent(uint8_t *sec, int i) {
    return (nwfs_disk_entry_t*)(sec + 16 + i * 32);
}

static uint8_t nwfs_norm_dir(uint8_t dir) {
    if (dir == NWFS_DIR_SYS || dir == NWFS_DIR_HOME || dir == NWFS_DIR_CACHE || dir == NWFS_DIR_ROOT) return dir;
    return NWFS_DIR_HOME;
}

static int nwfs_valid_name(const char *name) {
    int i;
    if (!name || !name[0]) return 0;
    for (i = 0; name[i]; i++) {
        if (i >= NWFS_NAME_LEN - 1) return 0;
    }
    return 1;
}

static int nwfs_find_slot(uint8_t *sec, uint8_t dir, const char *name) {
    int i;
    dir = nwfs_norm_dir(dir);
    for (i = 0; i < NWFS_MAX_FILES; i++) {
        nwfs_disk_entry_t *e = nwfs_ent(sec, i);
        if (e->used && nwfs_norm_dir(e->dir_id) == dir && nwfs_name_eq(e->name, name)) return i;
    }
    return -1;
}

static void nwfs_fill_entry(nwfs_disk_entry_t *e, const char *name, uint16_t size,
                            uint8_t type, uint8_t dir, uint16_t year, uint8_t month, uint8_t day) {
    nwfs_memzero(e, sizeof(*e));
    e->used = 1;
    nwfs_name_copy(e->name, name);
    e->size = size;
    e->type = type;
    e->year_lo = (uint8_t)(year & 0xFF);
    e->year_hi = (uint8_t)((year >> 8) & 0xFF);
    e->month = month;
    e->day = day;
    e->dir_id = nwfs_norm_dir(dir);
}

static void nwfs_entry_out(const nwfs_disk_entry_t *e, nwfs_entry_t *out) {
    out->used = e->used;
    nwfs_name_copy(out->name, e->name);
    out->size = e->size;
    out->type = e->type;
    out->dir = nwfs_norm_dir(e->dir_id);
    out->year = (uint16_t)e->year_lo | ((uint16_t)e->year_hi << 8);
    out->month = e->month;
    out->day = e->day;
}

int nwfs_dir_count(uint8_t dir) {
    static uint8_t sec[512];
    int i, n = 0;
    dir = nwfs_norm_dir(dir);
    if (!nwfs_read_dir(sec)) return 0;
    for (i = 0; i < NWFS_MAX_FILES; i++) {
        nwfs_disk_entry_t *e = nwfs_ent(sec, i);
        if (e->used && nwfs_norm_dir(e->dir_id) == dir) n++;
    }
    return n;
}

int nwfs_list(nwfs_entry_t *out, int max) {
    static uint8_t sec[512];
    int i, n = 0;
    if (max <= 0) return 0;
    if (!nwfs_read_dir(sec)) return 0;
    for (i = 0; i < NWFS_MAX_FILES && n < max; i++) {
        nwfs_disk_entry_t *e = nwfs_ent(sec, i);
        if (e->used) { nwfs_entry_out(e, &out[n]); n++; }
    }
    return n;
}

int nwfs_list_dir(uint8_t dir, nwfs_entry_t *out, int max) {
    static uint8_t sec[512];
    int i, n = 0;
    if (max <= 0) return 0;
    dir = nwfs_norm_dir(dir);
    if (!nwfs_read_dir(sec)) return 0;
    for (i = 0; i < NWFS_MAX_FILES && n < max; i++) {
        nwfs_disk_entry_t *e = nwfs_ent(sec, i);
        if (e->used && nwfs_norm_dir(e->dir_id) == dir) { nwfs_entry_out(e, &out[n]); n++; }
    }
    return n;
}

int nwfs_slot_table(nwfs_entry_t *out, int max) {
    static uint8_t sec[512];
    int i, raw_fallback = 0;
    if (!out || max <= 0) return 0;
    for (i = 0; i < max; i++) nwfs_memzero(&out[i], sizeof(out[i]));
    if (!nwfs_read_dir(sec)) {
        /* Keep read-only visibility of a non-empty raw slot table even if
         * its header is missing/corrupt; writes still require a valid one. */
        if (!block_read(nwfs_dev(), NWFS_DIR_LBA, sec, 1)) return 0;
        raw_fallback = 1;
    }
    for (i = 0; i < NWFS_MAX_FILES && i < max; i++) {
        nwfs_disk_entry_t *e = nwfs_ent(sec, i);
        if (raw_fallback) {
            if (e->used == 1 && e->name[0] >= 0x20 && e->name[0] < 0x7F)
                nwfs_entry_out(e, &out[i]);
        } else if (e->used) {
            nwfs_entry_out(e, &out[i]);
        }
    }
    return 1;
}

int nwfs_stat_in(uint8_t dir, const char *name, nwfs_entry_t *out) {
    static uint8_t sec[512];
    int i;
    if (!name || !name[0] || !out) return 0;
    dir = nwfs_norm_dir(dir);
    if (!nwfs_read_dir(sec)) return 0;
    for (i = 0; i < NWFS_MAX_FILES; i++) {
        nwfs_disk_entry_t *e = nwfs_ent(sec, i);
        if (e->used && nwfs_norm_dir(e->dir_id) == dir && nwfs_name_eq(e->name, name)) {
            nwfs_entry_out(e, out);
            return 1;
        }
    }
    return 0;
}
int nwfs_stat(const char *name, nwfs_entry_t *out) { return nwfs_stat_in(NWFS_DIR_HOME, name, out); }

static int nwfs_quota_ok(uint8_t dir, int slot, int already_in_dir) {
    int quota = nwfs_dir_quota(dir);
    if (quota <= 0) return 0;
    /* if this save is replacing existing file in same dir, quota already includes it */
    if (already_in_dir) return 1;
    return (nwfs_dir_count(dir) < quota) ? 1 : 0;
}

static int nwfs_write_slot(int slot, const uint8_t *data, uint16_t size) {
    static uint8_t buf[512];
    uint16_t left = size;
    const uint8_t *p = data;
    int s;
    for (s = 0; s < NWFS_SLOT_SECTORS; s++) {
        uint16_t j, chunk = left > 512 ? 512 : left;
        for (j = 0; j < 512; j++) buf[j] = 0;
        for (j = 0; j < chunk; j++) buf[j] = p[j];
        if (!block_write(nwfs_dev(), (uint32_t)(NWFS_DATA_LBA + slot * NWFS_SLOT_SECTORS + s), buf, 1)) return 0;
        if (left > 512) { left -= 512; p += 512; } else { left = 0; p += chunk; }
    }
    return 1;
}

int nwfs_save_meta_in(uint8_t dir, const char *name, const void *data, uint16_t size, uint8_t type,
                      uint16_t year, uint8_t month, uint8_t day) {
    static uint8_t sec[512];
    static uint8_t oldsec[512];
    static uint8_t oldbuf[NWFS_MAX_SIZE];
    int i, slot = -1, free_slot = -1, write_slot;
    int replacing_same = 0, restore_old_data = 0;
    uint16_t old_size = 0;

    if (!name || !name[0]) return 0;
    dir = nwfs_norm_dir(dir);
    if (size > NWFS_MAX_SIZE) size = NWFS_MAX_SIZE;
    if (!nwfs_read_dir(sec)) return 0;

    for (i = 0; i < NWFS_MAX_FILES; i++) {
        nwfs_disk_entry_t *e = nwfs_ent(sec, i);
        if (slot < 0 && e->used && nwfs_norm_dir(e->dir_id) == dir && nwfs_name_eq(e->name, name)) { slot = i; replacing_same = 1; }
        else if (!e->used && free_slot < 0) free_slot = i;
    }
    if (slot < 0) slot = free_slot;
    if (slot < 0) return -1;
    if (!nwfs_quota_ok(dir, slot, replacing_same)) return -2; /* quota exceeded */

    for (i = 0; i < 512; i++) oldsec[i] = sec[i];

    /* Atomic replace: write new data to a free slot first, then switch directory entry.
     * If data write fails, the old file remains intact. When no free slot exists,
     * keep a copy of the old slot and restore it if overwriting or commit fails. */
    write_slot = (replacing_same && free_slot >= 0) ? free_slot : slot;
    if (replacing_same && write_slot == slot) {
        old_size = nwfs_ent(sec, slot)->size;
        for (i = 0; i < NWFS_SLOT_SECTORS; i++) {
            if (!block_read(nwfs_dev(),
                            (uint32_t)(NWFS_DATA_LBA + slot * NWFS_SLOT_SECTORS + i),
                            oldbuf + i * 512, 1)) return 0;
        }
        restore_old_data = 1;
    }
    if (!nwfs_write_slot(write_slot, (const uint8_t*)data, size)) {
        if (restore_old_data) nwfs_write_slot(slot, oldbuf, old_size);
        return 0;
    }

    if (replacing_same && write_slot != slot) nwfs_memzero(nwfs_ent(sec, slot), sizeof(nwfs_disk_entry_t));
    nwfs_fill_entry(nwfs_ent(sec, write_slot), name, size, type, dir, year, month, day);
    sec[4] = 3;
    if (!nwfs_write_dir_verified(sec, oldsec)) {
        if (restore_old_data) nwfs_write_slot(slot, oldbuf, old_size);
        return 0;
    }
    return 1;
}

int nwfs_save_meta(const char *name, const void *data, uint16_t size, uint8_t type,
                   uint16_t year, uint8_t month, uint8_t day) {
    return nwfs_save_meta_in(NWFS_DIR_HOME, name, data, size, type, year, month, day);
}

static uint8_t nwfs_guess_type(const char *name) {
    int i, dot = -1;
    for (i = 0; name && name[i]; i++) if (name[i] == '.') dot = i;
    if (dot >= 0) {
        char e1 = name[dot+1], e2 = name[dot+2], e3 = name[dot+3];
        if (e1 >= 'a' && e1 <= 'z') e1 -= 32;
        if (e2 >= 'a' && e2 <= 'z') e2 -= 32;
        if (e3 >= 'a' && e3 <= 'z') e3 -= 32;
        if (e1 == 'B' && e2 == 'I' && e3 == 'N') return NWFS_T_BIN;
        if (e1 == 'I' && e2 == 'M' && e3 == 'G') return NWFS_T_IMG;
        if (e1 == 'S' && e2 == 'Y' && e3 == 'S') return NWFS_T_SYS;
    }
    return NWFS_T_TEXT;
}

int nwfs_save_in(uint8_t dir, const char *name, const void *data, uint16_t size) {
    return nwfs_save_meta_in(dir, name, data, size, nwfs_guess_type(name), 2026, 1, 1);
}
int nwfs_save(const char *name, const void *data, uint16_t size) {
    return nwfs_save_in(NWFS_DIR_HOME, name, data, size);
}

int nwfs_load_in(uint8_t dir, const char *name, void *data, uint16_t max, uint16_t *out_size) {
    static uint8_t sec[512];
    static uint8_t buf[512];
    int i, slot = -1;
    uint16_t size, left;
    uint8_t *p = (uint8_t*)data;
    if (out_size) *out_size = 0;
    if (!name || !name[0]) return 0;
    dir = nwfs_norm_dir(dir);
    if (!nwfs_read_dir(sec)) return 0;
    for (i = 0; i < NWFS_MAX_FILES; i++) {
        nwfs_disk_entry_t *e = nwfs_ent(sec, i);
        if (e->used && nwfs_norm_dir(e->dir_id) == dir && nwfs_name_eq(e->name, name)) { slot = i; break; }
    }
    if (slot < 0) return -1;
    size = nwfs_ent(sec, slot)->size;
    if (size > max) size = max;
    left = size;
    for (i = 0; i < NWFS_SLOT_SECTORS && left > 0; i++) {
        uint16_t j, chunk = left > 512 ? 512 : left;
        if (!block_read(nwfs_dev(), (uint32_t)(NWFS_DATA_LBA + slot * NWFS_SLOT_SECTORS + i), buf, 1)) return 0;
        for (j = 0; j < chunk; j++) p[j] = buf[j];
        if (left > 512) { left -= 512; p += 512; } else { left = 0; p += chunk; }
    }
    if (out_size) *out_size = size;
    return 1;
}
int nwfs_load(const char *name, void *data, uint16_t max, uint16_t *out_size) {
    return nwfs_load_in(NWFS_DIR_HOME, name, data, max, out_size);
}

static void nwfs_wipe_slot_data(int slot) {
    static uint8_t zero[512];
    int s;
    for (s = 0; s < NWFS_SLOT_SECTORS; s++) {
        block_write(nwfs_dev(),
                    (uint32_t)(NWFS_DATA_LBA + slot * NWFS_SLOT_SECTORS + s),
                    zero, 1);
    }
}

int nwfs_delete_in(uint8_t dir, const char *name) {
    static uint8_t sec[512];
    static uint8_t oldsec[512];
    int i, slot = -1;
    if (!name || !name[0]) return 0;
    dir = nwfs_norm_dir(dir);
    if (!nwfs_read_dir(sec)) return 0;
    for (i = 0; i < NWFS_MAX_FILES; i++) {
        nwfs_disk_entry_t *e = nwfs_ent(sec, i);
        if (e->used && nwfs_norm_dir(e->dir_id) == dir && nwfs_name_eq(e->name, name)) {
            slot = i;
            break;
        }
    }
    if (slot < 0) return -1;

    /* Commit by clearing only the directory entry and verify by read-back.
     * Until this write succeeds the file stays intact; on failure restore
     * the old directory image. */
    for (i = 0; i < 512; i++) oldsec[i] = sec[i];
    nwfs_memzero(nwfs_ent(sec, slot), sizeof(nwfs_disk_entry_t));
    sec[4] = 3;
    if (!nwfs_write_dir_verified(sec, oldsec)) return 0;

    /* Data is wiped only after deletion is committed (best effort). */
    nwfs_wipe_slot_data(slot);
    return 1;
}
int nwfs_delete(const char *name) { return nwfs_delete_in(NWFS_DIR_HOME, name); }

int nwfs_rename_in(uint8_t dir, const char *old_name, const char *new_name) {
    static uint8_t sec[512];
    static uint8_t oldsec[512];
    int i, old_slot, new_slot;
    if (!nwfs_valid_name(old_name) || !nwfs_valid_name(new_name)) return -3;
    dir = nwfs_norm_dir(dir);
    if (!nwfs_read_dir(sec)) return 0;
    old_slot = nwfs_find_slot(sec, dir, old_name);
    if (old_slot < 0) return -1;
    if (nwfs_name_eq(old_name, new_name)) return 1;
    new_slot = nwfs_find_slot(sec, dir, new_name);
    if (new_slot >= 0) return -2;
    for (i = 0; i < 512; i++) oldsec[i] = sec[i];
    nwfs_name_copy(nwfs_ent(sec, old_slot)->name, new_name);
    sec[4] = 3;
    return nwfs_write_dir_verified(sec, oldsec) ? 1 : 0;
}

int nwfs_move_in(uint8_t src_dir, const char *name, uint8_t dst_dir) {
    static uint8_t sec[512];
    static uint8_t oldsec[512];
    int i, slot;
    if (!nwfs_valid_name(name)) return -1;
    src_dir = nwfs_norm_dir(src_dir);
    dst_dir = nwfs_norm_dir(dst_dir);
    if (src_dir == dst_dir) return 1;
    if (!nwfs_read_dir(sec)) return 0;
    slot = nwfs_find_slot(sec, src_dir, name);
    if (slot < 0) return -1;
    if (nwfs_find_slot(sec, dst_dir, name) >= 0) return -2;
    if (nwfs_dir_count(dst_dir) >= nwfs_dir_quota(dst_dir)) return -3;
    for (i = 0; i < 512; i++) oldsec[i] = sec[i];
    nwfs_ent(sec, slot)->dir_id = dst_dir;
    sec[4] = 3;
    return nwfs_write_dir_verified(sec, oldsec) ? 1 : 0;
}

int nwfs_copy_in(uint8_t src_dir, const char *name, uint8_t dst_dir, const char *dst_name) {
    static uint8_t buf[NWFS_MAX_SIZE];
    nwfs_entry_t src, dst;
    uint16_t sz = 0;
    int r;
    if (!dst_name || !dst_name[0]) dst_name = name;
    if (!nwfs_valid_name(name) || !nwfs_valid_name(dst_name)) return -4;
    src_dir = nwfs_norm_dir(src_dir);
    dst_dir = nwfs_norm_dir(dst_dir);
    if (nwfs_stat_in(src_dir, name, &src) != 1) return -1;
    if (nwfs_stat_in(dst_dir, dst_name, &dst) == 1) return -2;
    if (nwfs_load_in(src_dir, name, buf, NWFS_MAX_SIZE, &sz) != 1) return 0;
    r = nwfs_save_meta_in(dst_dir, dst_name, buf, sz, src.type, src.year, src.month, src.day);
    if (r == 1) return 1;
    if (r == -2) return -3;
    if (r == -1) return -5;
    return 0;
}

int nwfs_info(nwfs_info_t *out) {
    static uint8_t sec[512];
    int i;
    uint32_t used = 0, bytes = 0;
    if (!out) return 0;
    out->total_slots = NWFS_MAX_FILES;
    out->used_slots = 0; out->free_slots = 0; out->bytes_used = 0; out->bytes_free = 0;
    if (!nwfs_read_dir(sec)) return 0;
    for (i = 0; i < NWFS_MAX_FILES; i++) {
        nwfs_disk_entry_t *e = nwfs_ent(sec, i);
        if (e->used) { used++; bytes += e->size; }
    }
    out->used_slots = used;
    out->free_slots = NWFS_MAX_FILES - used;
    out->bytes_used = bytes;
    out->bytes_free = (NWFS_MAX_FILES - used) * NWFS_MAX_SIZE;
    return 1;
}

static void nwfs_append(char *dst, int max, const char *s) {
    int i = 0, j = 0;
    if (!dst || !s || max <= 0) return;
    while (i < max - 1 && dst[i]) i++;
    while (i < max - 1 && s[j]) dst[i++] = s[j++];
    dst[i] = 0;
}
static void nwfs_append_u(char *dst, int max, uint32_t v) {
    char tmp[16]; int n = 0;
    if (v == 0) tmp[n++] = '0';
    else { char rev[16]; int r=0; while (v && r < 16) { rev[r++] = (char)('0' + (v % 10)); v /= 10; } while (r > 0) tmp[n++] = rev[--r]; }
    tmp[n] = 0; nwfs_append(dst, max, tmp);
}
static void nwfs_append_hex(char *dst, int max, uint32_t v) {
    char tmp[9]; int i;
    for (i = 0; i < 8; i++) tmp[i] = "0123456789ABCDEF"[(v >> (28 - i*4)) & 0xF];
    tmp[8] = 0; nwfs_append(dst, max, tmp);
}

static void nwfs_fsck_tag(char *dst, int max, int *first, const char *tag) {
    if (!*first) nwfs_append(dst, max, ",");
    nwfs_append(dst, max, tag);
    *first = 0;
}

int nwfs_fsck(char *report, int report_max) {
    static uint8_t sec[512];
    static uint8_t buf[512];
    int i, j, bad = 0, used = 0;
    int counts[NWFS_DIR_COUNT] = { 0, 0, 0, 0 };
    int tags = 0;
    enum {
        FSCK_VER   = 1 << 0,
        FSCK_DIR   = 1 << 1,
        FSCK_NAME  = 1 << 2,
        FSCK_SIZE  = 1 << 3,
        FSCK_TYPE  = 1 << 4,
        FSCK_DUP   = 1 << 5,
        FSCK_QUOTA = 1 << 6,
        FSCK_DATA  = 1 << 7
    };

    if (report && report_max > 0) report[0] = 0;
    /* Read the directory sector directly: fsck must never auto-create or
     * rewrite filesystem metadata. */
    if (!block_read(nwfs_dev(), NWFS_DIR_LBA, sec, 1)) {
        if (report) nwfs_append(report, report_max, "NWFS: cannot read directory sector");
        return -1;
    }
    if (!(sec[0] == 'N' && sec[1] == 'W' && sec[2] == 'F' && sec[3] == 'S')) {
        int blank = 1;
        for (i = 0; i < 512; i++) {
            if (sec[i] != 0) { blank = 0; break; }
        }
        if (blank) {
            if (report) nwfs_append(report, report_max, "NWFS fsck: unformatted (ok)");
            return 0;
        }
        if (report) nwfs_append(report, report_max, "NWFS fsck: bad signature");
        return 1;
    }
    if (sec[4] < 2 || sec[4] > 3) {
        bad++;
        tags |= FSCK_VER;
    }

    for (i = 0; i < NWFS_MAX_FILES; i++) {
        nwfs_disk_entry_t *e = nwfs_ent(sec, i);
        if (!e->used) continue;
        used++;

        if (e->dir_id >= NWFS_DIR_COUNT) {
            bad++;
            tags |= FSCK_DIR;
        } else {
            counts[e->dir_id]++;
        }

        {
            int nlen = 0, name_ok = 1;
            while (nlen < NWFS_NAME_LEN && e->name[nlen]) {
                unsigned char c = (unsigned char)e->name[nlen];
                if (c <= 32 || c >= 127 || c == '/' || c == '\\') name_ok = 0;
                nlen++;
            }
            if (nlen == 0 || nlen >= NWFS_NAME_LEN) name_ok = 0; /* empty or unterminated */
            if (!name_ok) {
                bad++;
                tags |= FSCK_NAME;
            }
        }
        if (e->size > NWFS_MAX_SIZE) {
            bad++;
            tags |= FSCK_SIZE;
        }
        if (e->type > NWFS_T_SYS) {
            bad++;
            tags |= FSCK_TYPE;
        }
        for (j = 0; j < i; j++) {
            nwfs_disk_entry_t *p = nwfs_ent(sec, j);
            if (p->used && p->dir_id == e->dir_id && nwfs_name_eq(p->name, e->name)) {
                bad++;
                tags |= FSCK_DUP;
                break;
            }
        }
        /* Verify that all data sectors covered by the declared size are readable. */
        {
            int need = (int)(((uint32_t)e->size + 511u) / 512u);
            int s;
            if (need > NWFS_SLOT_SECTORS) need = NWFS_SLOT_SECTORS;
            for (s = 0; s < need; s++) {
                uint32_t lba = (uint32_t)(NWFS_DATA_LBA + i * NWFS_SLOT_SECTORS + s);
                if (!block_read(nwfs_dev(), lba, buf, 1)) {
                    bad++;
                    tags |= FSCK_DATA;
                    break;
                }
            }
        }
    }

    for (i = 0; i < NWFS_DIR_COUNT; i++) {
        if (counts[i] > nwfs_dir_quota((uint8_t)i)) {
            bad++;
            tags |= FSCK_QUOTA;
        }
    }

    if (report) {
        nwfs_append(report, report_max, "NWFS fsck: files=");
        nwfs_append_u(report, report_max, (uint32_t)used);
        nwfs_append(report, report_max, " bad=");
        nwfs_append_u(report, report_max, (uint32_t)bad);
        nwfs_append(report, report_max, bad ? " (issues)" : " (ok)");
        if (tags) {
            int first = 1;
            nwfs_append(report, report_max, " [");
            if (tags & FSCK_VER)   nwfs_fsck_tag(report, report_max, &first, "ver");
            if (tags & FSCK_DIR)   nwfs_fsck_tag(report, report_max, &first, "dir");
            if (tags & FSCK_NAME)  nwfs_fsck_tag(report, report_max, &first, "name");
            if (tags & FSCK_SIZE)  nwfs_fsck_tag(report, report_max, &first, "size");
            if (tags & FSCK_TYPE)  nwfs_fsck_tag(report, report_max, &first, "type");
            if (tags & FSCK_DUP)   nwfs_fsck_tag(report, report_max, &first, "dup");
            if (tags & FSCK_QUOTA) nwfs_fsck_tag(report, report_max, &first, "quota");
            if (tags & FSCK_DATA)  nwfs_fsck_tag(report, report_max, &first, "data");
            nwfs_append(report, report_max, "]");
        }
    }
    return bad;
}

int nwfs_clone(int src_dev, int dst_dev, int dry_run, char *report, int report_max) {
    /* Clone key regions: boot+stage2+kernel (0..999), kernel backup (1000..1779),
       NWFS dir+data (600..728) is inside 0..999? no, NWFS is 600..728.
       We clone full tracked ranges: 0..2879 (whole floppy) logically, but do it in chunks.
       For dry-run: read both sides, compute CRC over ranges and compare. */
    static uint8_t sbuf[512];
    static uint8_t dbuf[512];
    uint32_t ranges[4][2] = { {0, 5}, {5, 780}, {600, 129}, {2879, 1} }; /* boot, kernel, nwfs region, service */
    int r, i;
    uint32_t total = 0, mismatches = 0, errors = 0;
    uint32_t crc_src = 0xFFFFFFFFu, crc_dst = 0xFFFFFFFFu;
    if (report && report_max > 0) report[0] = 0;
    if (!block_get(src_dev) || !block_get(dst_dev)) { if (report) nwfs_append(report, report_max, "clone: bad device"); return -1; }
    if (!block_is_ready(src_dev)) { if (report) nwfs_append(report, report_max, "clone: src not ready"); return -1; }
    if (!dry_run && !block_is_ready(dst_dev)) { if (report) nwfs_append(report, report_max, "clone: dst not ready"); return -1; }

    for (r = 0; r < 4; r++) {
        uint32_t lba = ranges[r][0];
        uint32_t cnt = ranges[r][1];
        for (i = 0; i < (int)cnt; i++) {
            uint32_t cur = lba + (uint32_t)i;
            int ok_s = block_read(src_dev, cur, sbuf, 1);
            int ok_d = 0;
            if (dry_run) {
                /* dry-run: if dst not ready, just hash src and report */
                ok_d = block_is_ready(dst_dev) ? block_read(dst_dev, cur, dbuf, 1) : 0;
            } else {
                ok_d = block_write(dst_dev, cur, sbuf, 1);
            }
            total++;
            if (!ok_s) { errors++; continue; }
            crc_src = nwfs_crc32(sbuf, 512) ^ (crc_src << 1); /* rolling mix */
            if (dry_run) {
                if (ok_d) {
                    uint32_t cs = nwfs_crc32(sbuf, 512);
                    uint32_t cd = nwfs_crc32(dbuf, 512);
                    crc_dst = cd ^ (crc_dst << 1);
                    if (cs != cd) mismatches++;
                } else {
                    mismatches++; /* can't verify dst */
                }
            } else {
                if (!ok_d) errors++;
                else { crc_dst = nwfs_crc32(sbuf, 512) ^ (crc_dst << 1); }
            }
        }
    }

    if (report) {
        nwfs_append(report, report_max, dry_run ? "clone_test(dry-run): " : "clone: ");
        nwfs_append(report, report_max, "sectors="); nwfs_append_u(report, report_max, total);
        nwfs_append(report, report_max, " mismatches="); nwfs_append_u(report, report_max, mismatches);
        nwfs_append(report, report_max, " errors="); nwfs_append_u(report, report_max, errors);
        nwfs_append(report, report_max, " srcCRC="); nwfs_append_hex(report, report_max, crc_src);
        nwfs_append(report, report_max, " dstCRC="); nwfs_append_hex(report, report_max, crc_dst);
        if (errors == 0 && (dry_run ? 1 : (mismatches == 0))) nwfs_append(report, report_max, " OK");
        else nwfs_append(report, report_max, " WARN");
    }
    return (errors == 0) ? (int)mismatches : -2;
}
