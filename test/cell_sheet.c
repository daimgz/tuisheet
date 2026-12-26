#include "src/sheet.h"
#include "src/file.h"

#include <stdio.h>
#include <string.h>

#define TEST_PATH "test/cell_sheet_test.tsh"

static int failures = 0;

static void
check_display(const Sheet *sheet, int row, int col, const char *expect,
              const char *label)
{
	char buffer[128];
	const char *got = cell_display(sheet_get_cell((Sheet *)sheet, row, col),
	                                     buffer, sizeof(buffer));

	if (!got || strcmp(got, expect) != 0) {
		printf("FAIL %-32s expected=[%s] got=[%s]\n",
		       label, expect, got ? got : "(null)");
		failures++;
	} else {
		printf("OK   %-32s [%s]\n", label, got);
	}
}

static void
check_style(const Cell *cell, int has_bg, int red, int green, int blue,
            int has_fg, int fr, int fg, int fb, const char *label)
{
	unsigned char r = 0, g = 0, b = 0;

	if (cell_has_bg(cell) != (unsigned char)has_bg ||
	    cell_has_fg(cell) != (unsigned char)has_fg) {
		printf("FAIL %-32s flags mismatch\n", label);
		failures++;
		return;
	}
	cell_bg_color(cell, &r, &g, &b);
	if (has_bg && (r != red || g != green || b != blue)) {
		printf("FAIL %-32s bg mismatch\n", label);
		failures++;
		return;
	}
	cell_fg_color(cell, &r, &g, &b);
	if (has_fg && (r != fr || g != fg || b != fb)) {
		printf("FAIL %-32s fg mismatch\n", label);
		failures++;
		return;
	}
	printf("OK   %-32s\n", label);
}

static void
check_error(const Sheet *sheet, int row, int col, ErrCode expect,
            const char *label)
{
	char buffer[128];
	Cell *cell = sheet_get_cell((Sheet *)sheet, row, col);
	const char *got = cell_display(cell, buffer, sizeof(buffer));
	const char *want = err_code_text(expect);

	if (!cell || cell->value.type != TYPE_ERR || cell->value.error != expect ||
	    cell->value.text != NULL || cell->value.text_owned != 0 ||
	    !got || strcmp(got, want) != 0) {
		printf("FAIL %-32s expected=[%s] got=[%s] code=%d\n",
		       label, want, got ? got : "(null)",
		       cell ? (int)cell->value.error : -1);
		failures++;
	} else {
		printf("OK   %-32s [%s]\n", label, got);
	}
}

int
main(void)
{
	Sheet sheet;
	Cell *cell;

	sheet_init(&sheet);

	sheet_set_input(&sheet, 0, 1, "name");
	sheet_set_input(&sheet, 1, 1, "ana");
	sheet_set_input(&sheet, 2, 1, "bob");
	sheet_filter_set_range(&sheet, 0, 1, 2, 1);
	sheet_filter_add(&sheet, 1, FILTER_CONTAINS, "ana");
	sheet_filter_apply(&sheet);
	if (!sheet_is_row_hidden(&sheet, 2)) {
		printf("FAIL filter hides non-matching row\n");
		failures++;
	} else {
		printf("OK   filter hides non-matching row\n");
	}
	sheet_filter_clear(&sheet);

	if (sheet_is_row_hidden(&sheet, 3)) {
		printf("FAIL hidden rows should start clear\n");
		failures++;
	} else {
		printf("OK   hidden rows start clear\n");
	}
	sheet_set_row_hidden(&sheet, 3, 1);
	if (!sheet_is_row_hidden(&sheet, 3)) {
		printf("FAIL set row hidden\n");
		failures++;
	} else {
		printf("OK   set row hidden\n");
	}
	sheet_clear_hidden_rows(&sheet);
	if (sheet_is_row_hidden(&sheet, 3)) {
		printf("FAIL clear hidden rows\n");
		failures++;
	} else {
		printf("OK   clear hidden rows\n");
	}

	if (sheet_is_col_hidden(&sheet, 2)) {
		printf("FAIL hidden cols should start clear\n");
		failures++;
	} else {
		printf("OK   hidden cols start clear\n");
	}
	sheet_set_col_hidden(&sheet, 2, 1);
	if (!sheet_is_col_hidden(&sheet, 2)) {
		printf("FAIL set col hidden\n");
		failures++;
	} else {
		printf("OK   set col hidden\n");
	}
	sheet_clear_hidden_cols(&sheet);
	if (sheet_is_col_hidden(&sheet, 2)) {
		printf("FAIL clear hidden cols\n");
		failures++;
	} else {
		printf("OK   clear hidden cols\n");
	}
	sheet_set_col_hidden(&sheet, -1, 1);
	sheet_set_col_hidden(&sheet, MAX_COL + 1, 1);

	sheet_set_row_hidden(&sheet, 3, 1);
	sheet_set_col_hidden(&sheet, 4, 1);

	sheet_set_input(&sheet, 0, 0, "hola");
	cell = sheet_get_cell(&sheet, 0, 0);
	if (!cell || cell->value.type != TYPE_TEXT || cell->value.text != NULL ||
	    cell->value.text_owned != 0) {
		printf("FAIL simple text shares formula storage\n");
		failures++;
	}
	check_display(&sheet, 0, 0, "hola", "simple text display");

	sheet_set_input(&sheet, 0, 1, "=IF(1=1,A1,\"no\")");
	cell = sheet_get_cell(&sheet, 0, 1);
	if (!cell || cell->value.type != TYPE_TEXT || !cell->value.text ||
	    !cell->value.text_owned) {
		printf("FAIL formula text owns its result\n");
		failures++;
	}
	check_display(&sheet, 0, 1, "hola", "formula text from cell");

	sheet_set_cell_bg(&sheet, 1, 0, 10, 20, 30);
	sheet_set_cell_fg(&sheet, 1, 0, 40, 50, 60);
	check_style(sheet_get_cell(&sheet, 1, 0), 1, 10, 20, 30, 1, 40, 50, 60,
	            "cell style accessors");

	sheet_set_input(&sheet, 0, 0, "");
	sheet_set_input(&sheet, 2, 0, "=SUM(A1)");
	check_display(&sheet, 2, 0, "0", "empty reference initial");
	sheet_set_input(&sheet, 0, 0, "7");
	check_display(&sheet, 2, 0, "7", "empty reference recalculates");
	sheet_set_input(&sheet, 0, 0, "10");
	check_display(&sheet, 2, 0, "10", "empty reference recalculates again");

	sheet_set_input(&sheet, 5, 0, "=1/0");
	check_error(&sheet, 5, 0, ERR_DIV0, "division by zero no alloc");
	sheet_set_input(&sheet, 5, 1, "=A6");
	check_error(&sheet, 5, 1, ERR_DIV0, "error code propagates");
	sheet_set_input(&sheet, 5, 2, "=MIN()");
	check_error(&sheet, 5, 2, ERR_NUM, "empty aggregate no alloc");
	sheet_set_input(&sheet, 5, 3, "txt");
	sheet_set_input(&sheet, 6, 3, "=SUM(D6)");
	check_error(&sheet, 6, 3, ERR_VALUE, "text in range no alloc");
	sheet_set_input(&sheet, 6, 4, "=D7");
	check_error(&sheet, 6, 4, ERR_VALUE, "value error propagates");
	sheet_set_input(&sheet, 7, 0, "=A8");
	sheet_set_input(&sheet, 7, 1, "=A8");
	check_error(&sheet, 7, 1, ERR_CYCLE, "cycle error no alloc");
	sheet_set_input(&sheet, 8, 0, "=B9");
	sheet_set_input(&sheet, 8, 1, "=A9");
	check_error(&sheet, 8, 0, ERR_CYCLE, "two-cell cycle A9");
	check_error(&sheet, 8, 1, ERR_CYCLE, "two-cell cycle B9");
	sheet_set_input(&sheet, 9, 0, "3");
	sheet_set_input(&sheet, 9, 1, "=A10+A10");
	check_display(&sheet, 9, 1, "6", "repeated ref evaluates");
	sheet_set_input(&sheet, 9, 0, "5");
	check_display(&sheet, 9, 1, "10", "repeated ref recalculates");
	sheet_set_input(&sheet, 9, 0, "");
	check_display(&sheet, 9, 1, "0", "repeated ref empty source");

	if (sheet_save(&sheet, TEST_PATH) != 0) {
		printf("FAIL save sheet\n");
		failures++;
	} else {
		Sheet loaded;

		sheet_init(&loaded);
		if (sheet_load(&loaded, TEST_PATH) != 0) {
			printf("FAIL load sheet\n");
			failures++;
		} else {
			check_display(&loaded, 0, 0, "10", "loaded simple text");
			check_display(&loaded, 0, 1, "10", "loaded formula text");
			check_display(&loaded, 2, 0, "10", "loaded formula result");
			check_style(sheet_get_cell(&loaded, 1, 0),
			            1, 10, 20, 30, 1, 40, 50, 60,
			            "loaded cell style");
			if (!sheet_is_row_hidden(&loaded, 3) || !sheet_is_col_hidden(&loaded, 4)) {
				printf("FAIL loaded hidden rows and columns\n");
				failures++;
			} else {
				printf("OK   loaded hidden rows and columns\n");
			}
		}
		sheet_free(&loaded);
	}
	remove(TEST_PATH);

	sheet_clear_cell_bg(&sheet, 1, 0);
	check_style(sheet_get_cell(&sheet, 1, 0), 0, 0, 0, 0, 1, 40, 50, 60,
	            "clear bg keeps fg");
	sheet_clear_cell_fg(&sheet, 1, 0);
	if (sheet_get_cell(&sheet, 1, 0) != NULL) {
		printf("FAIL clearing last style prunes empty cell\n");
		failures++;
	} else {
		printf("OK   clearing last style prunes empty cell\n");
	}

	sheet_free(&sheet);
	printf(failures ? "FAILURES %d\n" : "ALL OK\n", failures);
	return failures != 0;
}
