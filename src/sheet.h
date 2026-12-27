#ifndef SHEET_H
#define SHEET_H

#include <stddef.h>
#include "cell.h"
#include "config.h"

typedef void (*SheetFormulaRewriteFn)(void *ctx, int row, int col,
                                      const char *before, const char *after);

typedef enum {
	FILTER_EQ = 0,
	FILTER_NE,
	FILTER_GT,
	FILTER_LT,
	FILTER_GE,
	FILTER_LE,
	FILTER_CONTAINS,
	FILTER_STARTS,
	FILTER_ENDS,
	FILTER_BLANK,
	FILTER_NOT_BLANK
} FilterOp;

typedef struct {
	int col;
	FilterOp op;
	char value[256];
} FilterRule;

typedef struct {
	FilterRule *rules;
	int rule_count;
	int rule_cap;
	int active;
	int row0;
	int row1;
	int col0;
	int col1;
	int ui_active;
	int ui_criteria_row;
	int dirty;
} SheetFilters;

typedef struct {
	Cell **buckets;
	int nbuckets;
	int count;
	int max_row;
	int max_col;
	unsigned char col_widths[MAX_COL + 1];
	unsigned char row_hidden[MAX_ROW + 1];
	unsigned char col_hidden[MAX_COL + 1];
	SheetFilters filters;
} Sheet;

void sheet_init(Sheet *sheet);
void sheet_free(Sheet *sheet);
Cell *sheet_get_cell(Sheet *sheet, int row, int col);
Cell *sheet_set_input(Sheet *sheet, int row, int col, const char *input);
void sheet_ensure_size(Sheet *sheet, int row, int col);

void col_to_name(int col, char *out, size_t outsz); /* 0 -> A */
int sheet_get_col_width(const Sheet *sheet, int col);
void sheet_set_col_width(Sheet *sheet, int col, int width);
void sheet_set_cell_bg(Sheet *sheet, int row, int col, unsigned char red, unsigned char green, unsigned char blue);
void sheet_clear_cell_bg(Sheet *sheet, int row, int col);
void sheet_set_cell_fg(Sheet *sheet, int row, int col, unsigned char red, unsigned char green, unsigned char blue);
void sheet_clear_cell_fg(Sheet *sheet, int row, int col);
void sheet_set_row_hidden(Sheet *sheet, int row, int hidden);
int sheet_is_row_hidden(const Sheet *sheet, int row);
void sheet_clear_hidden_rows(Sheet *sheet);
void sheet_set_col_hidden(Sheet *sheet, int col, int hidden);
int sheet_is_col_hidden(const Sheet *sheet, int col);
void sheet_clear_hidden_cols(Sheet *sheet);
void sheet_filter_clear(Sheet *sheet);
int sheet_filter_add(Sheet *sheet, int col, FilterOp op, const char *value);
void sheet_filter_set_range(Sheet *sheet, int row0, int col0, int row1, int col1);
void sheet_filter_set_ui(Sheet *sheet, int row0, int col0, int row1, int col1,
                         int criteria_row);
void sheet_filter_apply(Sheet *sheet);
int sheet_filter_rule_count(const Sheet *sheet);
void sheet_remap_refs_outside_range(Sheet *sheet,
                                    int src_row0, int src_col0,
                                    int src_row1, int src_col1,
                                    int dst_row0, int dst_col0,
                                    SheetFormulaRewriteFn on_rewrite,
                                    void *ctx);
void sheet_remap_refs_row_map_outside_range(Sheet *sheet,
                                            int row0, int row1,
                                            int col0, int col1,
                                            const int *row_map,
                                            SheetFormulaRewriteFn on_rewrite,
                                            void *ctx);

#endif
