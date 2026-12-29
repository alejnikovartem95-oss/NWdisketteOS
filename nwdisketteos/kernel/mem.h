#ifndef NW_MEM_H
#define NW_MEM_H

#include <stdint.h>

void  kmalloc_init(void);
void *kmalloc(uint32_t size);
void  kfree(void *ptr);
void  kmem_stats(uint32_t *total_bytes, uint32_t *used_bytes, uint32_t *free_bytes);

#endif
