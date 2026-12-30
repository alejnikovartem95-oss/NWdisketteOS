#ifndef NW_BSOD_H
#define NW_BSOD_H

#include <stdint.h>

/* Blue Screen of Death variants. Each kind shows a different diagnostic
 * summary, while sharing the same "stop and explain the problem" layout. */
enum {
    BSOD_KIND_EXCEPTION = 0,
    BSOD_KIND_PANIC,
    BSOD_KIND_MEMORY,
    BSOD_KIND_STORAGE,
    BSOD_KIND_BOOT,
    BSOD_KIND_NETWORK,
    BSOD_KIND_GUI,
    BSOD_KIND_UNKNOWN
};

typedef struct {
    uint32_t vector, err;
    uint32_t eip, cs, eflags;
    uint32_t eax, ebx, ecx, edx;
    uint32_t esi, edi, ebp, esp;
    uint32_t cr2;
} bsod_regs_t;

__attribute__((noreturn))
void bsod_show(int kind, const char *title, const char *detail,
               uint32_t code, const bsod_regs_t *regs);
__attribute__((noreturn))
void bsod_exception(uint32_t vector, uint32_t err, const bsod_regs_t *regs);
__attribute__((noreturn))
void kernel_panic(const char *msg, uint32_t err_code);

/* Interactive POST failure / BSOD menu choices. */
enum {
    BSOD_POST_AUTO = 1,
    BSOD_POST_CONTINUE = 2,
    BSOD_POST_REBOOT = 3,
    BSOD_POST_POWEROFF = 4
};

typedef struct {
    int kind;              /* BSOD kind for diagnostics/accent */
    const char *title;     /* optional title override */
    const char *component; /* failed POST component name */
    const char *detail;    /* failure detail */
    uint32_t code;         /* diagnostic error code */
    int critical;          /* 1 = cannot continue without component */
    const char *notice;    /* optional message shown on the menu */
} bsod_post_info_t;

/* Draw the POST failure / BSOD screen and wait for 1..4. Returns one of
 * BSOD_POST_*; CPU exceptions/panics keep using bsod_show() above. */
int bsod_post_menu(const bsod_post_info_t *info);

#endif
