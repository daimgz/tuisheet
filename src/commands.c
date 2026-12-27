#include "commands.h"
#include "date.h"
#include "formula.h"
#include "ui_internal.h"
#include "util.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define COMMAND_MAX_ARGS 8

static int
hex_digit_value(char character)
{
	if (character >= '0' && character <= '9')
		return character - '0';
	if (character >= 'a' && character <= 'f')
		return 10 + (character - 'a');
	if (character >= 'A' && character <= 'F')
		return 10 + (character - 'A');
	return -1;
}

static int
parse_hex_color(const char *text, unsigned char *red, unsigned char *green,
                unsigned char *blue)
{
	int red_value;
	int green_value;
	int blue_value;
	size_t length;

	if (!text || text[0] != '#')
		return -1;
	length = strlen(text + 1);
	if (length == 3) {
		red_value = hex_digit_value(text[1]);
		green_value = hex_digit_value(text[2]);
		blue_value = hex_digit_value(text[3]);
		if (red_value < 0 || green_value < 0 || blue_value < 0)
			return -1;
		*red = (unsigned char)(red_value * 16 + red_value);
		*green = (unsigned char)(green_value * 16 + green_value);
		*blue = (unsigned char)(blue_value * 16 + blue_value);
		return 0;
	}
	if (length == 6) {
		int red_high = hex_digit_value(text[1]);
		int red_low = hex_digit_value(text[2]);
		int green_high = hex_digit_value(text[3]);
		int green_low = hex_digit_value(text[4]);
		int blue_high = hex_digit_value(text[5]);
		int blue_low = hex_digit_value(text[6]);

		if (red_high < 0 || red_low < 0 || green_high < 0 || green_low < 0 ||
		    blue_high < 0 || blue_low < 0)
			return -1;
		*red = (unsigned char)(red_high * 16 + red_low);
		*green = (unsigned char)(green_high * 16 + green_low);
		*blue = (unsigned char)(blue_high * 16 + blue_low);
		return 0;
	}
	return -1;
}

static void
apply_style_to_selection(UI *ui, int is_bg, int has_color,
                         unsigned char red, unsigned char green,
                         unsigned char blue)
{
	int row_start;
	int row_end;
	int col_start;
	int col_end;

	selection_bounds(ui, ui->command_return_mode == MODE_VISUAL,
	                 &row_start, &col_start, &row_end, &col_end);
	undo_begin(ui);
	for (int row = row_start; row <= row_end; row++) {
		for (int col = col_start; col <= col_end; col++) {
			Cell *cell = sheet_get_cell(ui->sheet, row, col);

			if (is_bg) {
				record_set_bg(ui, row, col, cell, has_color ? 1 : 0,
				              red, green, blue);
				if (has_color)
					sheet_set_cell_bg(ui->sheet, row, col, red, green, blue);
				else
					sheet_clear_cell_bg(ui->sheet, row, col);
			} else {
				record_set_fg(ui, row, col, cell, has_color ? 1 : 0,
				              red, green, blue);
				if (has_color)
					sheet_set_cell_fg(ui->sheet, row, col, red, green, blue);
				else
					sheet_clear_cell_fg(ui->sheet, row, col);
			}
		}
	}
	undo_commit(ui);
}

static int
parse_row_range(const char *text, int *row0, int *row1)
{
	char left[16];
	char right[16];
	const char *colon;
	int left_len;
	int right_len;
	char *end_left;
	char *end_right;
	long first;
	long last;

	colon = strchr(text, ':');
	if (colon) {
		left_len = (int)(colon - text);
		right_len = (int)strlen(colon + 1);
		if (left_len <= 0 || left_len >= (int)sizeof(left) ||
		    right_len <= 0 || right_len >= (int)sizeof(right))
			return -1;
		memcpy(left, text, (size_t)left_len);
		left[left_len] = '\0';
		snprintf(right, sizeof(right), "%s", colon + 1);
	} else {
		left_len = (int)strlen(text);
		if (left_len <= 0 || left_len >= (int)sizeof(left))
			return -1;
		snprintf(left, sizeof(left), "%s", text);
		snprintf(right, sizeof(right), "%s", text);
	}

	first = strtol(left, &end_left, 10);
	last = strtol(right, &end_right, 10);
	if (*end_left != '\0' || *end_right != '\0' ||
	    first < 1 || last < 1 || first > MAX_ROW + 1 || last > MAX_ROW + 1)
		return -1;

	*row0 = (int)MIN(first, last) - 1;
	*row1 = (int)MAX(first, last) - 1;
	return 0;
}

static int
parse_column_range(const char *text, int *col0, int *col1)
{
	char left[16];
	char right[16];
	const char *colon;
	int left_len;
	int right_len;
	int first = 0;
	int last = 0;

	colon = strchr(text, ':');
	if (colon) {
		left_len = (int)(colon - text);
		right_len = (int)strlen(colon + 1);
		if (left_len <= 0 || left_len >= (int)sizeof(left) ||
		    right_len <= 0 || right_len >= (int)sizeof(right))
			return -1;
		memcpy(left, text, (size_t)left_len);
		left[left_len] = '\0';
		snprintf(right, sizeof(right), "%s", colon + 1);
	} else {
		left_len = (int)strlen(text);
		if (left_len <= 0 || left_len >= (int)sizeof(left))
			return -1;
		snprintf(left, sizeof(left), "%s", text);
		snprintf(right, sizeof(right), "%s", text);
	}

	for (int i = 0; left[i] != '\0'; i++) {
		if (left[i] >= 'a' && left[i] <= 'z')
			left[i] = (char)(left[i] - 'a' + 'A');
		if (left[i] < 'A' || left[i] > 'Z')
			return -1;
	}
	for (int i = 0; right[i] != '\0'; i++) {
		if (right[i] >= 'a' && right[i] <= 'z')
			right[i] = (char)(right[i] - 'a' + 'A');
		if (right[i] < 'A' || right[i] > 'Z')
			return -1;
	}

	for (int i = 0; left[i] != '\0'; i++)
		first = first * 26 + (left[i] - 'A' + 1);
	for (int i = 0; right[i] != '\0'; i++)
		last = last * 26 + (right[i] - 'A' + 1);
	first--;
	last--;
	if (first < 0 || last < 0 || first > MAX_COL || last > MAX_COL)
		return -1;

	*col0 = MIN(first, last);
	*col1 = MAX(first, last);
	return 0;
}

static void
select_range(UI *ui, int row0, int col0, int row1, int col1)
{
	ui->anchor_row = row0;
	ui->anchor_col = col0;
	ui->cur_row = row1;
	ui->cur_col = col1;
	ui->command_return_mode = MODE_VISUAL;
}

typedef struct {
	int row;
	int original;
} SortRow;

static int
ascii_casecmp(const char *a, const char *b)
{
	unsigned char ca;
	unsigned char cb;

	if (!a)
		a = "";
	if (!b)
		b = "";
	while (*a && *b) {
		ca = (unsigned char)*a++;
		cb = (unsigned char)*b++;
		if (ca >= 'A' && ca <= 'Z')
			ca = (unsigned char)(ca - 'A' + 'a');
		if (cb >= 'A' && cb <= 'Z')
			cb = (unsigned char)(cb - 'A' + 'a');
		if (ca != cb)
			return (ca < cb) ? -1 : 1;
	}
	if (*a == *b)
		return 0;
	return *a ? 1 : -1;
}

static int
sort_key_rank(const Cell *cell, int *is_error)
{
	*is_error = 0;
	if (!cell || cell->value.type == TYPE_EMPTY)
		return 3; /* blanks last */
	if (cell->value.type == TYPE_NUM)
		return 0;
	if (cell->value.type == TYPE_TEXT)
		return 1;
	if (cell->value.type == TYPE_ERR) {
		*is_error = 1;
		return 2;
	}
	return 3;
}

static int
compare_sort_rows(const Sheet *sheet, int row_a, int row_b, int key_col,
                  int descending)
{
	Cell *ca = sheet_get_cell((Sheet *)sheet, row_a, key_col);
	Cell *cb = sheet_get_cell((Sheet *)sheet, row_b, key_col);
	int err_a = 0;
	int err_b = 0;
	int rank_a = sort_key_rank(ca, &err_a);
	int rank_b = sort_key_rank(cb, &err_b);
	int cmp = 0;

	if (rank_a != rank_b)
		cmp = (rank_a < rank_b) ? -1 : 1;
	else if (rank_a == 0) {
		double na = ca ? ca->value.num : 0.0;
		double nb = cb ? cb->value.num : 0.0;
		if (na < nb)
			cmp = -1;
		else if (na > nb)
			cmp = 1;
	} else if (rank_a == 1) {
		const char *ta = (ca && ca->value.text) ? ca->value.text : cell_formula_text(ca);
		const char *tb = (cb && cb->value.text) ? cb->value.text : cell_formula_text(cb);
		cmp = ascii_casecmp(ta ? ta : "", tb ? tb : "");
	} else if (rank_a == 2) {
		const char *ea = err_code_text(ca ? ca->value.error : ERR_GENERIC);
		const char *eb = err_code_text(cb ? cb->value.error : ERR_GENERIC);
		cmp = ascii_casecmp(ea, eb);
	}

	if (descending && rank_a != 3)
		cmp = -cmp;
	return cmp;
}

static void
sort_rows_stable(SortRow *rows, int count, const Sheet *sheet, int key_col,
                 int descending)
{
	/* insertion sort: stable, simple, good for small ranges */
	for (int i = 1; i < count; i++) {
		SortRow item = rows[i];
		int j = i - 1;

		while (j >= 0 && compare_sort_rows(sheet, rows[j].row, item.row, key_col,
		                                   descending) > 0) {
			rows[j + 1] = rows[j];
			j--;
		}
		rows[j + 1] = item;
	}
}

static void
run_sort(UI *ui, const char *key_ref, const char *table_ref, int descending)
{
	int key_r0, key_c0, key_r1, key_c1;
	int row0, col0, row1, col1;
	int row_count;
	int col_count;
	int *row_map = NULL;
	SortRow *order = NULL;
	ClipboardCell *snapshot = NULL;
	int changed = 0;

	if (parse_range(key_ref, &key_r0, &key_c0, &key_r1, &key_c1) != 0 ||
	    parse_range(table_ref, &row0, &col0, &row1, &col1) != 0) {
		set_status(ui, "error: use :sort asc|desc <key-range> <table-range>");
		return;
	}
	if (key_c0 != key_c1) {
		set_status(ui, "error: sort key must be one column");
		return;
	}
	if (key_r0 < row0 || key_r1 > row1 || key_c0 < col0 || key_c1 > col1) {
		set_status(ui, "error: sort key range must be inside table range");
		return;
	}
	if (key_r0 != row0 || key_r1 != row1) {
		set_status(ui, "error: sort key rows must match table rows");
		return;
	}

	row_count = row1 - row0 + 1;
	col_count = col1 - col0 + 1;
	order = ecalloc((size_t)row_count, sizeof(SortRow));
	row_map = ecalloc((size_t)row_count, sizeof(int));
	snapshot = ecalloc((size_t)(row_count * col_count), sizeof(ClipboardCell));

	for (int i = 0; i < row_count; i++) {
		order[i].row = row0 + i;
		order[i].original = i;
	}
	sort_rows_stable(order, row_count, ui->sheet, key_c0, descending);

	for (int i = 0; i < row_count; i++) {
		int src_row = order[i].row;
		row_map[src_row - row0] = row0 + i;
		if (src_row != row0 + i)
			changed = 1;
	}

	if (!changed) {
		set_status(ui, "");
		free(snapshot);
		free(row_map);
		free(order);
		return;
	}

	for (int r = 0; r < row_count; r++) {
		for (int c = 0; c < col_count; c++) {
			int idx = r * col_count + c;
			Cell *cell = sheet_get_cell(ui->sheet, row0 + r, col0 + c);
			clipboard_capture_cell(&snapshot[idx], cell);
		}
	}

	undo_begin(ui);
	sheet_remap_refs_row_map_outside_range(ui->sheet, row0, row1, col0, col1,
	                                       row_map, record_move_ref_rewrite, ui);

	for (int dest_i = 0; dest_i < row_count; dest_i++) {
		int src_i = order[dest_i].row - row0;
		int dest_row = row0 + dest_i;
		for (int c = 0; c < col_count; c++) {
			ClipboardCell *src = &snapshot[src_i * col_count + c];
			char remapped[EDITBUF_SIZE];
			const char *after = src->formula;

			if (src->formula && src->formula[0] == '=') {
				formula_remap_rows_for_move(src->formula, remapped, sizeof(remapped),
				                            row0, row1, col0, col1, row_map,
				                            row0 + src_i, dest_row);
				after = remapped;
			}
			set_cell_recorded(ui, dest_row, col0 + c, after, &src->style);
		}
	}
	undo_commit(ui);
	set_status(ui, "");

	for (int i = 0; i < row_count * col_count; i++)
		free(snapshot[i].formula);
	free(snapshot);
	free(row_map);
	free(order);
}

static int
command_target_range(UI *ui, char *argv[], int argc,
                     int data_arg_count, int *row0, int *col0,
                     int *row1, int *col1)
{
	if (argc > data_arg_count) {
		const char *last = argv[argc - 1];
		const char *end = NULL;
		int row, col;

		if (parse_range(last, row0, col0, row1, col1) == 0)
			return argc - 1;
		if (parse_cell_ref(last, &end, &row, &col) == 0 && end && *end == '\0') {
			*row0 = *row1 = row;
			*col0 = *col1 = col;
			return argc - 1;
		}
	}
	selection_bounds(ui, ui->command_return_mode == MODE_VISUAL,
	                 row0, col0, row1, col1);
	return argc;
}

static unsigned long long rng_state = 0;

void
command_seed_random(void)
{
	rng_state = (unsigned long long)time(NULL) ^
	            ((unsigned long long)clock() << 32);
	if (rng_state == 0)
		rng_state = 0x9e3779b97f4a7c15ULL;
}

static unsigned long long
rand_next(void)
{
	unsigned long long x = rng_state;

	x ^= x >> 12;
	x ^= x << 25;
	x ^= x >> 27;
	rng_state = x;
	return x * 2685821657736338717ULL;
}

static unsigned long long
rand_below(unsigned long long span)
{
	unsigned long long limit = (~0ULL / span) * span;
	unsigned long long value;

	do {
		value = rand_next();
	} while (value >= limit);
	return value % span;
}

static void
run_rand(UI *ui, char *argv[], int argc)
{
	int row0, col0, row1, col1;
	long min;
	long max;
	unsigned long long span;
	char *end1;
	char *end2;
	int arg_count;

	if (argc < 3) {
		set_status(ui, "error: use :rand min max [range]");
		return;
	}
	errno = 0;
	min = strtol(argv[1], &end1, 10);
	if (end1 == argv[1] || *end1 != '\0' || errno == ERANGE) {
		set_status(ui, "error: use :rand min max [range]");
		return;
	}
	errno = 0;
	max = strtol(argv[2], &end2, 10);
	if (end2 == argv[2] || *end2 != '\0' || errno == ERANGE || min > max) {
		set_status(ui, "error: use :rand min max [range]");
		return;
	}
	span = (unsigned long long)max - (unsigned long long)min + 1ULL;
	if (span == 0) {
		set_status(ui, "error: rand range too large");
		return;
	}
	arg_count = command_target_range(ui, argv, argc, 3,
	                                 &row0, &col0, &row1, &col1);
	if (arg_count != 3) {
		set_status(ui, "error: use :rand min max [range]");
		return;
	}
	undo_begin(ui);
	for (int row = row0; row <= row1; row++) {
		for (int col = col0; col <= col1; col++) {
			unsigned long value = (unsigned long)min +
			                      (unsigned long)rand_below(span);
			char text[32];

			snprintf(text, sizeof(text), "%ld", (long)value);
			set_cell_input_recorded(ui, row, col, text);
		}
	}
	undo_commit(ui);
	set_status(ui, "");
}

static void
run_fill(UI *ui, char *argv[], int argc)
{
	int row0, col0, row1, col1;
	const char *fill_value;
	double start = 0.0;
	double step = 0.0;
	char *end;
	int numeric;
	int arg_count;

	arg_count = command_target_range(ui, argv, argc, 2,
	                                 &row0, &col0, &row1, &col1);
	if (arg_count != 2 && arg_count != 3) {
		set_status(ui, "error: use :fill value [step] [range]");
		return;
	}
	fill_value = argv[1];
	if (*fill_value == '\0') {
		set_status(ui, "error: use :fill value [step] [range]");
		return;
	}
	if (arg_count == 3) {
		step = strtod(argv[2], &end);
		if (end == argv[2] || *end != '\0' || !isfinite(step)) {
			set_status(ui, "error: use :fill value [step] [range]");
			return;
		}
	}
	start = strtod(fill_value, &end);
	numeric = (end != fill_value && *end == '\0' && isfinite(start));
	if (!numeric && fill_value[0] != '=' && arg_count == 3) {
		set_status(ui, "error: use :fill value [step] [range]");
		return;
	}

	undo_begin(ui);
	for (int row = row0; row <= row1; row++) {
		for (int col = col0; col <= col1; col++) {
			int position = (row - row0) * (col1 - col0 + 1) + (col - col0);
			char text[EDITBUF_SIZE];

			if (numeric) {
				double value = start + step * position;
				char *dot;

				snprintf(text, sizeof(text), "%.10g", value);
				dot = strchr(text, ',');
				if (dot)
					*dot = '.';
			} else if (fill_value[0] == '=') {
				char adjusted[EDITBUF_SIZE];

				formula_shift_refs(fill_value, adjusted, sizeof(adjusted),
				                   row - row0, col - col0);
				snprintf(text, sizeof(text), "%s", adjusted);
			} else {
				snprintf(text, sizeof(text), "%s", fill_value);
			}
			set_cell_input_recorded(ui, row, col, text);
		}
	}
	undo_commit(ui);
	set_status(ui, "");
}

static void
run_today(UI *ui, char *argv[], int argc)
{
	int row0, col0, row1, col1;
	char text[32];
	int arg_count;

	if (argc > 2) {
		set_status(ui, "error: use :today [range]");
		return;
	}
	arg_count = command_target_range(ui, argv, argc, 1,
	                                 &row0, &col0, &row1, &col1);
	if (argc == 2 && arg_count != 1) {
		set_status(ui, "error: use :today [range]");
		return;
	}
	if (date_today_iso(text, sizeof(text)) != 0) {
		set_status(ui, "error: cannot get current date");
		return;
	}
	undo_begin(ui);
	for (int row = row0; row <= row1; row++) {
		for (int col = col0; col <= col1; col++)
			set_cell_input_recorded(ui, row, col, text);
	}
	undo_commit(ui);
	set_status(ui, "");
}

static int
parse_hidden_args(char *argv[], int argc, int *is_row,
                  int *row0, int *row1, int *col0, int *col1)
{
	int start_row;
	int start_col;
	int end_row;
	int end_col;

	if (argc != 3)
		return -1;
	if (strcmp(argv[1], "row") == 0) {
		*is_row = 1;
		if (parse_row_range(argv[2], row0, row1) == 0)
			return 0;
		if (parse_range(argv[2], row0, &start_col, row1, &end_col) == 0)
			return 0;
	} else if (strcmp(argv[1], "col") == 0) {
		*is_row = 0;
		if (parse_column_range(argv[2], col0, col1) == 0)
			return 0;
		if (parse_range(argv[2], &start_row, col0, &end_row, col1) == 0)
			return 0;
	}
	return -1;
}

static void
set_hidden_range(UI *ui, int is_row, int row0, int row1,
                 int col0, int col1, int hidden)
{
	undo_begin(ui);
	if (is_row) {
		for (int row = row0; row <= row1; row++) {
			int before = sheet_is_row_hidden(ui->sheet, row);

			record_set_row_hidden(ui, row, before, hidden);
			sheet_set_row_hidden(ui->sheet, row, hidden);
		}
		if (hidden) {
			while (ui->cur_row >= row0 && ui->cur_row <= row1) {
				if (ui->cur_row < MAX_ROW)
					ui->cur_row++;
				else
					ui->cur_row--;
				if (!sheet_is_row_hidden(ui->sheet, ui->cur_row))
					break;
			}
		}
	} else {
		for (int col = col0; col <= col1; col++) {
			int before = sheet_is_col_hidden(ui->sheet, col);

			record_set_col_hidden(ui, col, before, hidden);
			sheet_set_col_hidden(ui->sheet, col, hidden);
		}
		if (hidden) {
			while (ui->cur_col >= col0 && ui->cur_col <= col1) {
				if (ui->cur_col < MAX_COL)
					ui->cur_col++;
				else
					ui->cur_col--;
				if (!sheet_is_col_hidden(ui->sheet, ui->cur_col))
					break;
			}
			while (ui->cur_col <= MAX_COL &&
			       sheet_is_col_hidden(ui->sheet, ui->cur_col))
				ui->cur_col++;
			if (ui->cur_col > MAX_COL)
				ui->cur_col = col0 > 0 ? col0 - 1 : 0;
		}
	}
	ui_clamp_view(ui);
	undo_commit(ui);
}

void
command_execute(UI *ui)
{
	char line[sizeof(ui->commandbuf)];
	char *argv[COMMAND_MAX_ARGS];
	int argc;

	command_history_add(ui, ui->commandbuf);
	snprintf(line, sizeof(line), "%s", ui->commandbuf);
	argc = split_args(line, argv, COMMAND_MAX_ARGS);

	if (argc < 0) {
		set_status(ui, "error: too many arguments");
		ui->mode = ui->command_return_mode;
		command_clear(ui);
		return;
	}
	if (argc == 0) {
		set_status(ui, "");
	} else if (strcmp(argv[0], "bg") == 0) {
		unsigned char red;
		unsigned char green;
		unsigned char blue;

		if (argc == 2 && strcmp(argv[1], "none") == 0) {
			apply_style_to_selection(ui, 1, 0, 0, 0, 0);
			set_status(ui, "");
		} else if (argc == 2 && parse_hex_color(argv[1], &red, &green, &blue) == 0) {
			apply_style_to_selection(ui, 1, 1, red, green, blue);
			set_status(ui, "");
		} else {
			set_status(ui, "error: use :bg #rgb, #rrggbb, or none");
		}
	} else if (strcmp(argv[0], "fg") == 0) {
		unsigned char red;
		unsigned char green;
		unsigned char blue;

		if (argc == 2 && strcmp(argv[1], "none") == 0) {
			apply_style_to_selection(ui, 0, 0, 0, 0, 0);
			set_status(ui, "");
		} else if (argc == 2 && parse_hex_color(argv[1], &red, &green, &blue) == 0) {
			apply_style_to_selection(ui, 0, 1, red, green, blue);
			set_status(ui, "");
		} else {
			set_status(ui, "error: use :fg #rgb, #rrggbb, or none");
		}
	} else if (strcmp(argv[0], "goto") == 0) {
		const char *end = NULL;
		int row;
		int col;

		if (argc == 2 && parse_cell_ref(argv[1], &end, &row, &col) == 0 &&
		    end && *end == '\0') {
			ui->cur_row = row;
			ui->cur_col = col;
			set_status(ui, "");
		} else {
			set_status(ui, "error: use :goto A1");
		}
	} else if (strcmp(argv[0], "select") == 0) {
		int row0, col0, row1, col1;

		if (argc == 2 && parse_range(argv[1], &row0, &col0, &row1, &col1) == 0) {
			select_range(ui, row0, col0, row1, col1);
			set_status(ui, "");
		} else {
			set_status(ui, "error: use :select A1:B2");
		}
	} else if (strcmp(argv[0], "hide") == 0 || strcmp(argv[0], "show") == 0) {
		int hide = strcmp(argv[0], "hide") == 0;
		int is_row;
		int row0 = 0;
		int row1 = 0;
		int col0 = 0;
		int col1 = 0;

		if (parse_hidden_args(argv, argc, &is_row,
		                      &row0, &row1, &col0, &col1) != 0) {
			set_status(ui, hide ? "error: use :hide row|col <range>"
			                    : "error: use :show row|col <range>");
		} else {
			set_hidden_range(ui, is_row, row0, row1, col0, col1, hide);
			set_status(ui, "");
		}
	} else if (strcmp(argv[0], "rand") == 0) {
		run_rand(ui, argv, argc);
	} else if (strcmp(argv[0], "fill") == 0) {
		run_fill(ui, argv, argc);
	} else if (strcmp(argv[0], "today") == 0) {
		run_today(ui, argv, argc);
	} else if (strcmp(argv[0], "sort") == 0) {
		if (argc == 4 && strcmp(argv[1], "asc") == 0)
			run_sort(ui, argv[2], argv[3], 0);
		else if (argc == 4 && strcmp(argv[1], "desc") == 0)
			run_sort(ui, argv[2], argv[3], 1);
		else
			set_status(ui, "error: use :sort asc|desc <key-range> <table-range>");
	} else if (strcmp(argv[0], "w") == 0) {
		if (argc != 1) {
			set_status(ui, "error: use :w");
		} else {
			save_sheet(ui);
		}
	} else if (strcmp(argv[0], "q") == 0) {
		if (argc != 1) {
			set_status(ui, "error: use :q");
		} else {
			ui->running = 0;
			clear_status(ui);
		}
	} else if (strcmp(argv[0], "wq") == 0) {
		if (argc != 1) {
			set_status(ui, "error: use :wq");
		} else if (save_sheet(ui) == 0) {
			ui->running = 0;
		}
	} else {
		set_status(ui, "error: unknown command");
	}

	ui->mode = ui->command_return_mode;
	command_clear(ui);
}
