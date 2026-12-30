#ifndef NW_PS2_H
#define NW_PS2_H

#include <stdint.h>

/* Isolated i8042 / PS/2 keyboard and mouse module. */

/* Early boot: initialize only the keyboard. Keeps IRQ12 masked and AUX
 * (mouse) bytes are discarded so the Boot Menu can never be stalled. */
void ps2_kbd_init(void);

/* Called once when entering the graphical shell: enable the AUX port,
 * configure the mouse for 100 Hz, save Command Byte, unmask IRQs and sti. */
void ps2_mouse_init_gui(void);

/* Non-blocking GUI poll: up to 16 bytes per call, atomic against IRQ1/12,
 * demultiplexed by the i8042 AUX status bit (0x20). */
void ps2_gui_poll(void);

/* Text-mode / Boot Menu keyboard-only poll. Reads bytes safely and drops
 * any AUX bytes; never touches the mouse state or enables IRQ12. */
void ps2_kbd_poll(void);

/* Discard pending AUX bytes (status bit 0x20) from the i8042 output buffer. */
void ps2_drain_aux(void);

/* POST diagnostic: send keyboard echo (0xEE) and verify the same byte comes
 * back. Returns 1 on success, 0 if the controller/keyboard did not answer. */
int ps2_post_test(void);

/* POST diagnostic: verify i8042 response, IRQ1/IRQ12 configuration + PIC masks,
 * keyboard echo and AUX/mouse ACK. Fills detail[] and returns 1 on success. */
int ps2_input_health_check(char *detail, int detail_cap);

/* Ensure IRQ1 (keyboard) and IRQ12 (aux/mouse) are unmasked in the PIC. */
void ps2_unmask_input_irqs(void);

/* Request a system reset through the i8042 controller. Never returns. */
__attribute__((noreturn))
void ps2_system_reset(void);

#endif
