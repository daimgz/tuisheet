#include "formula_functions.h"
#include "util.h"

#include <ctype.h>
#include <math.h>

static int
match_func_name(const char *cursor, const FuncDef *def, const char **after_name)
{
	const char *name = def->name;
	size_t index = 0;

	while (name[index] != '\0') {
		if (toupper((unsigned char)cursor[index]) != name[index])
			return 0;
		index++;
	}
	if (isalpha((unsigned char)cursor[index]) || cursor[index] == '_')
		return 0;
	*after_name = cursor + index;
	return 1;
}

static const FuncDef FUNC_DEFS[] = {
	{ "SUM",   fn_sum },
	{ "MIN",   fn_min },
	{ "MAX",   fn_max },
	{ "AVG",   fn_avg },
	{ "COUNT", fn_count },
	{ "ABS",   fn_abs },
	{ "ROUND", fn_round },
	{ "POW",   fn_pow },
	{ "SQRT",  fn_sqrt },
	{ "MOD",   fn_mod },
	{ "IF",    fn_if },
};

const FuncDef *
formula_find_func(const char *cursor, const char **after_name)
{
	size_t count = sizeof(FUNC_DEFS) / sizeof(FUNC_DEFS[0]);

	for (size_t index = 0; index < count; index++) {
		if (match_func_name(cursor, &FUNC_DEFS[index], after_name))
			return &FUNC_DEFS[index];
	}
	return NULL;
}

ExprValue
fn_abs(Parser *parser, const char *after_name)
{
	double args[1];

	if (parse_fixed_args(parser, after_name, args, 1, 1) < 0)
		return expr_num(0);
	return expr_num(fabs(args[0]));
}

ExprValue
fn_round(Parser *parser, const char *after_name)
{
	double args[2];
	int argc = parse_fixed_args(parser, after_name, args, 1, 2);
	double decimals, factor;

	if (argc < 0)
		return expr_num(0);
	decimals = (argc == 2) ? args[1] : 0.0;
	factor = pow(10.0, decimals);
	return expr_num(round(args[0] * factor) / factor);
}

ExprValue
fn_pow(Parser *parser, const char *after_name)
{
	double args[2];

	if (parse_fixed_args(parser, after_name, args, 2, 2) < 0)
		return expr_num(0);
	return expr_num(pow(args[0], args[1]));
}

ExprValue
fn_sqrt(Parser *parser, const char *after_name)
{
	double args[1];

	if (parse_fixed_args(parser, after_name, args, 1, 1) < 0)
		return expr_num(0);
	if (args[0] < 0.0) {
		set_err(parser, ERR_NUM);
		return expr_num(0);
	}
	return expr_num(sqrt(args[0]));
}

ExprValue
fn_mod(Parser *parser, const char *after_name)
{
	double args[2];

	if (parse_fixed_args(parser, after_name, args, 2, 2) < 0)
		return expr_num(0);
	if (args[1] == 0.0) {
		set_err(parser, ERR_DIV0);
		return expr_num(0);
	}
	return expr_num(fmod(args[0], args[1]));
}

typedef void (*AggStepFn)(double *acc, int *count, double value);
typedef double (*AggDoneFn)(double acc, int count, Parser *parser);

typedef struct {
	AggStepFn step;
	AggDoneFn done;
	double acc;
	int count;
} AggState;

static void
agg_state_init(AggState *state, AggStepFn step, AggDoneFn done)
{
	state->step = step;
	state->done = done;
	state->acc = 0.0;
	state->count = 0;
}

/* Recorre un rango rectangular y aplica cada valor al agregador. */
static void
apply_range(Parser *parser, int first_row, int first_col, AggState *state)
{
	const char *end = NULL;
	int last_row = 0;
	int last_col = 0;
	int row_start;
	int row_end;
	int col_start;
	int col_end;

	skip_whitespace(parser);
	if (*parser->cursor != ':') {
		set_err(parser, ERR_GENERIC);
		return;
	}
	parser->cursor++; /* consume ':' */
	skip_whitespace(parser);
	if (parse_cell_ref(parser->cursor, &end, &last_row, &last_col) != 0) {
		set_err(parser, ERR_GENERIC);
		return;
	}
	parser->cursor = end;

	row_start = MIN(first_row, last_row);
	row_end = MAX(first_row, last_row);
	col_start = MIN(first_col, last_col);
	col_end = MAX(first_col, last_col);

	for (int row = row_start; row <= row_end; row++) {
		for (int col = col_start; col <= col_end; col++) {
			if (parser->refs)
				reflist_push(parser->refs, row, col);
			if (!parser->skip)
				state->step(&state->acc, &state->count,
				            cell_numeric_value(parser, row, col));
			if (parser->error)
				return;
		}
	}
}

/* Evalúa un argumento: rango (A1:B2) o expresión normal. */
static void
parse_aggregate_arg(Parser *parser, AggState *state)
{
	const char *ref_end = NULL;
	int row = 0;
	int col = 0;

	skip_whitespace(parser);
	if ((isalpha((unsigned char)*parser->cursor) || *parser->cursor == '$') &&
	    parse_cell_ref(parser->cursor, &ref_end, &row, &col) == 0) {
		const char *after_ref = ref_end;

		while (*after_ref == ' ' || *after_ref == '\t')
			after_ref++;
		if (*after_ref == ':') {
			parser->cursor = ref_end;
			apply_range(parser, row, col, state);
			return;
		}
	}
	{
		ExprValue value = parse_comparison(parser);
		double number = expr_to_number(parser, &value);

		if (!parser->error && !parser->skip)
			state->step(&state->acc, &state->count, number);
	}
}

/* Parsea NAME(arg1, arg2, ...) y delega la acumulación en step/done. */
static ExprValue
parse_aggregate(Parser *parser, const char *after_name,
                AggStepFn step, AggDoneFn done)
{
	AggState state;

	agg_state_init(&state, step, done);
	parser->cursor = after_name;
	skip_whitespace(parser);
	if (*parser->cursor != '(') {
		set_err(parser, ERR_GENERIC);
		return expr_num(0);
	}
	parser->cursor++; /* consume '(' */
	skip_whitespace(parser);
	if (*parser->cursor == ')') {
		parser->cursor++;
		if (parser->skip)
			return expr_num(0);
		return expr_num(state.done(state.acc, state.count, parser));
	}

	for (;;) {
		parse_aggregate_arg(parser, &state);
		if (parser->error)
			return expr_num(0);
		skip_whitespace(parser);
		if (*parser->cursor == ',') {
			parser->cursor++;
			continue;
		}
		if (*parser->cursor == ')') {
			parser->cursor++;
			if (parser->skip)
				return expr_num(0);
			return expr_num(state.done(state.acc, state.count, parser));
		}
		set_err(parser, ERR_GENERIC);
		return expr_num(0);
	}
}

/* --- SUM --- */
static void
agg_sum_step(double *acc, int *count, double value)
{
	*acc += value;
	(*count)++;
}

static double
agg_sum_done(double acc, int count, Parser *parser)
{
	(void)count;
	(void)parser;
	return acc; /* SUM() vacío => 0 */
}

ExprValue
fn_sum(Parser *parser, const char *after_name)
{
	return parse_aggregate(parser, after_name, agg_sum_step, agg_sum_done);
}

/* --- MIN / MAX (comparten el done: vacío => #NUM!) --- */
static double
agg_num_done(double acc, int count, Parser *parser)
{
	if (count == 0) {
		set_err(parser, ERR_NUM);
		return 0;
	}
	return acc;
}

static void
agg_min_step(double *acc, int *count, double value)
{
	if (*count == 0 || value < *acc)
		*acc = value;
	(*count)++;
}

ExprValue
fn_min(Parser *parser, const char *after_name)
{
	return parse_aggregate(parser, after_name, agg_min_step, agg_num_done);
}

static void
agg_max_step(double *acc, int *count, double value)
{
	if (*count == 0 || value > *acc)
		*acc = value;
	(*count)++;
}

ExprValue
fn_max(Parser *parser, const char *after_name)
{
	return parse_aggregate(parser, after_name, agg_max_step, agg_num_done);
}

/* --- AVG (reusa agg_sum_step) --- */
static double
agg_avg_done(double acc, int count, Parser *parser)
{
	if (count == 0) {
		set_err(parser, ERR_NUM);
		return 0;
	}
	return acc / (double)count;
}

ExprValue
fn_avg(Parser *parser, const char *after_name)
{
	return parse_aggregate(parser, after_name, agg_sum_step, agg_avg_done);
}

/* --- COUNT: cantidad de valores evaluados (propaga errores como SUM) --- */
static void
agg_count_step(double *acc, int *count, double value)
{
	(void)acc;
	(void)value;
	(*count)++;
}

static double
agg_count_done(double acc, int count, Parser *parser)
{
	(void)acc;
	(void)parser;
	return (double)count;
}

ExprValue
fn_count(Parser *parser, const char *after_name)
{
	return parse_aggregate(parser, after_name, agg_count_step, agg_count_done);
}

/* Recorre una expresión sin evaluarla para registrar referencias.
 * Contrato: no propaga errores, restaura skip siempre y libera el valor. */
static void
parse_discarded_expr(Parser *parser)
{
	int previous_skip = parser->skip;
	ExprValue ignored;

	parser->skip = 1;
	ignored = parse_comparison(parser);
	parser->skip = previous_skip;
	expr_value_free(&ignored);
}

/* IF(cond, when_true[, when_false])
 * Contrato:
 * - La condición se evalúa siempre.
 * - Solo se evalúa la rama seleccionada.
 * - La rama descartada se recorre para registrar referencias.
 * - Los errores de la rama descartada no se propagan.
 * - El estado skip se restaura siempre.
 * - El ExprValue descartado se libera. */
ExprValue
fn_if(Parser *parser, const char *after_name)
{
	ExprValue cond_value;
	ExprValue result = expr_num(0);
	double cond;

	parser->cursor = after_name;
	skip_whitespace(parser);
	if (*parser->cursor != '(') {
		set_err(parser, ERR_GENERIC);
		return expr_num(0);
	}
	parser->cursor++; /* consume '(' */

	cond_value = parse_comparison(parser);
	cond = expr_to_number(parser, &cond_value);
	if (parser->error)
		return expr_num(0);

	skip_whitespace(parser);
	if (*parser->cursor != ',') {
		set_err(parser, ERR_GENERIC);
		return expr_num(0);
	}
	parser->cursor++; /* consume ',' */

	if (cond != 0.0) {
		result = parse_comparison(parser);
		if (parser->error) {
			expr_value_free(&result);
			return expr_num(0);
		}
		skip_whitespace(parser);
		if (*parser->cursor == ',') {
			parser->cursor++;
			parse_discarded_expr(parser);
		}
	} else {
		parse_discarded_expr(parser);
		skip_whitespace(parser);
		if (*parser->cursor == ',') {
			parser->cursor++;
			result = parse_comparison(parser);
			if (parser->error) {
				expr_value_free(&result);
				return expr_num(0);
			}
		}
	}

	skip_whitespace(parser);
	if (*parser->cursor != ')') {
		expr_value_free(&result);
		set_err(parser, ERR_GENERIC);
		return expr_num(0);
	}
	parser->cursor++; /* consume ')' */
	return result;
}
