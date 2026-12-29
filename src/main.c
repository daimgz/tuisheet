#include "file.h"
#include "sheet.h"
#include "term.h"
#include "ui.h"
#include "util.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#ifndef APP_VERSION
#define APP_VERSION "unknown"
#endif

static const char *APP_NAME = "tuisheet";

static void
usage(void)
{
	die("usage: %s [-h] [-v] [file]", APP_NAME);
}

int
main(int argc, char *argv[])
{
	Sheet sheet;
	UI ui;
	const char *file_path = NULL;

	for (int index = 1; index < argc; index++) {
		if (strcmp(argv[index], "-h") == 0 || strcmp(argv[index], "--help") == 0) {
			printf("usage: %s [options] [file]\n\n", APP_NAME);
			printf("  -h, --help     show this help\n");
			printf("  -v, --version  show version\n");
			return 0;
		}
		if (strcmp(argv[index], "-v") == 0 || strcmp(argv[index], "--version") == 0) {
			printf("%s %s\n", APP_NAME, APP_VERSION);
			return 0;
		}
		if (argv[index][0] == '-' && argv[index][1] != '\0')
			usage();
		if (file_path)
			usage();
		file_path = argv[index];
	}

	sheet_init(&sheet);
	if (file_path && sheet_load(&sheet, file_path) == -1) {
		if (errno != ENOENT)
			die("load %s:", file_path);
	}

	if (term_init() == -1)
		die("term_init: could not initialize terminal");

	ui_init(&ui, &sheet, file_path);
	ui_run(&ui);

	term_shutdown();
	sheet_free(&sheet);
	return 0;
}

