#ifndef SHEET_H
#define SHEET_H

#include <stddef.h>

typedef enum {
	TYPE_EMPTY = 0,
	TYPE_NUM,
	TYPE_TEXT,
	TYPE_ERR
} ValType;

typedef struct {
	ValType type;
	double num;
	char *text; /* owns the text when type is TYPE_TEXT or TYPE_ERR */
} Value;

typedef struct Cell Cell;
struct Cell {
	int row;
	int col;
	char *formula; /* raw input; NULL means empty */
	Value value;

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
} Sheet;

void sheet_init(Sheet *sheet);
void sheet_free(Sheet *sheet);
Cell *sheet_get_cell(Sheet *sheet, int row, int col);
Cell *sheet_set_input(Sheet *sheet, int row, int col, const char *input);
void sheet_ensure_size(Sheet *sheet, int row, int col);
const char *sheet_cell_display(const Cell *cell, char *buffer, size_t bufsize);

void col_to_name(int col, char *out, size_t outsz); /* 0 -> A */
void sheet_value_free(Value *value);

#endif
