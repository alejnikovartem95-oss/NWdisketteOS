#include <stdint.h>
#include "nw_elf.h"
#include "nwfs.h"
#include "nw_lib.h"
#include "nw_shell.h"
#include "nw_ui.h"

/* Minimal ELF32 loader and ring-3 runner.
 *
 * The kernel keeps a flat 4 GB identity map (4 MB supervisor pages) and
 * temporarily replaces PDEs for the reserved user range with 4 KB user page
 * tables.  A user program runs synchronously on behalf of the shell; int 0x80
 * or a ring-3 fault switches back to the saved kernel stack. */

#define USER_BASE       0x08000000u
#define USER_LIMIT      0x20000000u
#define USER_STACK_TOP  0x1F000000u
#define USER_STACK_SIZE 0x00010000u
#define PT_POOL_MAX     16

#define PDE_PS          0x80u
#define PDE_PRESENT     0x01u
#define PDE_RW          0x02u
#define PDE_USER        0x04u
#define PTE_FLAGS       (PDE_PRESENT | PDE_RW | PDE_USER)
#define PDE_SUPER_PS    (PDE_PRESENT | PDE_RW | PDE_PS)

/* ----------------------------- GDT / TSS --------------------------------- */
typedef struct __attribute__((packed)) {
    uint16_t limit_lo;
    uint16_t base_lo;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  gran;
    uint8_t  base_hi;
} gdt_entry_t;

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint32_t base;
} gdt_ptr_t;

typedef struct __attribute__((packed)) {
    uint32_t prev_tss;
    uint32_t esp0, ss0;
    uint32_t esp1, ss1;
    uint32_t esp2, ss2;
    uint32_t cr3, eip, eflags;
    uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
    uint32_t es, cs, ss, ds, fs, gs;
    uint32_t ldt;
    uint16_t trap;
    uint16_t iomap_base;
} tss_t;

static gdt_entry_t g_gdt[6] __attribute__((aligned(8)));
static tss_t g_tss;
static uint8_t g_ring_stack[16384] __attribute__((aligned(16)));
static int g_proc_ready = 0;

/* ----------------------------- Paging ------------------------------------ */
static uint32_t g_pd[1024] __attribute__((aligned(4096)));
static uint32_t g_pt_pool[PT_POOL_MAX][1024] __attribute__((aligned(4096)));
static uint8_t  g_pt_used[PT_POOL_MAX];
static uint16_t g_pt_pde[PT_POOL_MAX];
static int g_pd_ready = 0;
static int g_paging_on = 0;

/* ----------------------------- User state -------------------------------- */
static volatile int g_user_active = 0;
volatile uint32_t g_elf_fault_vec = 0;
volatile uint32_t g_elf_fault_cr2 = 0;
volatile uint32_t g_elf_fault_eip = 0;
uint32_t g_elf_kernel_esp = 0; /* used by the assembly switch below */

extern uint32_t elf_user_enter(uint32_t entry, uint32_t user_esp);
extern void elf_user_leave(uint32_t code) __attribute__((noreturn));

__asm__(
".text\n"
".global elf_user_enter\n"
"elf_user_enter:\n"
"  pushl %ebp\n"
"  pushl %ebx\n"
"  pushl %esi\n"
"  pushl %edi\n"
"  pushfl\n"
"  cli\n"
"  movl %esp, g_elf_kernel_esp\n"
"  movl 24(%esp), %eax\n"   /* entry */
"  movl 28(%esp), %edx\n"   /* user esp */
"  pushl $0x23\n"           /* user SS */
"  pushl %edx\n"            /* user ESP */
"  pushl $0x202\n"          /* EFLAGS (IF=1) */
"  pushl $0x1B\n"           /* user CS */
"  pushl %eax\n"            /* EIP */
"  xorl %eax, %eax\n"
"  xorl %ebx, %ebx\n"
"  xorl %ecx, %ecx\n"
"  xorl %edx, %edx\n"
"  xorl %esi, %esi\n"
"  xorl %edi, %edi\n"
"  xorl %ebp, %ebp\n"
"  iret\n"
".global elf_user_leave\n"
"elf_user_leave:\n"
"  movl 4(%esp), %eax\n"    /* return/exit code */
"  movl g_elf_kernel_esp, %esp\n"
"  popfl\n"
"  popl %edi\n"
"  popl %esi\n"
"  popl %ebx\n"
"  popl %ebp\n"
"  ret\n"
);

static void set_gdt_entry(int i, uint32_t base, uint32_t limit, uint8_t access, uint8_t gran) {
    g_gdt[i].limit_lo = (uint16_t)(limit & 0xFFFFu);
    g_gdt[i].base_lo  = (uint16_t)(base & 0xFFFFu);
    g_gdt[i].base_mid = (uint8_t)((base >> 16) & 0xFFu);
    g_gdt[i].access   = access;
    g_gdt[i].gran     = (uint8_t)(((limit >> 16) & 0x0Fu) | (gran & 0xF0u));
    g_gdt[i].base_hi  = (uint8_t)((base >> 24) & 0xFFu);
}

static void proc_init(void) {
    gdt_ptr_t gdtr;
    uint8_t *t = (uint8_t *)&g_tss;
    int i;
    if (g_proc_ready) return;
    for (i = 0; i < (int)sizeof(g_tss); i++) t[i] = 0;
    g_tss.esp0 = (uint32_t)(uintptr_t)(g_ring_stack + sizeof(g_ring_stack));
    g_tss.ss0 = 0x10;
    g_tss.iomap_base = (uint16_t)sizeof(g_tss);

    set_gdt_entry(0, 0, 0, 0, 0);
    set_gdt_entry(1, 0, 0xFFFFFu, 0x9A, 0xCF); /* 0x08 kernel code */
    set_gdt_entry(2, 0, 0xFFFFFu, 0x92, 0xCF); /* 0x10 kernel data */
    set_gdt_entry(3, 0, 0xFFFFFu, 0xFA, 0xCF); /* 0x18 user code   */
    set_gdt_entry(4, 0, 0xFFFFFu, 0xF2, 0xCF); /* 0x20 user data   */
    set_gdt_entry(5, (uint32_t)(uintptr_t)&g_tss, (uint32_t)sizeof(g_tss) - 1u, 0x89, 0x00);
    gdtr.limit = (uint16_t)(sizeof(g_gdt) - 1);
    gdtr.base = (uint32_t)(uintptr_t)g_gdt;

    __asm__ __volatile__(
        "lgdt %0\n\t"
        "movw $0x10, %%ax\n\t"
        "movw %%ax, %%ds\n\t"
        "movw %%ax, %%es\n\t"
        "movw %%ax, %%fs\n\t"
        "movw %%ax, %%gs\n\t"
        "movw %%ax, %%ss\n\t"
        "movw $0x28, %%ax\n\t"
        "ltr %%ax\n\t"
        : : "m"(gdtr) : "eax", "memory");
    g_proc_ready = 1;
}

static int cpu_has_pse(void) {
    uint32_t a, b, c, d;
    __asm__ __volatile__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1));
    (void)a; (void)b; (void)c;
    return (d & (1u << 3)) != 0;
}

static void pd_identity_init(void) {
    int i;
    if (g_pd_ready) return;
    for (i = 0; i < 1024; i++)
        g_pd[i] = ((uint32_t)i << 22) | PDE_SUPER_PS;
    g_pd_ready = 1;
}

static void reload_cr3(void) {
    __asm__ __volatile__("movl %0, %%cr3" : : "r"((uint32_t)(uintptr_t)g_pd) : "memory");
}

static void paging_enable(void) {
    uint32_t cr4, cr0;
    if (g_paging_on) return;
    pd_identity_init();
    __asm__ __volatile__("movl %%cr4, %0" : "=r"(cr4));
    cr4 |= (1u << 4); /* PSE */
    __asm__ __volatile__("movl %0, %%cr4" : : "r"(cr4) : "memory");
    reload_cr3();
    __asm__ __volatile__("movl %%cr0, %0" : "=r"(cr0));
    cr0 |= 0x80000000u; /* PG */
    __asm__ __volatile__("movl %0, %%cr0" : : "r"(cr0) : "memory");
    g_paging_on = 1;
}

static void invlpg(uint32_t addr) {
    __asm__ __volatile__("invlpg (%0)" : : "r"(addr) : "memory");
}

static int find_pt_slot(int pde) {
    int i;
    for (i = 0; i < PT_POOL_MAX; i++) {
        if (g_pt_used[i] && g_pt_pde[i] == (uint16_t)pde) return i;
    }
    for (i = 0; i < PT_POOL_MAX; i++) {
        if (!g_pt_used[i]) {
            int j;
            for (j = 0; j < 1024; j++) g_pt_pool[i][j] = 0;
            g_pt_used[i] = 1;
            g_pt_pde[i] = (uint16_t)pde;
            g_pd[pde] = ((uint32_t)(uintptr_t)g_pt_pool[i]) | PTE_FLAGS;
            return i;
        }
    }
    return -1;
}

static void reset_user_maps(void) {
    int i, j;
    for (i = 0; i < PT_POOL_MAX; i++) {
        if (!g_pt_used[i]) continue;
        for (j = 0; j < 1024; j++) g_pt_pool[i][j] = 0;
        g_pd[g_pt_pde[i]] = ((uint32_t)g_pt_pde[i] << 22) | PDE_SUPER_PS;
        g_pt_used[i] = 0;
    }
    if (g_paging_on) reload_cr3();
}

static int ensure_user_page(uint32_t addr) {
    uint32_t page = addr & ~0xFFFu;
    int pde, pte, slot;
    if (page < USER_BASE || page >= USER_LIMIT) return 0;
    pde = (int)(page >> 22);
    pte = (int)((page >> 12) & 0x3FFu);
    slot = find_pt_slot(pde);
    if (slot < 0) return 0;
    if ((g_pt_pool[slot][pte] & PDE_PRESENT) == 0) {
        g_pt_pool[slot][pte] = page | PTE_FLAGS;
        if (g_paging_on) invlpg(page);
    }
    return 1;
}

static int map_user_range(uint32_t start, uint32_t size) {
    uint32_t a, b;
    if (size == 0) return 1;
    if (start < USER_BASE || start >= USER_LIMIT) return 0;
    if (size > USER_LIMIT - start) return 0;
    a = start & ~0xFFFu;
    b = (start + size + 0xFFFu) & ~0xFFFu;
    if (b > USER_LIMIT) b = USER_LIMIT;
    while (a < b) {
        if (!ensure_user_page(a)) return 0;
        a += 0x1000u;
    }
    return 1;
}

static int user_range_ok(uint32_t addr, uint32_t len) {
    uint32_t a, end;
    if (len == 0) return 1;
    if (addr < USER_BASE || addr >= USER_LIMIT) return 0;
    if (len > USER_LIMIT - addr) return 0;
    a = addr & ~0xFFFu;
    end = addr + len;
    while (a < end) {
        int pde = (int)(a >> 22);
        uint32_t pde_val = g_pd[pde];
        uint32_t *pt;
        int pte;
        if ((pde_val & PDE_PRESENT) == 0 || (pde_val & PDE_PS)) return 0;
        pt = (uint32_t *)(uintptr_t)(pde_val & ~0xFFFu);
        pte = (int)((a >> 12) & 0x3FFu);
        if ((pt[pte] & PDE_PRESENT) == 0) return 0;
        a += 0x1000u;
    }
    return 1;
}

/* ----------------------------- ELF32 ------------------------------------- */
typedef struct __attribute__((packed)) {
    uint8_t  e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint32_t e_entry;
    uint32_t e_phoff;
    uint32_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} elf32_ehdr_t;

typedef struct __attribute__((packed)) {
    uint32_t p_type;
    uint32_t p_offset;
    uint32_t p_vaddr;
    uint32_t p_paddr;
    uint32_t p_filesz;
    uint32_t p_memsz;
    uint32_t p_flags;
    uint32_t p_align;
} elf32_phdr_t;

#define PT_LOAD 1u

static void msg_set(char *msg, int max, const char *s) {
    int i = 0;
    if (!msg || max <= 0) return;
    while (i < max - 1 && s && s[i]) { msg[i] = s[i]; i++; }
    msg[i] = 0;
}

static void msg_fault(char *msg, int max, uint32_t vec, uint32_t eip, uint32_t cr2) {
    if (!msg || max <= 0) return;
    msg[0] = 0;
    k_append(msg, "ELF fault: vec=");
    k_append_uint(msg, vec);
    k_append(msg, " eip=0x");
    {
        static const char hex[] = "0123456789ABCDEF";
        int i;
        for (i = 7; i >= 0; i--) k_append_ch(msg, hex[(eip >> (i * 4)) & 0xFu]);
    }
    k_append(msg, " cr2=0x");
    {
        static const char hex[] = "0123456789ABCDEF";
        int i;
        for (i = 7; i >= 0; i--) k_append_ch(msg, hex[(cr2 >> (i * 4)) & 0xFu]);
    }
}

int elf32_user_active(void) { return g_user_active; }

void elf32_handle_fault(uint32_t vec, uint32_t err, uint32_t eip, uint32_t cr2) {
    (void)err;
    g_elf_fault_vec = vec;
    g_elf_fault_eip = eip;
    g_elf_fault_cr2 = cr2;
    elf_user_leave(0xDEAD0000u | (vec & 0xFFu));
}

void elf32_user_exit(uint32_t code) {
    elf_user_leave(code);
}

uint32_t elf32_user_write(const char *buf, uint32_t len) {
    char tmp[TERM_MAX_COLS + 1];
    uint32_t n = 0, i;
    if (!g_user_active) return (uint32_t)-1;
    if (len > TERM_MAX_COLS) len = TERM_MAX_COLS;
    if (!buf || !user_range_ok((uint32_t)(uintptr_t)buf, len)) return (uint32_t)-1;
    for (i = 0; i < len && buf[i]; i++) tmp[n++] = buf[i];
    tmp[n] = 0;
    if (n) term_put(tmp, TC_GREEN);
    return n;
}

int elf32_run_in(uint8_t dir, const char *name, char *msg, int msg_max) {
    static uint8_t file[NWFS_MAX_SIZE];
    const elf32_ehdr_t *eh;
    uint16_t fsize = 0;
    uint32_t i, segs = 0, entry;
    int r, paging_now;

    if (msg && msg_max > 0) msg[0] = 0;
    if (!name || !name[0]) { msg_set(msg, msg_max, "elf: empty filename"); return 0; }
    r = nwfs_load_in(dir, name, file, NWFS_MAX_SIZE, &fsize);
    if (r == -1) { msg_set(msg, msg_max, "elf: file not found"); return 0; }
    if (r != 1) { msg_set(msg, msg_max, "elf: cannot read file"); return 0; }
    if (fsize < sizeof(elf32_ehdr_t)) { msg_set(msg, msg_max, "elf: file too small"); return 0; }

    eh = (const elf32_ehdr_t *)file;
    if (eh->e_ident[0] != 0x7F || eh->e_ident[1] != 'E' ||
        eh->e_ident[2] != 'L' || eh->e_ident[3] != 'F') {
        msg_set(msg, msg_max, "elf: bad magic");
        return 0;
    }
    if (eh->e_ident[4] != 1 || eh->e_ident[5] != 1) {
        msg_set(msg, msg_max, "elf: need ELF32 little-endian");
        return 0;
    }
    if (eh->e_machine != 3) { msg_set(msg, msg_max, "elf: not EM_386"); return 0; }
    if (eh->e_type != 2) { msg_set(msg, msg_max, "elf: not ET_EXEC"); return 0; }
    if (eh->e_phentsize != sizeof(elf32_phdr_t) || eh->e_phnum == 0 || eh->e_phnum > 32) {
        msg_set(msg, msg_max, "elf: bad program header table");
        return 0;
    }
    if (eh->e_phoff > fsize || (uint32_t)eh->e_phnum * sizeof(elf32_phdr_t) > (uint32_t)fsize - eh->e_phoff) {
        msg_set(msg, msg_max, "elf: phdr table out of range");
        return 0;
    }
    entry = eh->e_entry;
    if (entry < USER_BASE || entry >= USER_LIMIT) {
        msg_set(msg, msg_max, "elf: entry outside user range");
        return 0;
    }
    if (!cpu_has_pse()) { msg_set(msg, msg_max, "elf: CPU lacks PSE paging"); return 0; }

    /* Validate every PT_LOAD before touching memory. */
    for (i = 0; i < eh->e_phnum; i++) {
        const elf32_phdr_t *ph = (const elf32_phdr_t *)(file + eh->e_phoff + i * sizeof(elf32_phdr_t));
        if (ph->p_type != PT_LOAD) continue;
        if (ph->p_memsz == 0) continue;
        if (ph->p_filesz > ph->p_memsz) { msg_set(msg, msg_max, "elf: filesz > memsz"); return 0; }
        if (ph->p_offset > fsize || ph->p_filesz > (uint32_t)fsize - ph->p_offset) {
            msg_set(msg, msg_max, "elf: segment outside file");
            return 0;
        }
        if (ph->p_vaddr < USER_BASE || ph->p_vaddr >= USER_LIMIT ||
            ph->p_memsz > USER_LIMIT - ph->p_vaddr) {
            msg_set(msg, msg_max, "elf: segment outside user range");
            return 0;
        }
        segs++;
    }
    if (segs == 0) { msg_set(msg, msg_max, "elf: no loadable segments"); return 0; }

    proc_init();
    pd_identity_init();
    reset_user_maps();

    /* Map all segment pages and the user stack first. */
    for (i = 0; i < eh->e_phnum; i++) {
        const elf32_phdr_t *ph = (const elf32_phdr_t *)(file + eh->e_phoff + i * sizeof(elf32_phdr_t));
        if (ph->p_type != PT_LOAD || ph->p_memsz == 0) continue;
        if (!map_user_range(ph->p_vaddr, ph->p_memsz)) {
            msg_set(msg, msg_max, "elf: out of user page tables");
            return 0;
        }
    }
    if (!map_user_range(USER_STACK_TOP - USER_STACK_SIZE, USER_STACK_SIZE)) {
        msg_set(msg, msg_max, "elf: cannot map user stack");
        return 0;
    }
    if (g_paging_on) reload_cr3();

    /* Copy segment data and clear BSS, then zero the user stack. */
    for (i = 0; i < eh->e_phnum; i++) {
        const elf32_phdr_t *ph = (const elf32_phdr_t *)(file + eh->e_phoff + i * sizeof(elf32_phdr_t));
        uint8_t *dst;
        uint32_t j;
        if (ph->p_type != PT_LOAD || ph->p_memsz == 0) continue;
        dst = (uint8_t *)(uintptr_t)ph->p_vaddr;
        for (j = 0; j < ph->p_filesz; j++) dst[j] = file[ph->p_offset + j];
        for (; j < ph->p_memsz; j++) dst[j] = 0;
    }
    {
        uint8_t *stk = (uint8_t *)(uintptr_t)(USER_STACK_TOP - USER_STACK_SIZE);
        uint32_t j;
        for (j = 0; j < USER_STACK_SIZE; j++) stk[j] = 0;
    }

    paging_now = g_paging_on;
    if (!paging_now) paging_enable();

    g_elf_fault_vec = 0;
    g_elf_fault_cr2 = 0;
    g_elf_fault_eip = 0;
    g_user_active = 1;
    {
        uint32_t code = elf_user_enter(entry, USER_STACK_TOP - 16u);
        g_user_active = 0;
        if (g_elf_fault_vec) {
            msg_fault(msg, msg_max, g_elf_fault_vec, g_elf_fault_eip, g_elf_fault_cr2);
            return -1;
        }
        if (msg && msg_max > 0) {
            msg[0] = 0;
            k_append(msg, "ELF exited with code ");
            k_append_int(msg, (int)code);
        }
        return 1;
    }
}
