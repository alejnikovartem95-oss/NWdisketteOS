#ifndef NW_NWFS_H
#define NW_NWFS_H

#include <stdint.h>

#define NWFS_DIR_LBA      600
#define NWFS_DATA_LBA     601
#define NWFS_MAX_FILES    16
#define NWFS_NAME_LEN     12
#define NWFS_SLOT_SECTORS 8
#define NWFS_MAX_SIZE     (NWFS_SLOT_SECTORS * 512)

/* file types */
#define NWFS_T_TEXT  0
#define NWFS_T_BIN   1
#define NWFS_T_IMG   2
#define NWFS_T_SYS   3

/* directory ids */
#define NWFS_DIR_ROOT  0
#define NWFS_DIR_SYS   1
#define NWFS_DIR_HOME  2
#define NWFS_DIR_CACHE 3
#define NWFS_DIR_COUNT 4

typedef struct {
    uint8_t  used;
    char     name[NWFS_NAME_LEN];
    uint16_t size;
    uint8_t  type;
    uint8_t  dir;
    uint16_t year;
    uint8_t  month;
    uint8_t  day;
} nwfs_entry_t;

typedef struct {
    uint32_t total_slots;
    uint32_t used_slots;
    uint32_t free_slots;
    uint32_t bytes_used;
    uint32_t bytes_free;
} nwfs_info_t;

const char *nwfs_dir_name(uint8_t dir);
int  nwfs_dir_quota(uint8_t dir);
int  nwfs_dir_count(uint8_t dir);

int  nwfs_list(nwfs_entry_t *out, int max);
int  nwfs_list_dir(uint8_t dir, nwfs_entry_t *out, int max);
int  nwfs_save(const char *name, const void *data, uint16_t size);
int  nwfs_save_in(uint8_t dir, const char *name, const void *data, uint16_t size);
int  nwfs_save_meta(const char *name, const void *data, uint16_t size, uint8_t type,
                    uint16_t year, uint8_t month, uint8_t day);
int  nwfs_save_meta_in(uint8_t dir, const char *name, const void *data, uint16_t size, uint8_t type,
                       uint16_t year, uint8_t month, uint8_t day);
int  nwfs_load(const char *name, void *data, uint16_t max, uint16_t *out_size);
int  nwfs_load_in(uint8_t dir, const char *name, void *data, uint16_t max, uint16_t *out_size);
int  nwfs_delete(const char *name);
int  nwfs_delete_in(uint8_t dir, const char *name);
int  nwfs_stat(const char *name, nwfs_entry_t *out);
int  nwfs_stat_in(uint8_t dir, const char *name, nwfs_entry_t *out);
int  nwfs_info(nwfs_info_t *out);
int  nwfs_fsck(char *report, int report_max);

/* clone / dry-run */
int  nwfs_clone(int src_dev, int dst_dev, int dry_run, char *report, int report_max);

#endif
