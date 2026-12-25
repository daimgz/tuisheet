#ifndef SHEET_H
#define SHEET_H

#include <stddef.h>
#include "config.h"

typedef enum {
	TYPE_EMPTY = 0,
	TYPE_NUM,
	TYPE_TEXT,
	TYPE_ERR
} ValType;

typedef struct {
	ValType type;
	double num;
	char *text; /* TYPE_TEXT/TYPE_ERR text; may be NULL for shared formula text */
	unsigned char text_owned;
} Value;

typedef struct Cell Cell;
struct Cell {
	int row;
	int col;
	char *formula; /* raw input; NULL means empty */
	Value value;
	unsigned char bg_red;
	unsigned char bg_green;
	unsigned char bg_blue;
	unsigned char has_bg;
	unsigned char fg_red;
	unsigned char fg_green;
	unsigned char fg_blue;
	unsigned char has_fg;

	Cell **sources;
	int source_count;
	int source_cap;
	Cell **targets;
	int target_count;
	int target_cap;
	unsigned char dirty;
	unsigned char visiting;
	Cell *next;
};

typedef struct {
	Cell **buckets;
	int nbuckets;
	int count;
	int max_row;
	int max_col;
	unsigned char col_widths[MAX_COL + 1];
} Sheet;

void sheet_init(Sheet *sheet);
void sheet_free(Sheet *sheet);
Cell *sheet_get_cell(Sheet *sheet, int row, int col);
Cell *sheet_set_input(Sheet *sheet, int row, int col, const char *input);
void sheet_ensure_size(Sheet *sheet, int row, int col);
const char *sheet_cell_display(const Cell *cell, char *buffer, size_t bufsize);

void col_to_name(int col, char *out, size_t outsz); /* 0 -> A */
void sheet_value_free(Value *value);
int sheet_get_col_width(const Sheet *sheet, int col);
void sheet_set_col_width(Sheet *sheet, int col, int width);
void sheet_set_cell_bg(Sheet *sheet, int row, int col, unsigned char red, unsigned char green, unsigned char blue);
void sheet_clear_cell_bg(Sheet *sheet, int row, int col);
void sheet_set_cell_fg(Sheet *sheet, int row, int col, unsigned char red, unsigned char green, unsigned char blue);
void sheet_clear_cell_fg(Sheet *sheet, int row, int col);

#endif
