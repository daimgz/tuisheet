#include "sheet.h"
#include "formula.h"
#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SHEET_BUCKETS       1024
#define TARGETS_INIT_CAP    4
#define TARGETS_GROW_FACTOR 2
#define COLNAME_TMP         16
#define ALPHABET_SIZE       26
#define HASH_ROW_MUL        131542391u
#define HASH_COL_MUL        2654435761u
#define REMAP_BUF_SIZE      512
#define CRITERIA_VALUE_SIZE 128

static int
ascii_case_contains(const char *text, const char *needle)
{
	if (!text)
		text = "";
	if (!needle)
		needle = "";
	for (; *text; text++) {
		const char *a = text;
		const char *b = needle;
		while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
			a++;
			b++;
		}
		if (!*b)
			return 1;
	}
	return needle[0] == '\0';
}

static int
ascii_case_equal(const char *a, const char *b)
{
	if (!a)
		a = "";
	if (!b)
		b = "";
	while (*a && *b) {
		if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
			return 0;
		a++;
		b++;
	}
	return *a == *b;
}

static int
ascii_case_starts(const char *text, const char *prefix)
{
	if (!text)
		text = "";
	if (!prefix)
		prefix = "";
	while (*text && *prefix) {
		if (tolower((unsigned char)*text) != tolower((unsigned char)*prefix))
			return 0;
		text++;
		prefix++;
	}
	return *prefix == '\0';
}

static int
ascii_case_ends(const char *text, const char *suffix)
{
	size_t text_len;
	size_t suffix_len;

	if (!text)
		text = "";
	if (!suffix)
		suffix = "";
	text_len = strlen(text);
	suffix_len = strlen(suffix);
	if (suffix_len > text_len)
		return 0;
	return ascii_case_equal(text + text_len - suffix_len, suffix);
}

static unsigned int
hash_rc(int row, int col)
{
	unsigned int hash = (unsigned int)row * HASH_ROW_MUL ^
	                    (unsigned int)col * HASH_COL_MUL;
	return hash;
}

static void sheet_remove_empty_cell(Sheet *sheet, Cell *cell);

void
sheet_init(Sheet *sheet)
{
	sheet->nbuckets = SHEET_BUCKETS;
	sheet->buckets = ecalloc((size_t)sheet->nbuckets, sizeof(Cell *));
	sheet->count = 0;
	sheet->max_row = 0;
	sheet->max_col = 0;
	for (int col = 0; col <= MAX_COL; col++)
		sheet->col_widths[col] = (unsigned char)DEFAULT_COL_WIDTH;
	for (int row = 0; row <= MAX_ROW; row++)
		sheet->row_hidden[row] = 0;
	for (int col = 0; col <= MAX_COL; col++)
		sheet->col_hidden[col] = 0;
	sheet->filters.rules = NULL;
	sheet->filters.rule_count = 0;
	sheet->filters.rule_cap = 0;
	sheet->filters.active = 0;
	sheet->filters.row0 = 0;
	sheet->filters.row1 = MAX_ROW;
	sheet->filters.col0 = 0;
	sheet->filters.col1 = MAX_COL;
	sheet->filters.ui_active = 0;
	sheet->filters.ui_criteria_row = -1;
	sheet->filters.dirty = 0;
}

int
sheet_get_col_width(const Sheet *sheet, int col)
{
	if (!sheet || col < 0 || col > MAX_COL)
		return DEFAULT_COL_WIDTH;
	return (int)sheet->col_widths[col];
}

void
sheet_set_col_width(Sheet *sheet, int col, int width)
{
	if (!sheet || col < 0 || col > MAX_COL)
		return;
	if (width < MIN_COL_WIDTH)
		width = MIN_COL_WIDTH;
	if (width > MAX_COL_WIDTH)
		width = MAX_COL_WIDTH;
	sheet->col_widths[col] = (unsigned char)width;
}

void
sheet_set_row_hidden(Sheet *sheet, int row, int hidden)
{
	if (!sheet || row < 0 || row > MAX_ROW)
		return;
	sheet->row_hidden[row] = hidden ? 1 : 0;
}

int
sheet_is_row_hidden(const Sheet *sheet, int row)
{
	if (!sheet || row < 0 || row > MAX_ROW)
		return 0;
	return sheet->row_hidden[row] != 0;
}

void
sheet_clear_hidden_rows(Sheet *sheet)
{
	if (!sheet)
		return;
	for (int row = 0; row <= MAX_ROW; row++)
		sheet->row_hidden[row] = 0;
}

void
sheet_set_col_hidden(Sheet *sheet, int col, int hidden)
{
	if (!sheet || col < 0 || col > MAX_COL)
		return;
	sheet->col_hidden[col] = hidden ? 1 : 0;
}

int
sheet_is_col_hidden(const Sheet *sheet, int col)
{
	if (!sheet || col < 0 || col > MAX_COL)
		return 0;
	return sheet->col_hidden[col] != 0;
}

void
sheet_clear_hidden_cols(Sheet *sheet)
{
	if (!sheet)
		return;
	for (int col = 0; col <= MAX_COL; col++)
		sheet->col_hidden[col] = 0;
}

void
sheet_filter_clear(Sheet *sheet)
{
	if (!sheet)
		return;
	sheet->filters.rule_count = 0;
	sheet->filters.active = 0;
	sheet->filters.ui_active = 0;
	sheet->filters.ui_criteria_row = -1;
	sheet->filters.dirty = 0;
	for (int row = sheet->filters.row0; row <= sheet->filters.row1; row++)
		sheet_set_row_hidden(sheet, row, 0);
}

int
sheet_filter_add(Sheet *sheet, int col, FilterOp op, const char *value)
{
	FilterRule *rule;

	if (!sheet || col < 0 || col > MAX_COL)
		return -1;
	if (sheet->filters.rule_count == sheet->filters.rule_cap) {
		int new_cap = sheet->filters.rule_cap ? sheet->filters.rule_cap * 2 : 8;
		sheet->filters.rules = erealloc(sheet->filters.rules,
		                                (size_t)new_cap * sizeof(FilterRule));
		sheet->filters.rule_cap = new_cap;
	}
	rule = &sheet->filters.rules[sheet->filters.rule_count++];
	rule->col = col;
	rule->op = op;
	snprintf(rule->value, sizeof(rule->value), "%s", value ? value : "");
	sheet->filters.active = 1;
	sheet->filters.ui_active = 0;
	return 0;
}

void
sheet_filter_set_range(Sheet *sheet, int row0, int col0, int row1, int col1)
{
	if (!sheet)
		return;
	sheet->filters.row0 = MIN(MAX(row0, 0), MAX_ROW);
	sheet->filters.row1 = MIN(MAX(row1, 0), MAX_ROW);
	sheet->filters.col0 = MIN(MAX(col0, 0), MAX_COL);
	sheet->filters.col1 = MIN(MAX(col1, 0), MAX_COL);
	if (sheet->filters.row0 > sheet->filters.row1) {
		int temp = sheet->filters.row0;
		sheet->filters.row0 = sheet->filters.row1;
		sheet->filters.row1 = temp;
	}
	if (sheet->filters.col0 > sheet->filters.col1) {
		int temp = sheet->filters.col0;
		sheet->filters.col0 = sheet->filters.col1;
		sheet->filters.col1 = temp;
	}
}

static int
filter_rule_matches(const Sheet *sheet, int row, const FilterRule *rule)
{
	Cell *cell = sheet_get_cell((Sheet *)sheet, row, rule->col);
	char display[128];
	const char *text = cell ? cell_display(cell, display, sizeof(display)) : "";
	char *end;
	double number;
	double target;

	if (rule->op == FILTER_BLANK)
		return !cell || cell->value.type == TYPE_EMPTY || text[0] == '\0';
	if (rule->op == FILTER_NOT_BLANK)
		return cell && cell->value.type != TYPE_EMPTY && text[0] != '\0';
	if (rule->op == FILTER_CONTAINS)
		return ascii_case_contains(text, rule->value);
	if (rule->op == FILTER_STARTS)
		return ascii_case_starts(text, rule->value);
	if (rule->op == FILTER_ENDS)
		return ascii_case_ends(text, rule->value);

	if (cell && cell->value.type == TYPE_NUM) {
		number = cell->value.num;
		target = strtod(rule->value, &end);
		if (end == rule->value)
			return ascii_case_equal(text, rule->value) ||
			       (rule->op == FILTER_NE && !ascii_case_equal(text, rule->value));
		if (rule->op == FILTER_EQ)
			return number == target;
		if (rule->op == FILTER_NE)
			return number != target;
		if (rule->op == FILTER_GT)
			return number > target;
		if (rule->op == FILTER_LT)
			return number < target;
		if (rule->op == FILTER_GE)
			return number >= target;
		if (rule->op == FILTER_LE)
			return number <= target;
	}
	if (rule->op == FILTER_EQ)
		return ascii_case_equal(text, rule->value);
	if (rule->op == FILTER_NE)
		return !ascii_case_equal(text, rule->value);
	return 0;
}

/* Returns 0 when a criteria cell imposes no constraint. */
static int
parse_criteria(const char *input, FilterOp *op, char *value, size_t value_size)
{
	const char *cursor = input;
	char *end;
	double number;

	if (!input || input[0] == '\0')
		return 0;
	if (cursor[0] == '>' && cursor[1] == '=') {
		*op = FILTER_GE;
		cursor += 2;
	} else if (cursor[0] == '<' && cursor[1] == '=') {
		*op = FILTER_LE;
		cursor += 2;
	} else if (cursor[0] == '<' && cursor[1] == '>') {
		*op = FILTER_NE;
		cursor += 2;
	} else if (cursor[0] == '!' && cursor[1] == '=') {
		*op = FILTER_NE;
		cursor += 2;
	} else if (cursor[0] == '>') {
		*op = FILTER_GT;
		cursor++;
	} else if (cursor[0] == '<') {
		*op = FILTER_LT;
		cursor++;
	} else if (cursor[0] == '=') {
		*op = FILTER_EQ;
		cursor++;
	} else if (cursor[0] == '!') {
		*op = FILTER_NE;
		cursor++;
	} else {
		errno = 0;
		number = strtod(input, &end);
		if (end != input && *end == '\0' && isfinite(number)) {
			*op = FILTER_EQ;
			snprintf(value, value_size, "%.10g", number);
			return 1;
		}
		*op = FILTER_CONTAINS;
		snprintf(value, value_size, "%s", input);
		return 1;
	}
	if (*cursor == '\0')
		return 0;
	snprintf(value, value_size, "%s", cursor);
	return 1;
}

void
sheet_filter_set_ui(Sheet *sheet, int row0, int col0, int row1, int col1,
                    int criteria_row)
{
	if (!sheet)
		return;
	sheet_filter_set_range(sheet, row0, col0, row1, col1);
	sheet->filters.rule_count = 0;
	sheet->filters.active = 0;
	sheet->filters.ui_active = 1;
	sheet->filters.ui_criteria_row = criteria_row;
	sheet->filters.dirty = 1;
}

void
sheet_filter_apply(Sheet *sheet)
{
	if (!sheet)
		return;
	for (int row = sheet->filters.row0 + 1; row <= sheet->filters.row1; row++) {
		int visible = 1;

		if (sheet->filters.ui_active) {
			for (int col = sheet->filters.col0;
			     col <= sheet->filters.col1 && visible; col++) {
				Cell *criteria = sheet_get_cell(sheet,
				                                sheet->filters.ui_criteria_row,
				                                col);
				FilterRule rule;
				char value[CRITERIA_VALUE_SIZE];

				rule.col = col;
				if (!parse_criteria(criteria ? criteria->formula : NULL,
				                    &rule.op, value, sizeof(value)))
					continue;
				snprintf(rule.value, sizeof(rule.value), "%s", value);
				if (!filter_rule_matches(sheet, row, &rule))
					visible = 0;
			}
		} else {
			for (int index = 0; index < sheet->filters.rule_count; index++) {
				if (!filter_rule_matches(sheet, row,
				                         &sheet->filters.rules[index])) {
					visible = 0;
					break;
				}
			}
		}
		sheet_set_row_hidden(sheet, row, !visible);
	}
	sheet->filters.dirty = 0;
}

int
sheet_filter_rule_count(const Sheet *sheet)
{
	if (!sheet)
		return 0;
	if (sheet->filters.ui_active) {
		int count = 0;

		for (int col = sheet->filters.col0; col <= sheet->filters.col1; col++) {
			Cell *criteria = sheet_get_cell((Sheet *)sheet,
			                                sheet->filters.ui_criteria_row, col);
			char value[CRITERIA_VALUE_SIZE];
			FilterOp op;

			if (parse_criteria(criteria ? criteria->formula : NULL, &op,
			                   value, sizeof(value)))
				count++;
		}
		return count;
	}
	return sheet->filters.active ? sheet->filters.rule_count : 0;
}

void
sheet_ensure_size(Sheet *sheet, int row, int col)
{
	if (row > sheet->max_row)
		sheet->max_row = row;
	if (col > sheet->max_col)
		sheet->max_col = col;
}

void
sheet_free(Sheet *sheet)
{
	if (!sheet)
		return;
	free(sheet->filters.rules);
	sheet->filters.rules = NULL;
	sheet->filters.rule_count = 0;
	sheet->filters.rule_cap = 0;
	if (!sheet->buckets)
		return;
	for (int bucket = 0; bucket < sheet->nbuckets; bucket++) {
		Cell *cell = sheet->buckets[bucket];

		while (cell) {
			Cell *next = cell->next;
			cell_free(cell);
			cell = next;
		}
	}
	free(sheet->buckets);
	sheet->buckets = NULL;
	sheet->count = 0;
}

Cell *
sheet_get_cell(Sheet *sheet, int row, int col)
{
	unsigned int bucket = hash_rc(row, col) % (unsigned int)sheet->nbuckets;

	for (Cell *cell = sheet->buckets[bucket]; cell; cell = cell->next) {
		if (cell->row == row && cell->col == col)
			return cell;
	}
	return NULL;
}

static Cell *
sheet_get_or_create_cell(Sheet *sheet, int row, int col)
{
	unsigned int bucket;
	Cell *cell = sheet_get_cell(sheet, row, col);

	if (cell)
		return cell;

	bucket = hash_rc(row, col) % (unsigned int)sheet->nbuckets;
	cell = cell_new(row, col);
	if (!cell)
		return NULL;
	cell->next = sheet->buckets[bucket];
	sheet->buckets[bucket] = cell;
	sheet->count++;
	sheet_ensure_size(sheet, row, col);
	return cell;
}

void
sheet_set_cell_bg(Sheet *sheet, int row, int col, unsigned char red,
                  unsigned char green, unsigned char blue)
{
	Cell *cell = sheet_get_or_create_cell(sheet, row, col);

	if (!cell)
		return;
	cell_set_bg(cell, red, green, blue);
}

void
sheet_clear_cell_bg(Sheet *sheet, int row, int col)
{
	Cell *cell = sheet_get_cell(sheet, row, col);

	if (!cell)
		return;
	cell_clear_bg(cell);
	sheet_remove_empty_cell(sheet, cell);
}

void
sheet_set_cell_fg(Sheet *sheet, int row, int col, unsigned char red,
                  unsigned char green, unsigned char blue)
{
	Cell *cell = sheet_get_or_create_cell(sheet, row, col);

	if (!cell)
		return;
	cell_set_fg(cell, red, green, blue);
}

void
sheet_clear_cell_fg(Sheet *sheet, int row, int col)
{
	Cell *cell = sheet_get_cell(sheet, row, col);

	if (!cell)
		return;
	cell_clear_fg(cell);
	sheet_remove_empty_cell(sheet, cell);
}

static void
remove_target(Cell *source_cell, Cell *target_cell)
{
	for (int index = 0; index < source_cell->target_count; index++) {
		if (source_cell->targets[index] == target_cell) {
			source_cell->targets[index] =
				source_cell->targets[source_cell->target_count - 1];
			source_cell->target_count--;
			return;
		}
	}
}

static void
add_target(Cell *source_cell, Cell *target_cell)
{
	for (int index = 0; index < source_cell->target_count; index++) {
		if (source_cell->targets[index] == target_cell)
			return;
	}
	if (source_cell->target_count == source_cell->target_cap) {
		int newcap = source_cell->target_cap ?
		             source_cell->target_cap * TARGETS_GROW_FACTOR :
		             TARGETS_INIT_CAP;

		source_cell->targets = erealloc(source_cell->targets,
		                                 (size_t)newcap * sizeof(Cell *));
		source_cell->target_cap = newcap;
	}
	source_cell->targets[source_cell->target_count++] = target_cell;
}

static void
clear_sources(Cell *cell)
{
	for (int index = 0; index < cell->source_count; index++)
		remove_target(cell->sources[index], cell);
	cell->source_count = 0;
}

static int
cell_is_empty(const Cell *cell)
{
	return !cell_has_content(cell) &&
	       cell->source_count == 0 && cell->target_count == 0;
}

static void
sheet_remove_empty_cell(Sheet *sheet, Cell *cell)
{
	unsigned int bucket;
	Cell **link;

	if (!sheet || !cell || !cell_is_empty(cell))
		return;
	bucket = hash_rc(cell->row, cell->col) % (unsigned int)sheet->nbuckets;
	link = &sheet->buckets[bucket];
	while (*link && *link != cell)
		link = &(*link)->next;
	if (!*link)
		return;
	*link = cell->next;
	cell->next = NULL;
	if (sheet->count > 0)
		sheet->count--;
	cell_free(cell);
}

static void
set_sources(Sheet *sheet, Cell *cell, RefList *refs)
{
	clear_sources(cell);
	if (refs->count == 0)
		return;
	if (cell->source_cap < refs->count) {
		cell->sources = erealloc(cell->sources,
		                          (size_t)refs->count * sizeof(Cell *));
		cell->source_cap = refs->count;
	}
	for (int index = 0; index < refs->count; index++) {
		Cell *source_cell = sheet_get_or_create_cell(sheet,
		                                             refs->refs[index].row,
		                                             refs->refs[index].col);

		if (!source_cell)
			continue;
		cell->sources[cell->source_count++] = source_cell;
		add_target(source_cell, cell);
	}
}

static void
mark_dirty(Cell *cell)
{
	if (!cell || cell->dirty)
		return;
	cell->dirty = 1;
	for (int index = 0; index < cell->target_count; index++)
		mark_dirty(cell->targets[index]);
}

static void
eval_cell(Sheet *sheet, Cell *cell)
{
	if (!cell)
		return;
	if (cell->visiting) {
		cell_set_error(cell, ERR_CYCLE);
		cell->dirty = 0;
		return;
	}
	if (!cell->dirty)
		return;
	cell->visiting = 1;

	for (int index = 0; index < cell->source_count; index++) {
		if (cell->sources[index]->dirty)
			eval_cell(sheet, cell->sources[index]);
	}

	if (cell->value.type == TYPE_ERR && cell->value.error == ERR_CYCLE) {
		cell->dirty = 0;
		cell->visiting = 0;
		return;
	}
	cell_reset_value(cell);

	if (!cell->formula || cell->formula[0] == '\0') {
		cell->dirty = 0;
		cell->visiting = 0;
		return;
	}

	if (cell->formula[0] == '=') {
		RefList refs;

		reflist_init(&refs);
		formula_eval(sheet, cell->formula + 1, &cell->value, &refs);
		reflist_free(&refs);
	} else {
		char *end = NULL;
		double number = strtod(cell->formula, &end);

		if (end != cell->formula && *end == '\0')
			cell_set_num(cell, number);
		else
			cell_set_shared_text(cell);
	}

	cell->dirty = 0;
	cell->visiting = 0;
}

static void
eval_dirty_targets(Sheet *sheet, Cell *cell)
{
	if (!cell || cell->propagating)
		return;
	cell->propagating = 1;
	for (int index = 0; index < cell->target_count; index++) {
		Cell *target_cell = cell->targets[index];

		if (target_cell->dirty)
			eval_cell(sheet, target_cell);
		eval_dirty_targets(sheet, target_cell);
	}
	cell->propagating = 0;
}

Cell *
sheet_set_input(Sheet *sheet, int row, int col, const char *input)
{
	Cell *cell = sheet_get_or_create_cell(sheet, row, col);

	if (!cell)
		return NULL;

	free(cell->formula);
	cell->formula = NULL;
	if (input && input[0] != '\0')
		cell->formula = estrdup(input);

	clear_sources(cell);
	if (cell->formula && cell->formula[0] == '=') {
		RefList refs;
		Value tmp;

		reflist_init(&refs);
		value_init(&tmp);
		formula_eval(sheet, cell->formula + 1, &tmp, &refs);
		value_free(&tmp);
		set_sources(sheet, cell, &refs);
		reflist_free(&refs);
	}

	mark_dirty(cell);
	eval_cell(sheet, cell);
	eval_dirty_targets(sheet, cell);
	sheet_remove_empty_cell(sheet, cell);
	sheet_ensure_size(sheet, row, col);
	if (sheet->filters.ui_active &&
	    row == sheet->filters.ui_criteria_row &&
	    col >= sheet->filters.col0 && col <= sheet->filters.col1)
		sheet->filters.dirty = 1;
	return sheet_get_cell(sheet, row, col);
}

void
col_to_name(int col, char *out, size_t outsz)
{
	char tmp[COLNAME_TMP];
	int count = 0;
	int current = col;
	size_t written = 0;

	if (outsz == 0)
		return;
	do {
		tmp[count++] = (char)('A' + (current % ALPHABET_SIZE));
		current = current / ALPHABET_SIZE - 1;
	} while (current >= 0 && count < (int)sizeof(tmp));
	while (count > 0 && written + 1 < outsz)
		out[written++] = tmp[--count];
	out[written] = '\0';
}

void
sheet_remap_refs_outside_range(Sheet *sheet,
                               int src_row0, int src_col0,
                               int src_row1, int src_col1,
                               int dst_row0, int dst_col0,
                               SheetFormulaRewriteFn on_rewrite,
                               void *ctx)
{
	if (!sheet)
		return;
	for (int bucket = 0; bucket < sheet->nbuckets; bucket++) {
		for (Cell *cell = sheet->buckets[bucket]; cell; cell = cell->next) {
			char remapped[REMAP_BUF_SIZE];
			const char *before;

			if (!cell->formula || cell->formula[0] != '=')
				continue;
			if (cell->row >= src_row0 && cell->row <= src_row1 &&
			    cell->col >= src_col0 && cell->col <= src_col1)
				continue;
			formula_remap_refs(cell->formula, remapped, sizeof(remapped),
			                   src_row0, src_col0, src_row1, src_col1,
			                   dst_row0, dst_col0);
			if (strcmp(remapped, cell->formula) == 0)
				continue;
			before = cell->formula;
			if (on_rewrite)
				on_rewrite(ctx, cell->row, cell->col, before, remapped);
			sheet_set_input(sheet, cell->row, cell->col, remapped);
		}
	}
}

void
sheet_remap_refs_row_map_outside_range(Sheet *sheet,
                                       int row0, int row1,
                                       int col0, int col1,
                                       const int *row_map,
                                       SheetFormulaRewriteFn on_rewrite,
                                       void *ctx)
{
	if (!sheet)
		return;
	for (int bucket = 0; bucket < sheet->nbuckets; bucket++) {
		for (Cell *cell = sheet->buckets[bucket]; cell; cell = cell->next) {
			char remapped[REMAP_BUF_SIZE];
			const char *before;

			if (!cell->formula || cell->formula[0] != '=')
				continue;
			if (cell->row >= row0 && cell->row <= row1 &&
			    cell->col >= col0 && cell->col <= col1)
				continue;
			formula_remap_rows(cell->formula, remapped, sizeof(remapped),
			                   row0, row1, col0, col1, row_map);
			if (strcmp(remapped, cell->formula) == 0)
				continue;
			before = cell->formula;
			if (on_rewrite)
				on_rewrite(ctx, cell->row, cell->col, before, remapped);
			sheet_set_input(sheet, cell->row, cell->col, remapped);
		}
	}
}
