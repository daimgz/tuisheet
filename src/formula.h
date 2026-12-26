#ifndef FORMULA_H
#define FORMULA_H

#include "sheet.h"
#include <stddef.h>

typedef struct {
	int row;
	int col;
} CellRef;

typedef struct {
	CellRef *refs;
	int count;
	int cap;
} RefList;

void reflist_init(RefList *reflist);
void reflist_push(RefList *reflist, int row, int col);
void reflist_free(RefList *reflist);

/* Evaluate an expression without the leading '='. Always leaves out ready
 * to use; errors are represented as TYPE_ERR. If refs is not NULL, it receives
 * the referenced cells (may be empty). */
void formula_eval(Sheet *sheet, const char *expr, Value *out, RefList *refs);

/* Parse A1 or $B$2. Returns 0 on success. */
int parse_cell_ref(const char *text, const char **end, int *row_out, int *col_out);
/* Parse A1:B2 range. Returns 0 on success and normalizes to min/max corners. */
int parse_range(const char *text, int *row0, int *col0, int *row1, int *col1);
/* Rewrites formula refs by delta (for copy/paste). Respects $ absolutes. */
void formula_shift_refs(const char *src, char *dst, size_t dst_size, int row_delta, int col_delta);
/* Remaps refs pointing inside [src_row0..src_row1]x[src_col0..src_col1] to destination starting at (dst_row0,dst_col0). Used for cut/move. */
void formula_remap_refs(const char *src, char *dst, size_t dst_size,
                        int src_row0, int src_col0, int src_row1, int src_col1,
                        int dst_row0, int dst_col0);
/* Remaps refs inside a rectangular range using a row permutation map.
 * row_map[row - row0] gives the destination row. Columns are unchanged. */
void formula_remap_rows(const char *src, char *dst, size_t dst_size,
                        int row0, int row1, int col0, int col1,
                        const int *row_map);
/* Remaps refs in a formula that moved from src_row to dest_row within a
 * row-sorted table. Refs inside the table follow row_map; refs outside the
 * table shift by the formula's row delta (Excel cut/paste behavior). */
void formula_remap_rows_for_move(const char *src, char *dst, size_t dst_size,
                                 int row0, int row1, int col0, int col1,
                                 const int *row_map, int src_row, int dest_row);

#endif
