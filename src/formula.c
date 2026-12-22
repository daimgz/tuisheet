#include "formula.h"
#include "config.h"
#include "util.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define REF_INIT_CAP    8
#define REF_GROW_FACTOR 2
#define ALPHABET_SIZE   26

static const char *ERR_GENERIC = "#ERR!";
static const char *ERR_DIV0    = "#DIV/0!";
static const char *ERR_VALUE   = "#VALUE!";
static const char *ERR_NUM     = "#NUM!";

void
reflist_init(RefList *reflist)
{
	reflist->refs = NULL;
	reflist->count = 0;
	reflist->cap = 0;
}

void
reflist_push(RefList *reflist, int row, int col)
{
	if (reflist->count == reflist->cap) {
		int newcap = reflist->cap ? reflist->cap * REF_GROW_FACTOR : REF_INIT_CAP;

		reflist->refs = erealloc(reflist->refs,
		                         (size_t)newcap * sizeof(CellRef));
		reflist->cap = newcap;
	}
	reflist->refs[reflist->count].row = row;
	reflist->refs[reflist->count].col = col;
	reflist->count++;
}

void
reflist_free(RefList *reflist)
{
	free(reflist->refs);
	reflist->refs = NULL;
	reflist->count = reflist->cap = 0;
}

void
reflist_unique(RefList *reflist)
{
	int write_index = 0;

	for (int read_index = 0; read_index < reflist->count; read_index++) {
		int duplicate = 0;

		for (int seen_index = 0; seen_index < write_index; seen_index++) {
			if (reflist->refs[seen_index].row == reflist->refs[read_index].row &&
			    reflist->refs[seen_index].col == reflist->refs[read_index].col) {
				duplicate = 1;
				break;
			}
		}
		if (!duplicate)
			reflist->refs[write_index++] = reflist->refs[read_index];
	}
	reflist->count = write_index;
}

int
parse_cell_ref(const char *text, const char **end, int *row_out, int *col_out)
{
	const char *cursor = text;
	const char *colstart;
	const char *rowstart;
	size_t collen;
	long row_number;
	int col_index = 0;

	if (*cursor == '$')
		cursor++;
	colstart = cursor;
	while (isalpha((unsigned char)*cursor))
		cursor++;
	collen = (size_t)(cursor - colstart);
	if (collen == 0 || collen > MAX_COL_NAME_LEN)
		return -1;
	if (*cursor == '$')
		cursor++;
	rowstart = cursor;
	if (!isdigit((unsigned char)*cursor))
		return -1;
	while (isdigit((unsigned char)*cursor))
		cursor++;
	if (isalpha((unsigned char)*cursor))
		return -1;

	for (size_t index = 0; index < collen; index++) {
		char letter = (char)toupper((unsigned char)colstart[index]);

		col_index = col_index * ALPHABET_SIZE + (letter - 'A' + 1);
	}
	col_index -= 1;
	if (col_index > MAX_COL)
		return -1;

	row_number = strtol(rowstart, NULL, 10);
	if (row_number <= 0 || row_number > MAX_ROW + 1)
		return -1;

	*col_out = col_index;
	*row_out = (int)row_number - 1;
	*end = cursor;
	return 0;
}

typedef struct {
	Sheet *sheet;
	const char *cursor;
	RefList *refs;
	int error;
	const char *errstr;
} Parser;

static void
skip_ws(Parser *parser)
{
	while (*parser->cursor == ' ' || *parser->cursor == '\t')
		parser->cursor++;
}

static double parse_expr(Parser *parser);

static void
set_err(Parser *parser, const char *message)
{
	if (!parser->error) {
		parser->error = 1;
		parser->errstr = message;
	}
}

static double
parse_number(Parser *parser)
{
	char *end = NULL;
	double value = strtod(parser->cursor, &end);

	if (end == parser->cursor) {
		set_err(parser, ERR_GENERIC);
		return 0;
	}
	parser->cursor = end;
	return value;
}

static double
parse_primary(Parser *parser)
{
	skip_ws(parser);
	if (*parser->cursor == '(') {
		double value;

		parser->cursor++;
		value = parse_expr(parser);
		skip_ws(parser);
		if (*parser->cursor == ')')
			parser->cursor++;
		else
			set_err(parser, ERR_GENERIC);
		return value;
	}
	if (*parser->cursor == '+') {
		parser->cursor++;
		return parse_primary(parser);
	}
	if (*parser->cursor == '-') {
		parser->cursor++;
		return -parse_primary(parser);
	}
	if (isdigit((unsigned char)*parser->cursor) || *parser->cursor == '.')
		return parse_number(parser);
	if (isalpha((unsigned char)*parser->cursor) || *parser->cursor == '$') {
		const char *end = NULL;
		int row = 0;
		int col = 0;

		if (parse_cell_ref(parser->cursor, &end, &row, &col) == 0) {
			Cell *cell;

			if (parser->refs)
				reflist_push(parser->refs, row, col);
			parser->cursor = end;
			cell = sheet_get_cell(parser->sheet, row, col);
			if (!cell || cell->value.type == TYPE_EMPTY)
				return 0.0;
			if (cell->value.type == TYPE_NUM)
				return cell->value.num;
			if (cell->value.type == TYPE_ERR) {
				set_err(parser, cell->value.text ? cell->value.text : ERR_GENERIC);
				return 0;
			}
			if (cell->value.type == TYPE_TEXT) {
				char *number_end = NULL;
				double number = strtod(cell->value.text ? cell->value.text : "",
				                       &number_end);

				if (number_end && number_end != cell->value.text && *number_end == '\0')
					return number;
				set_err(parser, ERR_VALUE);
				return 0;
			}
			return 0.0;
		}
	}
	set_err(parser, ERR_GENERIC);
	return 0;
}

static double
parse_term(Parser *parser)
{
	double value = parse_primary(parser);

	for (;;) {
		char op;
		double rhs;

		skip_ws(parser);
		op = *parser->cursor;
		if (op != '*' && op != '/')
			break;
		parser->cursor++;
		rhs = parse_primary(parser);
		if (op == '*') {
			value = value * rhs;
		} else if (rhs == 0.0) {
			set_err(parser, ERR_DIV0);
			value = 0;
		} else {
			value = value / rhs;
		}
	}
	return value;
}

static double
parse_expr(Parser *parser)
{
	double value = parse_term(parser);

	for (;;) {
		char op;
		double rhs;

		skip_ws(parser);
		op = *parser->cursor;
		if (op != '+' && op != '-')
			break;
		parser->cursor++;
		rhs = parse_term(parser);
		if (op == '+')
			value = value + rhs;
		else
			value = value - rhs;
	}
	return value;
}

void
formula_eval(Sheet *sheet, const char *expr, Value *out, RefList *refs)
{
	Parser parser;
	double value;

	out->type = TYPE_EMPTY;
	out->num = 0;
	out->text = NULL;
	if (!expr)
		return;

	parser.sheet = sheet;
	parser.cursor = expr;
	parser.refs = refs;
	parser.error = 0;
	parser.errstr = NULL;
	skip_ws(&parser);
	if (*parser.cursor == '\0')
		return;

	value = parse_expr(&parser);
	skip_ws(&parser);
	if (!parser.error && *parser.cursor != '\0')
		set_err(&parser, ERR_GENERIC);

	if (parser.error) {
		out->type = TYPE_ERR;
		out->text = estrdup(parser.errstr ? parser.errstr : ERR_GENERIC);
		out->num = 0;
		return;
	}
	if (!isfinite(value)) {
		out->type = TYPE_ERR;
		out->text = estrdup(ERR_NUM);
		return;
	}
	out->type = TYPE_NUM;
	out->num = value;
}
