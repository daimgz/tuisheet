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
	const char *got = sheet_cell_display(sheet_get_cell((Sheet *)sheet, row, col),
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

int
main(void)
{
	Sheet sheet;
	Cell *cell;

	sheet_init(&sheet);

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
