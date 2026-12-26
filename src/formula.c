/*
 * formula.c - Evaluador de fórmulas numéricas y parser de referencias.
 *
 * Funcionamiento general:
 * - Este módulo interpreta expresiones de hoja de cálculo SIN el '=' inicial.
 *   Por ejemplo, si la celda contiene "=A1+2*3", sheet.c llama a este módulo
 *   con la cadena "A1+2*3".
 * - El evaluador soporta valores numéricos y de texto: números, literales
 *   "texto", referencias a celdas, paréntesis, operadores + - * / y de
 *   comparación (=, <>, <, <=, >, >=), y funciones registradas en FUNC_DEFS
 *   (SUM/MIN/MAX/AVG/COUNT/ABS/ROUND/POW/SQRT/MOD/IF). IF puede devolver
 *   texto y evalúa solo la rama tomada (lazy evaluation).
 * - La evaluación se hace con un parser recursivo descendente:
 *     parse_comparison -> comparaciones (menor precedencia; punto de entrada)
 *     parse_expr       -> suma/resta
 *     parse_term       -> multiplicación/división
 *     parse_primary    -> número, referencia, función, paréntesis, signo unario
 * - Los errores no abortan el programa: se guardan en el Parser y al final
 *   formula_eval() devuelve un Value de tipo TYPE_ERR (#DIV/0!, #VALUE!, etc.).
 *
 * Cuándo se usa (desde sheet.c):
 * 1) sheet_set_input(): cuando se asigna una fórmula a una celda, se llama a
 *    formula_eval() para recorrer la expresión y recolectar referencias
 *    (RefList). Esas referencias se usan para armar el grafo de dependencias
 *    (sources/targets) y saber qué recalcular. El Value calculado en esta pasada
 *    se descarta.
 * 2) eval_cell(): cuando una celda sucia debe recalcularse, se llama a
 *    formula_eval() para obtener el Value real (TYPE_NUM o TYPE_ERR). En esta
 *    pasada también podría recolectar refs, pero sheet.c pasa un RefList
 *    temporal que luego libera porque las dependencias ya fueron registradas.
 */
#include "formula.h"
#include "formula_internal.h"
#include "formula_functions.h"
#include "config.h"
#include "util.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REF_INIT_CAP    8
#define REF_GROW_FACTOR 2
#define ALPHABET_SIZE   26
#define COLNAME_BUF_SIZE 16
#define MAX_FIXED_ARGS  8

/* Inicializa una lista de referencias vacía.
 * Se usa antes de pasar refs a formula_eval() o antes de acumular referencias. */
void
reflist_init(RefList *reflist)
{
	reflist->refs = NULL;
	reflist->count = 0;
	reflist->cap = 0;
}

/* Agrega una referencia (fila, columna) al final de la lista, creciendo el
 * buffer si hace falta. Se llama desde parse_primary() cada vez que se
 * encuentra una referencia válida como A1 dentro de una fórmula. */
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

/* Libera la memoria de la lista y la deja en estado vacío.
 * Se llama cuando la lista temporal de refs ya no se necesita. */
void
reflist_free(RefList *reflist)
{
	free(reflist->refs);
	reflist->refs = NULL;
	reflist->count = reflist->cap = 0;
}

/* Parsea una referencia de celda estilo hoja de cálculo: A1, B2, $A$1, $A1, A$1.
 *
 * - text: puntero al inicio de la posible referencia.
 * - end: si parsea bien, queda apuntando al primer carácter no consumido.
 * - row_out/col_out: devuelven índices 0-based (A1 -> col=0, row=0).
 *
 * Devuelve 0 en éxito y -1 si no hay una referencia válida.
 * Se usa desde parse_primary() durante la evaluación y también como utilidad
 * general para reconocer refs. */
int
parse_cell_ref_parts(const char *text, const char **end,
                     int *row_out, int *col_out,
                     int *col_abs, int *row_abs)
{
	const char *cursor = text;
	const char *col_start;
	const char *row_start;
	size_t col_len;
	long row_number;
	int col_index = 0;

	/* 1. Columna: letras opcionalmente precedidas por '$'. */
	*col_abs = 0;
	if (*cursor == '$') {
		*col_abs = 1;
		cursor++;
	}
	col_start = cursor;
	while (isalpha((unsigned char)*cursor))
		cursor++;
	col_len = (size_t)(cursor - col_start);
	if (col_len == 0 || col_len > MAX_COL_NAME_LEN)
		return -1;

	/* 2. Fila: dígitos obligatorios, opcionalmente precedidos por '$'. */
	*row_abs = 0;
	if (*cursor == '$') {
		*row_abs = 1;
		cursor++;
	}
	row_start = cursor;
	if (!isdigit((unsigned char)*cursor))
		return -1;
	while (isdigit((unsigned char)*cursor))
		cursor++;
	/* Si sigue una letra, no era una ref completa (ej. "A1B"). */
	if (isalpha((unsigned char)*cursor))
		return -1;

	/* 3. Conversión y validación de índices. */
	for (size_t index = 0; index < col_len; index++) {
		char letter = (char)toupper((unsigned char)col_start[index]);

		col_index = col_index * ALPHABET_SIZE + (letter - 'A' + 1);
	}
	col_index -= 1;
	if (col_index > MAX_COL)
		return -1;

	row_number = strtol(row_start, NULL, 10);
	if (row_number <= 0 || row_number > MAX_ROW + 1)
		return -1;

	/* 4. Resultado. */
	*col_out = col_index;
	*row_out = (int)row_number - 1;
	*end = cursor;
	return 0;
}

int
parse_cell_ref(const char *text, const char **end, int *row_out, int *col_out)
{
	int col_abs = 0;
	int row_abs = 0;

	return parse_cell_ref_parts(text, end, row_out, col_out, &col_abs, &row_abs);
}

int
parse_range(const char *text, int *row0, int *col0, int *row1, int *col1)
{
	const char *cursor = text;
	const char *end = NULL;
	int start_row;
	int start_col;
	int end_row;
	int end_col;

	if (parse_cell_ref(cursor, &end, &start_row, &start_col) != 0)
		return -1;
	if (!end || *end != ':')
		return -1;
	cursor = end + 1;
	if (parse_cell_ref(cursor, &end, &end_row, &end_col) != 0)
		return -1;
	if (!end || *end != '\0')
		return -1;

	*row0 = start_row < end_row ? start_row : end_row;
	*row1 = start_row < end_row ? end_row : start_row;
	*col0 = start_col < end_col ? start_col : end_col;
	*col1 = start_col < end_col ? end_col : start_col;
	return 0;
}

static void
append_str(char *dst, size_t dst_size, size_t *pos, const char *src, size_t len)
{
	if (*pos + 1 >= dst_size)
		return;
	if (len > dst_size - 1 - *pos)
		len = dst_size - 1 - *pos;
	memcpy(dst + *pos, src, len);
	*pos += len;
	dst[*pos] = '\0';
}

static void
append_ref(char *dst, size_t dst_size, size_t *pos,
           int row, int col, int col_abs, int row_abs)
{
	char name[COLNAME_BUF_SIZE];
	char tmp[32];

	col_to_name(col, name, sizeof(name));
	if (col_abs && row_abs)
		snprintf(tmp, sizeof(tmp), "$%s$%d", name, row + 1);
	else if (col_abs)
		snprintf(tmp, sizeof(tmp), "$%s%d", name, row + 1);
	else if (row_abs)
		snprintf(tmp, sizeof(tmp), "%s$%d", name, row + 1);
	else
		snprintf(tmp, sizeof(tmp), "%s%d", name, row + 1);
	append_str(dst, dst_size, pos, tmp, strlen(tmp));
}

/* Copia una comilla o un carácter de literal "..." tal cual, consumiendo
 * también el carácter escapado tras '\' para no reescribir refs dentro de
 * cadenas (ej. "A1" o "a\"B2\""). */
static void
copy_string_char(const char **cursor, int *in_string,
                 char *dst, size_t dst_size, size_t *out_pos)
{
	char character = **cursor;

	if (character == '"')
		*in_string = !*in_string;
	append_str(dst, dst_size, out_pos, *cursor, 1);
	(*cursor)++;
	if (*in_string && character == '\\' && **cursor != '\0') {
		append_str(dst, dst_size, out_pos, *cursor, 1);
		(*cursor)++;
	}
}

/* Mapea una referencia a su nueva posición.
 * Devuelve 1 si debe reescribirse; 0 si se conserva el texto original
 * (fuera del área copiada o fuera de los límites de la hoja). */
typedef int (*RefMapFn)(int row, int col, int col_abs, int row_abs,
                        int *new_row, int *new_col, void *ctx);

/* Recorre una fórmula y reescribe sus referencias según map_ref.
 * Los literales "..." se copian tal cual, sin reescribir refs. */
static void
rewrite_refs(const char *src, char *dst, size_t dst_size,
             RefMapFn map_ref, void *ctx)
{
	size_t out_pos = 0;
	const char *cursor;
	int in_string = 0;

	if (!dst || dst_size == 0)
		return;
	dst[0] = '\0';
	if (!src)
		return;
	cursor = src;
	while (*cursor != '\0') {
		const char *end = NULL;
		int row, col, col_abs, row_abs;

		if (in_string || *cursor == '"') {
			copy_string_char(&cursor, &in_string, dst, dst_size, &out_pos);
			continue;
		}

		if (parse_cell_ref_parts(cursor, &end, &row, &col, &col_abs, &row_abs) == 0) {
			int new_row = row;
			int new_col = col;

			if (map_ref(row, col, col_abs, row_abs, &new_row, &new_col, ctx))
				append_ref(dst, dst_size, &out_pos, new_row, new_col, col_abs, row_abs);
			else
				append_str(dst, dst_size, &out_pos, cursor, (size_t)(end - cursor));
			cursor = end;
		} else {
			append_str(dst, dst_size, &out_pos, cursor, 1);
			cursor++;
		}
	}
}

typedef struct {
	int row_delta;
	int col_delta;
} ShiftRefsCtx;

static int
map_shift_ref(int row, int col, int col_abs, int row_abs,
              int *new_row, int *new_col, void *ctx)
{
	ShiftRefsCtx *shift = ctx;
	int target_row = row_abs ? row : row + shift->row_delta;
	int target_col = col_abs ? col : col + shift->col_delta;

	if (target_row < 0 || target_row > MAX_ROW || target_col < 0 || target_col > MAX_COL)
		return 0;
	*new_row = target_row;
	*new_col = target_col;
	return 1;
}

void
formula_shift_refs(const char *src, char *dst, size_t dst_size,
                   int row_delta, int col_delta)
{
	ShiftRefsCtx ctx = { row_delta, col_delta };

	rewrite_refs(src, dst, dst_size, map_shift_ref, &ctx);
}

typedef struct {
	int src_row0, src_col0, src_row1, src_col1;
	int dst_row0, dst_col0;
} RemapRefsCtx;

static int
map_remap_ref(int row, int col, int col_abs, int row_abs,
              int *new_row, int *new_col, void *ctx)
{
	RemapRefsCtx *remap = ctx;
	int target_row, target_col;

	if (row < remap->src_row0 || row > remap->src_row1 ||
	    col < remap->src_col0 || col > remap->src_col1)
		return 0;
	target_row = row_abs ? row : remap->dst_row0 + (row - remap->src_row0);
	target_col = col_abs ? col : remap->dst_col0 + (col - remap->src_col0);
	if (target_row < 0 || target_row > MAX_ROW ||
	    target_col < 0 || target_col > MAX_COL)
		return 0;
	*new_row = target_row;
	*new_col = target_col;
	return 1;
}

void
formula_remap_refs(const char *src, char *dst, size_t dst_size,
                   int src_row0, int src_col0, int src_row1, int src_col1,
                   int dst_row0, int dst_col0)
{
	RemapRefsCtx ctx = { src_row0, src_col0, src_row1, src_col1,
	                     dst_row0, dst_col0 };

	rewrite_refs(src, dst, dst_size, map_remap_ref, &ctx);
}

typedef struct {
	int row0;
	int row1;
	int col0;
	int col1;
	const int *row_map;
} RemapRowsCtx;

static int
map_remap_row_ref(int row, int col, int col_abs, int row_abs,
                  int *new_row, int *new_col, void *ctx)
{
	RemapRowsCtx *remap = ctx;
	int target_row;

	(void)col_abs;
	if (row < remap->row0 || row > remap->row1 ||
	    col < remap->col0 || col > remap->col1)
		return 0;
	target_row = row_abs ? row : remap->row_map[row - remap->row0];
	if (target_row < 0 || target_row > MAX_ROW)
		return 0;
	*new_row = target_row;
	*new_col = col;
	return 1;
}

void
formula_remap_rows(const char *src, char *dst, size_t dst_size,
                   int row0, int row1, int col0, int col1,
                   const int *row_map)
{
	RemapRowsCtx ctx = { row0, row1, col0, col1, row_map };

	rewrite_refs(src, dst, dst_size, map_remap_row_ref, &ctx);
}

typedef struct {
	int row0;
	int row1;
	int col0;
	int col1;
	const int *row_map;
	int row_delta;
} RemapRowsMoveCtx;

static int
map_remap_row_move_ref(int row, int col, int col_abs, int row_abs,
                       int *new_row, int *new_col, void *ctx)
{
	RemapRowsMoveCtx *remap = ctx;
	int target_row;
	int target_col = col;

	(void)col_abs;

	if (row >= remap->row0 && row <= remap->row1 &&
	    col >= remap->col0 && col <= remap->col1) {
		target_row = row_abs ? row : remap->row_map[row - remap->row0];
	} else {
		target_row = row_abs ? row : row + remap->row_delta;
	}
	if (target_row < 0 || target_row > MAX_ROW || target_col < 0 || target_col > MAX_COL)
		return 0;
	*new_row = target_row;
	*new_col = target_col;
	return 1;
}

void
formula_remap_rows_for_move(const char *src, char *dst, size_t dst_size,
                            int row0, int row1, int col0, int col1,
                            const int *row_map, int src_row, int dest_row)
{
	RemapRowsMoveCtx ctx = { row0, row1, col0, col1, row_map, dest_row - src_row };

	rewrite_refs(src, dst, dst_size, map_remap_row_move_ref, &ctx);
}

ExprValue
expr_num(double num)
{
	ExprValue value;

	value.num = num;
	value.text = NULL;
	return value;
}

void
expr_value_free(ExprValue *value)
{
	free(value->text);
	value->text = NULL;
	value->num = 0;
}

int
text_to_number(const char *text, double *out)
{
	char *end = NULL;
	double number;

	if (!text || *text == '\0')
		return 0;
	number = strtod(text, &end);
	if (!end || end == text || *end != '\0')
		return 0;
	*out = number;
	return 1;
}

double
expr_to_number(Parser *parser, ExprValue *value)
{
	double number = value->num;

	if (value->text && !text_to_number(value->text, &number)) {
		set_err(parser, ERR_VALUE);
		number = 0;
	}
	expr_value_free(value);
	return number;
}

static ExprValue parse_expr(Parser *parser);

/* Avanza el cursor saltando espacios y tabs.
 * Se llama antes de leer tokens para tolerar espacios en la fórmula. */
void
skip_whitespace(Parser *parser)
{
	while (*parser->cursor == ' ' || *parser->cursor == '\t')
		parser->cursor++;
}

/* Registra el primer error de parseo/evaluación.
 * Los errores posteriores se ignoran para conservar la causa original.
 * En modo skip (rama descartada de IF) no se registran errores. */
void
set_err(Parser *parser, ErrCode code)
{
	if (parser->skip || parser->error)
		return;
	parser->error = 1;
	parser->errcode = code;
}

/* Parsea un número decimal usando strtod().
 * Se usa cuando parse_primary() ve un dígito o un punto. */
static ExprValue
parse_number(Parser *parser)
{
	char *end = NULL;
	double value = strtod(parser->cursor, &end);

	if (end == parser->cursor) {
		set_err(parser, ERR_GENERIC);
		return expr_num(0);
	}
	parser->cursor = end;
	return expr_num(value);
}

/* Parsea un literal de texto entre comillas dobles ("...").
 * Acepta los escapes \" y \\ dentro del literal. */
static ExprValue
parse_string(Parser *parser)
{
	char buffer[EDITBUF_SIZE];
	size_t length = 0;
	ExprValue value;

	parser->cursor++; /* consume '"' */
	while (*parser->cursor != '\0' && *parser->cursor != '"') {
		char character = *parser->cursor++;

		if (character == '\\' &&
		    (*parser->cursor == '"' || *parser->cursor == '\\'))
			character = *parser->cursor++;
		if (length + 1 >= sizeof(buffer)) {
			set_err(parser, ERR_GENERIC);
			break;
		}
		buffer[length++] = character;
	}
	if (*parser->cursor != '"') {
		set_err(parser, ERR_GENERIC);
		buffer[0] = '\0';
	} else {
		parser->cursor++; /* consume '"' */
	}
	buffer[length] = '\0';
	value = expr_num(0);
	value.text = estrdup(buffer);
	return value;
}

/* Devuelve el valor numérico de una celda referenciada (para rangos).
 * Reglas:
 * - inexistente o vacía => 0.0
 * - numérica => su valor
 * - error => propaga el error
 * - texto => intenta convertir a número; si no puede, #VALUE!
 *
 * Se usa al recorrer rangos en agregaciones, sin asignar memoria por celda. */
double
cell_numeric_value(Parser *parser, int row, int col)
{
	Cell *cell;

	if (parser->skip)
		return 0.0;
	cell = sheet_get_cell(parser->sheet, row, col);

	if (!cell || cell->value.type == TYPE_EMPTY)
		return 0.0;
	if (cell->value.type == TYPE_NUM)
		return cell->value.num;
	if (cell->value.type == TYPE_ERR) {
		set_err(parser, cell->value.error);
		return 0;
	}
	if (cell->value.type == TYPE_TEXT) {
		double number;
		const char *text = cell->value.text;

		if (!text)
			text = cell->formula;
		if (text_to_number(text, &number))
			return number;
		set_err(parser, ERR_VALUE);
		return 0;
	}
	return 0.0;
}

/* Valor de una referencia simple: numérico o texto (copia propia). */
static ExprValue
cell_value(Parser *parser, int row, int col)
{
	Cell *cell;

	if (parser->skip)
		return expr_num(0);
	cell = sheet_get_cell(parser->sheet, row, col);
	if (!cell || cell->value.type == TYPE_EMPTY)
		return expr_num(0);
	if (cell->value.type == TYPE_NUM)
		return expr_num(cell->value.num);
	if (cell->value.type == TYPE_ERR) {
		set_err(parser, cell->value.error);
		return expr_num(0);
	}
	if (cell->value.type == TYPE_TEXT) {
		ExprValue value = expr_num(0);
		const char *text = cell->value.text;

		if (!text && cell->formula)
			text = cell->formula;
		value.text = estrdup(text ? text : "");
		return value;
	}
	return expr_num(0);
}


/* Helper para funciones escalares: lee entre min_args y max_args en stack.
 * Devuelve la cantidad de argumentos leídos, o -1 si hubo error de sintaxis
 * o de aridad. No expande rangos (eso es trabajo de parse_aggregate). */
int
parse_fixed_args(Parser *parser, const char *after_name,
                 double *out_args, int min_args, int max_args)
{
	int argc = 0;

	if (max_args > MAX_FIXED_ARGS)
		max_args = MAX_FIXED_ARGS;
	parser->cursor = after_name;
	skip_whitespace(parser);
	if (*parser->cursor != '(') {
		set_err(parser, ERR_GENERIC);
		return -1;
	}
	parser->cursor++; /* consume '(' */
	skip_whitespace(parser);

	if (*parser->cursor == ')') {
		parser->cursor++;
		if (min_args > 0) {
			set_err(parser, ERR_GENERIC);
			return -1;
		}
		return 0;
	}

	for (;;) {
		ExprValue value;

		if (parser->skip) {
			/* En una rama descartada se recorren todos los args para
			 * registrar refs, sin imponer aridad ni hacer cálculos. */
			value = parse_comparison(parser);
			expr_value_free(&value);
		} else {
			if (argc >= max_args) {
				set_err(parser, ERR_GENERIC);
				return -1;
			}
			value = parse_comparison(parser);
			out_args[argc++] = expr_to_number(parser, &value);
			if (parser->error)
				return -1;
		}

		skip_whitespace(parser);
		if (*parser->cursor == ',') {
			parser->cursor++;
			continue;
		}
		if (*parser->cursor == ')') {
			parser->cursor++;
			break;
		}
		set_err(parser, ERR_GENERIC);
		return -1;
	}

	if (parser->skip)
		return -1;
	if (argc < min_args) {
		set_err(parser, ERR_GENERIC);
		return -1;
	}
	return argc;
}

/* Parsea un "primary": la unidad básica de una expresión.
 * Acepta:
 * - (expr)              -> subexpresión entre paréntesis
 * - +primary / -primary -> signo unario
 * - número              -> literal numérico
 * - "texto"             -> literal de texto
 * - FUNC(...)           -> función registrada en FUNC_DEFS
 * - referencia A1/$A$1  -> valor de otra celda (y registra la ref) */
static ExprValue
parse_primary(Parser *parser)
{
	skip_whitespace(parser);
	if (*parser->cursor == '(') {
		ExprValue value;

		parser->cursor++;
		value = parse_comparison(parser);
		skip_whitespace(parser);
		if (*parser->cursor == ')')
			parser->cursor++;
		else {
			expr_value_free(&value);
			set_err(parser, ERR_GENERIC);
		}
		return value;
	}
	if (*parser->cursor == '+') {
		double number;
		ExprValue value;

		parser->cursor++;
		value = parse_primary(parser);
		number = expr_to_number(parser, &value);
		return expr_num(number);
	}
	if (*parser->cursor == '-') {
		double number;
		ExprValue value;

		parser->cursor++;
		value = parse_primary(parser);
		number = expr_to_number(parser, &value);
		return expr_num(-number);
	}
	if (isdigit((unsigned char)*parser->cursor) || *parser->cursor == '.')
		return parse_number(parser);
	if (*parser->cursor == '"')
		return parse_string(parser);
	if (isalpha((unsigned char)*parser->cursor) || *parser->cursor == '$') {
		const char *ref_end = NULL;
		int row = 0;
		int col = 0;

		if (parse_cell_ref(parser->cursor, &ref_end, &row, &col) == 0) {
			/* Registra la dependencia aunque el valor se resuelva después. */
			if (parser->refs)
				reflist_push(parser->refs, row, col);
			parser->cursor = ref_end;
			return cell_value(parser, row, col);
		}

		{
			const char *after_name = NULL;
			const FuncDef *def = formula_find_func(parser->cursor, &after_name);

			if (def)
				return def->eval(parser, after_name);
		}
	}
	set_err(parser, ERR_GENERIC);
	return expr_num(0);
}

/* Parsea un término: maneja * y / (mayor precedencia que + y -).
 * Se llama desde parse_expr(). */
static ExprValue
parse_term(Parser *parser)
{
	ExprValue value = parse_primary(parser);

	for (;;) {
		char operator;
		ExprValue right;
		double left_number;
		double right_number;

		skip_whitespace(parser);
		operator = *parser->cursor;
		if (operator != '*' && operator != '/')
			break;
		parser->cursor++;
		right = parse_primary(parser);
		left_number = expr_to_number(parser, &value);
		right_number = expr_to_number(parser, &right);
		if (parser->error)
			break;
		if (operator == '*') {
			value = expr_num(left_number * right_number);
		} else if (right_number == 0.0) {
			set_err(parser, ERR_DIV0);
			value = expr_num(0);
		} else {
			value = expr_num(left_number / right_number);
		}
	}
	return value;
}

/* Parsea una expresión: maneja + y - (menor precedencia aritmética). */
static ExprValue
parse_expr(Parser *parser)
{
	ExprValue value = parse_term(parser);

	for (;;) {
		char operator;
		ExprValue right;
		double left_number;
		double right_number;

		skip_whitespace(parser);
		operator = *parser->cursor;
		if (operator != '+' && operator != '-')
			break;
		parser->cursor++;
		right = parse_term(parser);
		left_number = expr_to_number(parser, &value);
		right_number = expr_to_number(parser, &right);
		if (parser->error)
			break;
		value = expr_num(operator == '+' ? left_number + right_number :
		                                   left_number - right_number);
	}
	return value;
}

/* Operadores de comparación: menor precedencia que + y -; devuelven 1.0 o 0.0.
 * Se usan en la condición de IF (ej. =IF(A1="si", 1, 0)). */
typedef enum {
	CMP_EQ, CMP_NE, CMP_LT, CMP_LE, CMP_GT, CMP_GE
} ComparisonOp;

static int
compare_order(ComparisonOp operator, int order)
{
	switch (operator) {
	case CMP_EQ: return order == 0;
	case CMP_NE: return order != 0;
	case CMP_LT: return order < 0;
	case CMP_LE: return order <= 0;
	case CMP_GT: return order > 0;
	case CMP_GE: return order >= 0;
	}
	return 0;
}

/* Reconoce un operador de comparación (=, <>, !=, <, <=, >, >=) y avanza
 * el cursor. Devuelve 1 si encontró uno, 0 en caso contrario. */
static int
parse_comparison_op(const char **cursor, ComparisonOp *operator)
{
	if (strncmp(*cursor, "<=", 2) == 0) {
		*operator = CMP_LE;
		*cursor += 2;
	} else if (strncmp(*cursor, ">=", 2) == 0) {
		*operator = CMP_GE;
		*cursor += 2;
	} else if (strncmp(*cursor, "<>", 2) == 0 ||
	           strncmp(*cursor, "!=", 2) == 0) {
		*operator = CMP_NE;
		*cursor += 2;
	} else if (**cursor == '=') {
		*operator = CMP_EQ;
		(*cursor)++;
	} else if (**cursor == '<') {
		*operator = CMP_LT;
		(*cursor)++;
	} else if (**cursor == '>') {
		*operator = CMP_GT;
		(*cursor)++;
	} else {
		return 0;
	}
	return 1;
}

/* Parsea comparaciones (=, <>, !=, <, <=, >, >=).
 * Es el punto de entrada del parser recursivo (llamado por formula_eval,
 * argumentos de funciones y paréntesis). */
ExprValue
parse_comparison(Parser *parser)
{
	ExprValue left = parse_expr(parser);

	for (;;) {
		const char *cursor;
		ComparisonOp operator;
		ExprValue right;
		int result;

		skip_whitespace(parser);
		cursor = parser->cursor;
		if (!parse_comparison_op(&cursor, &operator))
			break;
		parser->cursor = cursor;
		right = parse_expr(parser);
		if (left.text || right.text) {
			/* Texto vs texto: orden lexicográfico; texto vs número:
			 * nunca son iguales y el texto va después (como en Excel). */
			int order;

			if (left.text && right.text)
				order = strcmp(left.text, right.text);
			else
				order = left.text ? 1 : -1;
			result = compare_order(operator, order);
			expr_value_free(&left);
			expr_value_free(&right);
		} else {
			double left_number = expr_to_number(parser, &left);
			double right_number = expr_to_number(parser, &right);
			int order = (left_number > right_number) -
			            (left_number < right_number);

			result = compare_order(operator, order);
		}
		if (parser->error)
			break;
		left = expr_num((double)result);
	}
	return left;
}

/* Punto de entrada público: evalúa una expresión (sin '=') y escribe el
 * resultado en out.
 *
 * - sheet: hoja usada para resolver referencias.
 * - expr: texto de la expresión, por ejemplo "A1+B2*2" o 'IF(A1>0,"si","no")'.
 * - out: Value de salida (se inicializa siempre). Queda TYPE_NUM, TYPE_TEXT,
 *   TYPE_ERR o TYPE_EMPTY (si expr es NULL/vacía).
 * - refs: si no es NULL, recibe las referencias encontradas durante el parseo.
 *
 * También marca error si sobra texto al final de la expresión o si el resultado
 * numérico no es finito (overflow/NaN). */
void
formula_eval(Sheet *sheet, const char *expr, Value *out, RefList *refs)
{
	Parser parser;
	ExprValue value;

	out->type = TYPE_EMPTY;
	out->num = 0;
	out->text = NULL;
	out->text_owned = 0;
	out->error = ERR_NONE;
	if (!expr)
		return;

	parser.sheet = sheet;
	parser.cursor = expr;
	parser.refs = refs;
	parser.skip = 0;
	parser.error = 0;
	parser.errcode = ERR_NONE;
	skip_whitespace(&parser);
	if (*parser.cursor == '\0')
		return;

	value = parse_comparison(&parser);
	skip_whitespace(&parser);
	/* Si quedó texto sin consumir, la expresión es inválida (ej. "=1 2"). */
	if (!parser.error && *parser.cursor != '\0')
		set_err(&parser, ERR_GENERIC);

	if (parser.error) {
		expr_value_free(&value);
		out->type = TYPE_ERR;
		out->error = parser.errcode ? parser.errcode : ERR_GENERIC;
		return;
	}
	if (value.text) {
		out->type = TYPE_TEXT;
		out->text = value.text; /* transfiere la propiedad */
		out->text_owned = 1;
		out->num = 0;
		return;
	}
	if (!isfinite(value.num)) {
		out->type = TYPE_ERR;
		out->error = ERR_NUM;
		return;
	}
	out->type = TYPE_NUM;
	out->num = value.num;
}
