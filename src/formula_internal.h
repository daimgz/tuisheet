#ifndef FORMULA_INTERNAL_H
#define FORMULA_INTERNAL_H

#include "formula.h"
#include "sheet.h"

#include <stddef.h>

extern const char *ERR_GENERIC;
extern const char *ERR_DIV0;
extern const char *ERR_VALUE;
extern const char *ERR_NUM;

typedef struct {
	Sheet *sheet;
	const char *cursor;
	RefList *refs;
	int skip;
	int error;
	const char *errstr;
} Parser;

typedef struct {
	double num;
	char *text;
} ExprValue;

ExprValue expr_num(double num);
void expr_value_free(ExprValue *value);
int text_to_number(const char *text, double *out);
double expr_to_number(Parser *parser, ExprValue *value);
void skip_whitespace(Parser *parser);
void set_err(Parser *parser, const char *message);
ExprValue parse_comparison(Parser *parser);
int parse_fixed_args(Parser *parser, const char *after_name,
                     double *out_args, int min_args, int max_args);
int parse_cell_ref(const char *text, const char **end,
                   int *row_out, int *col_out);
int parse_cell_ref_parts(const char *text, const char **end,
                         int *row_out, int *col_out,
                         int *col_abs, int *row_abs);
double cell_numeric_value(Parser *parser, int row, int col);
void reflist_push(RefList *reflist, int row, int col);

typedef struct FuncDef FuncDef;
struct FuncDef {
	const char *name;
	ExprValue (*eval)(Parser *parser, const char *after_name);
};

#endif
