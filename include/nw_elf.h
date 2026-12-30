#ifndef NW_ELF_H
#define NW_ELF_H

#include <stdint.h>

/* Load an ELF32 executable from NWFS and run it in ring 3.
 * Returns 1 on normal exit, 0 if the image could not be loaded,
 * -1 if the user program faulted (message is filled in all cases). */
int elf32_run_in(uint8_t dir, const char *name, char *msg, int msg_max);

int  elf32_user_active(void);
void elf32_handle_fault(uint32_t vec, uint32_t err, uint32_t eip, uint32_t cr2)
    __attribute__((noreturn));
void elf32_user_exit(uint32_t code) __attribute__((noreturn));
uint32_t elf32_user_write(const char *buf, uint32_t len);

extern volatile uint32_t g_elf_fault_vec;
extern volatile uint32_t g_elf_fault_cr2;
extern volatile uint32_t g_elf_fault_eip;

#endif
