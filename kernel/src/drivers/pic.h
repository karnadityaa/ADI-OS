#ifndef PIC_H
#define PIC_H

#include <stdint.h>

void pic_init(void);
void pic_send_eoi(uint8_t irq);
void pic_set_mask(uint8_t irq);
void pic_clear_mask(uint8_t irq);

uint16_t pic_get_mask(void);
uint8_t pic_read_irr(void);
uint8_t pic_read_isr(void);
uint8_t pic_read_imcr(void);

#endif
