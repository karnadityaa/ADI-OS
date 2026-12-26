#ifndef SERIAL_H
#define SERIAL_H

#include <stdbool.h>
#include <stdint.h>

void serial_init(void);
bool serial_is_initialized(void);
void serial_putc(char c);
void serial_print(const char *str);
void serial_print_hex(uint64_t value);

#endif
