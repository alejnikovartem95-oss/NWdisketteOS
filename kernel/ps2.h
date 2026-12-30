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

#endif
