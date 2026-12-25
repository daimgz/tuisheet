#include "cell.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NUM_INT_LIMIT 1e15

const char *
err_code_text(ErrCode code)
{
	switch (code) {
	case ERR_DIV0:
		return "#DIV/0!";
	case ERR_VALUE:
		return "#VALUE!";
	case ERR_NUM:
		return "#NUM!";
	case ERR_CYCLE:
		return "#CYCLE!";
	case ERR_GENERIC:
	default:
		return "#ERR!";
	}
}

void
value_init(Value *value)
{
	value->type = TYPE_EMPTY;
	value->num = 0.0;
	value->text = NULL;
	value->text_owned = 0;
	value->error = ERR_NONE;
}

void
value_free(Value *value)
{
	if (value->text_owned && value->text)
		free(value->text);
	value->text = NULL;
	value->text_owned = 0;
	value->type = TYPE_EMPTY;
	value->num = 0.0;
	value->error = ERR_NONE;
}

Cell *
cell_new(int row, int col)
{
	Cell *cell = ecalloc(1, sizeof(Cell));

	cell->row = row;
	cell->col = col;
	value_init(&cell->value);
	return cell;
}

void
cell_free(Cell *cell)
{
	if (!cell)
		return;
	free(cell->formula);
	value_free(&cell->value);
	free(cell->sources);
	free(cell->targets);
	free(cell);
}

int
cell_has_content(const Cell *cell)
{
	if (!cell)
		return 0;
	return (cell->formula && cell->formula[0] != '\0') ||
	       cell->value.type != TYPE_EMPTY ||
	       cell->style.has_bg || cell->style.has_fg;
}

void
cell_reset_value(Cell *cell)
{
	if (!cell)
		return;
	value_free(&cell->value);
	value_init(&cell->value);
}

void
cell_set_num(Cell *cell, double number)
{
	if (!cell)
		return;
	cell->value.type = TYPE_NUM;
	cell->value.num = number;
}

void
cell_set_shared_text(Cell *cell)
{
	if (!cell)
		return;
	cell->value.type = TYPE_TEXT;
	cell->value.text = NULL;
	cell->value.text_owned = 0;
}

void
cell_set_error(Cell *cell, ErrCode code)
{
	if (!cell)
		return;
	value_free(&cell->value);
	cell->value.type = TYPE_ERR;
	cell->value.error = code;
}

CellStyle
cell_style(const Cell *cell)
{
	CellStyle empty;

	memset(&empty, 0, sizeof(empty));
	return cell ? cell->style : empty;
}

unsigned char
cell_has_bg(const Cell *cell)
{
	return cell ? cell->style.has_bg : 0;
}

void
cell_bg_color(const Cell *cell, unsigned char *red, unsigned char *green,
              unsigned char *blue)
{
	if (cell && cell->style.has_bg) {
		*red = cell->style.bg_red;
		*green = cell->style.bg_green;
		*blue = cell->style.bg_blue;
	} else {
		*red = 0;
		*green = 0;
		*blue = 0;
	}
}

unsigned char
cell_has_fg(const Cell *cell)
{
	return cell ? cell->style.has_fg : 0;
}

void
cell_fg_color(const Cell *cell, unsigned char *red, unsigned char *green,
              unsigned char *blue)
{
	if (cell && cell->style.has_fg) {
		*red = cell->style.fg_red;
		*green = cell->style.fg_green;
		*blue = cell->style.fg_blue;
	} else {
		*red = 0;
		*green = 0;
		*blue = 0;
	}
}

void
cell_set_bg(Cell *cell, unsigned char red, unsigned char green,
            unsigned char blue)
{
	if (!cell)
		return;
	cell->style.has_bg = 1;
	cell->style.bg_red = red;
	cell->style.bg_green = green;
	cell->style.bg_blue = blue;
}

void
cell_clear_bg(Cell *cell)
{
	if (!cell)
		return;
	cell->style.has_bg = 0;
	cell->style.bg_red = 0;
	cell->style.bg_green = 0;
	cell->style.bg_blue = 0;
}

void
cell_set_fg(Cell *cell, unsigned char red, unsigned char green,
            unsigned char blue)
{
	if (!cell)
		return;
	cell->style.has_fg = 1;
	cell->style.fg_red = red;
	cell->style.fg_green = green;
	cell->style.fg_blue = blue;
}

void
cell_clear_fg(Cell *cell)
{
	if (!cell)
		return;
	cell->style.has_fg = 0;
	cell->style.fg_red = 0;
	cell->style.fg_green = 0;
	cell->style.fg_blue = 0;
}

static void
format_number_display(double number, char *buffer, size_t buffer_size)
{
	char raw_number[64];
	const char *digits_cursor;
	size_t integer_digit_count = 0;
	size_t output_index = 0;
	int is_negative = 0;
	long long integer_value = (long long)number;

	if (buffer_size == 0)
		return;

	if ((double)integer_value == number &&
	    number < NUM_INT_LIMIT && number > -NUM_INT_LIMIT)
		snprintf(raw_number, sizeof(raw_number), "%lld", integer_value);
	else
		snprintf(raw_number, sizeof(raw_number), "%.10g", number);

	digits_cursor = raw_number;
	if (*digits_cursor == '-') {
		is_negative = 1;
		digits_cursor++;
	}

	while (digits_cursor[integer_digit_count] >= '0' &&
	       digits_cursor[integer_digit_count] <= '9')
		integer_digit_count++;

	if (is_negative && output_index + 1 < buffer_size)
		buffer[output_index++] = '-';

	for (size_t digit_index = 0; digit_index < integer_digit_count; digit_index++) {
		if (digit_index > 0 &&
		    ((integer_digit_count - digit_index) % 3) == 0) {
			if (output_index + 1 < buffer_size)
				buffer[output_index++] = ',';
		}
		if (output_index + 1 < buffer_size)
			buffer[output_index++] = digits_cursor[digit_index];
	}

	for (const char *suffix = digits_cursor + integer_digit_count;
	     *suffix != '\0'; suffix++) {
		if (output_index + 1 < buffer_size)
			buffer[output_index++] = *suffix;
	}
	buffer[output_index] = '\0';
}

const char *
cell_display(const Cell *cell, char *buffer, size_t bufsize)
{
	if (!cell) {
		if (bufsize)
			buffer[0] = '\0';
		return buffer;
	}
	switch (cell->value.type) {
	case TYPE_EMPTY:
		if (bufsize)
			buffer[0] = '\0';
		return buffer;
	case TYPE_NUM:
		format_number_display(cell->value.num, buffer, bufsize);
		return buffer;
	case TYPE_TEXT:
		if (cell->value.text)
			return cell->value.text;
		return (cell->formula && cell->formula[0] != '\0') ? cell->formula : "";
	case TYPE_ERR:
		return err_code_text(cell->value.error);
	default:
		if (bufsize)
			buffer[0] = '\0';
		return buffer;
	}
}
