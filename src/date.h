#ifndef DATE_H
#define DATE_H

#include <stddef.h>

int date_is_iso(const char *literal);
int date_shift_iso(const char *literal, int days, char *output,
                   size_t output_size);
int date_today_iso(char *output, size_t output_size);

#endif
