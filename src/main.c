#include "sheet.h"
#include "term.h"
#include "ui.h"
#include "util.h"

#include <stdio.h>
#include <string.h>

static const char *APP_NAME = "tuisheet";
static const char *APP_VERSION = "0.1.0-alpha.1";

static void
usage(void)
{
	die("usage: %s [-h] [-v]", APP_NAME);
}

int
main(int argc, char *argv[])
{
	Sheet sheet;
	UI ui;

	for (int index = 1; index < argc; index++) {
		if (strcmp(argv[index], "-h") == 0 || strcmp(argv[index], "--help") == 0) {
			printf("usage: %s [options]\n\n", APP_NAME);
			printf("  -h, --help     show this help\n");
			printf("  -v, --version  show version\n");
			return 0;
		}
		if (strcmp(argv[index], "-v") == 0 || strcmp(argv[index], "--version") == 0) {
			printf("%s %s\n", APP_NAME, APP_VERSION);
			return 0;
		}
		usage();
	}

	sheet_init(&sheet);

	if (term_init() == -1)
		die("term_init: could not initialize terminal");

	ui_init(&ui, &sheet);
	ui_run(&ui);

	term_shutdown();
	sheet_free(&sheet);
	return 0;
}

