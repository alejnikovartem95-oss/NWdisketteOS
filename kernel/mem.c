#include "mem.h"

#define HEAP_START ((uint32_t)0x00400000u)
#define HEAP_END   ((uint32_t)0x08000000u) /* reserve 128..512 MB for ring-3 user space */
#define HEAP_SIZE  (HEAP_END - HEAP_START)
#define HEAP_MAGIC 0x4B484452u /* 'KHDR' */

typedef struct block_hdr {
    uint32_t magic;
    uint32_t size;      /* payload size */
    uint8_t  free;
    uint8_t  pad[3];
    struct block_hdr *next;
} block_hdr_t;

static block_hdr_t *g_heap_head = 0;
static uint32_t g_heap_total = 0;
static uint32_t g_heap_used  = 0;

static uint32_t align8(uint32_t v){ return (v + 7u) & ~7u; }

void kmalloc_init(void)
{
    g_heap_head = (block_hdr_t*)HEAP_START;
    g_heap_head->magic = HEAP_MAGIC;
    g_heap_head->size = HEAP_SIZE - sizeof(block_hdr_t);
    g_heap_head->free = 1;
    g_heap_head->next = 0;
    g_heap_total = g_heap_head->size;
    g_heap_used = 0;
}

static void split_block(block_hdr_t *b, uint32_t size)
{
    uint32_t remain;
    size = align8(size);
    if (b->size <= size + sizeof(block_hdr_t) + 8) return;
    remain = b->size - size - sizeof(block_hdr_t);
    {
        block_hdr_t *n = (block_hdr_t*)((uint8_t*)b + sizeof(block_hdr_t) + size);
        n->magic = HEAP_MAGIC;
        n->size = remain;
        n->free = 1;
        n->next = b->next;
        b->next = n;
        b->size = size;
    }
}

void *kmalloc(uint32_t size)
{
    block_hdr_t *b;
    if (!g_heap_head) kmalloc_init();
    if (size == 0) size = 1;
    size = align8(size);
    for (b = g_heap_head; b; b = b->next) {
        if (b->magic != HEAP_MAGIC) return 0;
        if (b->free && b->size >= size) {
            split_block(b, size);
            b->free = 0;
            g_heap_used += b->size;
            return (void*)((uint8_t*)b + sizeof(block_hdr_t));
        }
    }
    return 0;
}

static void coalesce(void)
{
    block_hdr_t *b = g_heap_head;
    while (b && b->next) {
        if (b->free && b->next->free && b->next->magic == HEAP_MAGIC) {
            b->size += sizeof(block_hdr_t) + b->next->size;
            b->next = b->next->next;
        } else {
            b = b->next;
        }
    }
}

void kfree(void *ptr)
{
    block_hdr_t *b;
    if (!ptr) return;
    b = (block_hdr_t*)((uint8_t*)ptr - sizeof(block_hdr_t));
    if (b->magic != HEAP_MAGIC) return;
    if (b->free) return;
    b->free = 1;
    if (g_heap_used >= b->size) g_heap_used -= b->size;
    else g_heap_used = 0;
    coalesce();
}

void kmem_stats(uint32_t *total_bytes, uint32_t *used_bytes, uint32_t *free_bytes)
{
    uint32_t used = 0, freeb = 0;
    block_hdr_t *b;
    if (!g_heap_head) kmalloc_init();
    for (b = g_heap_head; b; b = b->next) {
        if (b->free) freeb += b->size;
        else used += b->size;
    }
    g_heap_used = used;
    if (total_bytes) *total_bytes = g_heap_total;
    if (used_bytes) *used_bytes = used;
    if (free_bytes) *free_bytes = freeb;
}
