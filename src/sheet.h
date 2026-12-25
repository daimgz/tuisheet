#ifndef SHEET_H
#define SHEET_H

#include <stddef.h>
#include "cell.h"
#include "config.h"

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
