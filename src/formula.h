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

void reflist_init(RefList *r);
void reflist_push(RefList *r, int row, int col);
void reflist_free(RefList *r);
void reflist_unique(RefList *r);

/* Evaluate an expression without the leading '='. Always leaves out ready
 * to use; errors are represented as TYPE_ERR. If refs is not NULL, it receives
 * the referenced cells (may be empty). */
void formula_eval(Sheet *s, const char *expr, Value *out, RefList *refs);

/* Parse A1 or $B$2. Returns 0 on success. */
int parse_cell_ref(const char *p, const char **end, int *row, int *col);

#endif
