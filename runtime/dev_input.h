#ifndef IVALICE_DEV_INPUT_H
#define IVALICE_DEV_INPUT_H
#include <stdint.h>
/* Physical lower-screen coordinates. A released contact has down=0. */
typedef struct DevTouch {uint8_t down,x,y;} DevTouch;
typedef struct DevInput {uint16_t key_control[2],rcnt,buttons;uint8_t pen_irq_low;} DevInput;
enum {DEV_BUTTON_A=1u,DEV_BUTTON_B=2u,DEV_BUTTON_SELECT=4u,DEV_BUTTON_START=8u,
      DEV_BUTTON_RIGHT=16u,DEV_BUTTON_LEFT=32u,DEV_BUTTON_UP=64u,DEV_BUTTON_DOWN=128u,
      DEV_BUTTON_R=256u,DEV_BUTTON_L=512u,DEV_BUTTON_X=1024u,DEV_BUTTON_Y=2048u};
#ifdef __cplusplus
extern "C" {
#endif
void dev_input_reset(DevInput*);
int dev_input_address(uint32_t);
int dev_input_read(const DevInput*,unsigned,uint32_t,unsigned,uint32_t*);
int dev_input_write(DevInput*,unsigned,uint32_t,unsigned,uint32_t);
/* Pressed bits are active high here; guest registers remain active low.
 * Returns per-CPU keypad IRQ requests on false-to-true selected-key matches.
 * X/Y and the touchscreen do not participate in keypad IRQ matching. */
int dev_input_set_buttons(DevInput*,uint32_t,uint32_t[2]);
#ifdef __cplusplus
}
#endif
#endif
