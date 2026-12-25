#include "sheet.h"
#include "formula.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SHEET_BUCKETS    1024
#define TARGETS_INIT_CAP    4
#define TARGETS_GROW_FACTOR 2
#define COLNAME_TMP      16
#define ALPHABET_SIZE    26
#define HASH_ROW_MUL     131542391u
#define HASH_COL_MUL     2654435761u
#define NUM_INT_LIMIT    1e15

static unsigned int
hash_rc(int row, int col)
{
	unsigned int hash = (unsigned int)row * HASH_ROW_MUL ^
	                    (unsigned int)col * HASH_COL_MUL;
	return hash;
}

static void
value_init(Value *value)
{
	value->type = TYPE_EMPTY;
	value->num = 0.0;
	value->text = NULL;
	value->text_owned = 0;
}

void
sheet_value_free(Value *value)
{
	if (value->text_owned && value->text)
		free(value->text);
	value->text = NULL;
	value->text_owned = 0;
	value->type = TYPE_EMPTY;
	value->num = 0.0;
}

static Cell *
cell_new(int row, int col)
{
	Cell *cell = ecalloc(1, sizeof(Cell));

	cell->row = row;
	cell->col = col;
	value_init(&cell->value);
	return cell;
}

static void
cell_free(Cell *cell)
{
	if (!cell)
		return;
	free(cell->formula);
	sheet_value_free(&cell->value);
	free(cell->sources);
	free(cell->targets);
	free(cell);
}

static void sheet_remove_empty_cell(Sheet *sheet, Cell *cell);

void
sheet_init(Sheet *sheet)
{
	sheet->nbuckets = SHEET_BUCKETS;
	sheet->buckets = ecalloc((size_t)sheet->nbuckets, sizeof(Cell *));
	sheet->count = 0;
	sheet->max_row = 0;
	sheet->max_col = 0;
	for (int col = 0; col <= MAX_COL; col++)
		sheet->col_widths[col] = (unsigned char)DEFAULT_COL_WIDTH;
}

int
sheet_get_col_width(const Sheet *sheet, int col)
{
	if (!sheet || col < 0 || col > MAX_COL)
		return DEFAULT_COL_WIDTH;
	return (int)sheet->col_widths[col];
}

void
sheet_set_col_width(Sheet *sheet, int col, int width)
{
	if (!sheet || col < 0 || col > MAX_COL)
		return;
	if (width < MIN_COL_WIDTH)
		width = MIN_COL_WIDTH;
	if (width > MAX_COL_WIDTH)
		width = MAX_COL_WIDTH;
	sheet->col_widths[col] = (unsigned char)width;
}

void
sheet_ensure_size(Sheet *sheet, int row, int col)
{
	if (row > sheet->max_row)
		sheet->max_row = row;
	if (col > sheet->max_col)
		sheet->max_col = col;
}

void
sheet_free(Sheet *sheet)
{
	if (!sheet || !sheet->buckets)
		return;
	for (int bucket = 0; bucket < sheet->nbuckets; bucket++) {
		Cell *cell = sheet->buckets[bucket];

		while (cell) {
			Cell *next = cell->next;
			cell_free(cell);
			cell = next;
		}
	}
	free(sheet->buckets);
	sheet->buckets = NULL;
	sheet->count = 0;
}

Cell *
sheet_get_cell(Sheet *sheet, int row, int col)
{
	unsigned int bucket = hash_rc(row, col) % (unsigned int)sheet->nbuckets;

	for (Cell *cell = sheet->buckets[bucket]; cell; cell = cell->next) {
		if (cell->row == row && cell->col == col)
			return cell;
	}
	return NULL;
}

static Cell *
sheet_get_or_create_cell(Sheet *sheet, int row, int col)
{
	unsigned int bucket;
	Cell *cell = sheet_get_cell(sheet, row, col);

	if (cell)
		return cell;

	bucket = hash_rc(row, col) % (unsigned int)sheet->nbuckets;
	cell = cell_new(row, col);
	if (!cell)
		return NULL;
	cell->next = sheet->buckets[bucket];
	sheet->buckets[bucket] = cell;
	sheet->count++;
	sheet_ensure_size(sheet, row, col);
	return cell;
}

void
sheet_set_cell_bg(Sheet *sheet, int row, int col, unsigned char red,
                  unsigned char green, unsigned char blue)
{
	Cell *cell = sheet_get_or_create_cell(sheet, row, col);

	if (!cell)
		return;
	cell->has_bg = 1;
	cell->bg_red = red;
	cell->bg_green = green;
	cell->bg_blue = blue;
}

void
sheet_clear_cell_bg(Sheet *sheet, int row, int col)
{
	Cell *cell = sheet_get_cell(sheet, row, col);

	if (!cell)
		return;
	cell->has_bg = 0;
	cell->bg_red = 0;
	cell->bg_green = 0;
	cell->bg_blue = 0;
	sheet_remove_empty_cell(sheet, cell);
}

void
sheet_set_cell_fg(Sheet *sheet, int row, int col, unsigned char red,
                  unsigned char green, unsigned char blue)
{
	Cell *cell = sheet_get_or_create_cell(sheet, row, col);

	if (!cell)
		return;
	cell->has_fg = 1;
	cell->fg_red = red;
	cell->fg_green = green;
	cell->fg_blue = blue;
}

void
sheet_clear_cell_fg(Sheet *sheet, int row, int col)
{
	Cell *cell = sheet_get_cell(sheet, row, col);

	if (!cell)
		return;
	cell->has_fg = 0;
	cell->fg_red = 0;
	cell->fg_green = 0;
	cell->fg_blue = 0;
	sheet_remove_empty_cell(sheet, cell);
}

static void
remove_target(Cell *source_cell, Cell *target_cell)
{
	for (int index = 0; index < source_cell->target_count; index++) {
		if (source_cell->targets[index] == target_cell) {
			source_cell->targets[index] =
				source_cell->targets[source_cell->target_count - 1];
			source_cell->target_count--;
			return;
		}
	}
}

static void
add_target(Cell *source_cell, Cell *target_cell)
{
	for (int index = 0; index < source_cell->target_count; index++) {
		if (source_cell->targets[index] == target_cell)
			return;
	}
	if (source_cell->target_count == source_cell->target_cap) {
		int newcap = source_cell->target_cap ?
		             source_cell->target_cap * TARGETS_GROW_FACTOR :
		             TARGETS_INIT_CAP;

		source_cell->targets = erealloc(source_cell->targets,
		                                 (size_t)newcap * sizeof(Cell *));
		source_cell->target_cap = newcap;
	}
	source_cell->targets[source_cell->target_count++] = target_cell;
}

static void
clear_sources(Cell *cell)
{
	for (int index = 0; index < cell->source_count; index++)
		remove_target(cell->sources[index], cell);
	cell->source_count = 0;
}

static int
cell_is_empty(const Cell *cell)
{
	return (!cell->formula || cell->formula[0] == '\0') &&
	       cell->value.type == TYPE_EMPTY &&
	       !cell->has_bg && !cell->has_fg &&
	       cell->source_count == 0 && cell->target_count == 0;
}

static void
sheet_remove_empty_cell(Sheet *sheet, Cell *cell)
{
	unsigned int bucket;
	Cell **link;

	if (!sheet || !cell || !cell_is_empty(cell))
		return;
	bucket = hash_rc(cell->row, cell->col) % (unsigned int)sheet->nbuckets;
	link = &sheet->buckets[bucket];
	while (*link && *link != cell)
		link = &(*link)->next;
	if (!*link)
		return;
	*link = cell->next;
	cell->next = NULL;
	if (sheet->count > 0)
		sheet->count--;
	cell_free(cell);
}

static void
set_sources(Sheet *sheet, Cell *cell, RefList *refs)
{
	clear_sources(cell);
	if (refs->count == 0)
		return;
	if (cell->source_cap < refs->count) {
		cell->sources = erealloc(cell->sources,
		                          (size_t)refs->count * sizeof(Cell *));
		cell->source_cap = refs->count;
	}
	for (int index = 0; index < refs->count; index++) {
		Cell *source_cell = sheet_get_or_create_cell(sheet,
		                                             refs->refs[index].row,
		                                             refs->refs[index].col);

		if (!source_cell)
			continue;
		cell->sources[cell->source_count++] = source_cell;
		add_target(source_cell, cell);
	}
}

static void
mark_dirty(Cell *cell)
{
	if (!cell || cell->dirty)
		return;
	cell->dirty = 1;
	for (int index = 0; index < cell->target_count; index++)
		mark_dirty(cell->targets[index]);
}

static void
eval_cell(Sheet *sheet, Cell *cell)
{
	if (!cell)
		return;
	if (cell->visiting) {
		sheet_value_free(&cell->value);
		cell->value.type = TYPE_ERR;
		cell->value.text = estrdup("#CYCLE!");
		cell->value.text_owned = 1;
		return;
	}
	if (!cell->dirty)
		return;
	cell->visiting = 1;

	for (int index = 0; index < cell->source_count; index++) {
		if (cell->sources[index]->dirty)
			eval_cell(sheet, cell->sources[index]);
	}

	sheet_value_free(&cell->value);
	value_init(&cell->value);

	if (!cell->formula || cell->formula[0] == '\0') {
		cell->dirty = 0;
		cell->visiting = 0;
		return;
	}

	if (cell->formula[0] == '=') {
		RefList refs;

		reflist_init(&refs);
		formula_eval(sheet, cell->formula + 1, &cell->value, &refs);
		reflist_free(&refs);
	} else {
		char *end = NULL;
		double number = strtod(cell->formula, &end);

		if (end != cell->formula && *end == '\0') {
			cell->value.type = TYPE_NUM;
			cell->value.num = number;
		} else {
			cell->value.type = TYPE_TEXT;
			cell->value.text = NULL;
			cell->value.text_owned = 0;
		}
	}

	cell->dirty = 0;
	cell->visiting = 0;
}

static void
eval_dirty_targets(Sheet *sheet, Cell *cell)
{
	for (int index = 0; index < cell->target_count; index++) {
		Cell *target_cell = cell->targets[index];

		if (target_cell->dirty)
			eval_cell(sheet, target_cell);
		eval_dirty_targets(sheet, target_cell);
	}
}

Cell *
sheet_set_input(Sheet *sheet, int row, int col, const char *input)
{
	Cell *cell = sheet_get_or_create_cell(sheet, row, col);

	if (!cell)
		return NULL;

	free(cell->formula);
	cell->formula = NULL;
	if (input && input[0] != '\0')
		cell->formula = estrdup(input);

	clear_sources(cell);
	if (cell->formula && cell->formula[0] == '=') {
		RefList refs;
		Value tmp;

		reflist_init(&refs);
		value_init(&tmp);
		formula_eval(sheet, cell->formula + 1, &tmp, &refs);
		sheet_value_free(&tmp);
		reflist_unique(&refs);
		set_sources(sheet, cell, &refs);
		reflist_free(&refs);
	}

	mark_dirty(cell);
	eval_cell(sheet, cell);
	eval_dirty_targets(sheet, cell);
	sheet_remove_empty_cell(sheet, cell);
	sheet_ensure_size(sheet, row, col);
	return sheet_get_cell(sheet, row, col);
}

void
col_to_name(int col, char *out, size_t outsz)
{
	char tmp[COLNAME_TMP];
	int count = 0;
	int current = col;
	size_t written = 0;

	if (outsz == 0)
		return;
	do {
		tmp[count++] = (char)('A' + (current % ALPHABET_SIZE));
		current = current / ALPHABET_SIZE - 1;
	} while (current >= 0 && count < (int)sizeof(tmp));
	while (count > 0 && written + 1 < outsz)
		out[written++] = tmp[--count];
	out[written] = '\0';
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
sheet_cell_display(const Cell *cell, char *buffer, size_t bufsize)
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
		return cell->value.text ? cell->value.text : "#ERR!";
	default:
		if (bufsize)
			buffer[0] = '\0';
		return buffer;
	}
}
