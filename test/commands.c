#include "src/date.h"
#include "src/util.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

static void
check_iso_date(const char *input, int days, const char *expect,
               const char *label)
{
	char output[32] = { 0 };
	int valid = date_is_iso(input);

	if (days == 0) {
		if (valid != (expect != NULL)) {
			printf("FAIL %-32s got=%d\n", label, valid);
			failures++;
		} else {
			printf("OK   %-32s\n", label);
		}
		return;
	}
	if (!expect) {
		if (date_shift_iso(input, days, output, sizeof(output)) == 0) {
			printf("FAIL %-32s expected error got=[%s]\n", label, output);
			failures++;
		} else {
			printf("OK   %-32s\n", label);
		}
		return;
	}
	if (date_shift_iso(input, days, output, sizeof(output)) != 0 ||
	    strcmp(output, expect) != 0) {
		printf("FAIL %-32s expected=[%s] got=[%s]\n",
		       label, expect, output[0] ? output : "(error)");
		failures++;
	} else {
		printf("OK   %-32s [%s]\n", label, output);
	}
}

static void
check_split(const char *input, int max_args, int expect,
            const char *label)
{
	char buffer[64];
	char *argv[4];
	int argc;

	snprintf(buffer, sizeof(buffer), "%s", input);
	argc = split_args(buffer, argv, max_args);
	if (argc != expect) {
		printf("FAIL %-32s expected=%d got=%d\n", label, expect, argc);
		failures++;
	} else {
		printf("OK   %-32s [%d]\n", label, argc);
	}
}

int
main(void)
{
	char today[32];
	char line[64];
	char *argv[4];

	check_iso_date("2026-12-26", 0, "2026-12-26", "ISO date valid");
	check_iso_date("2026-2-26", 0, NULL, "single-digit month rejected");
	check_iso_date("12-3-4", 0, NULL, "short date rejected");
	check_iso_date("2026-12-26 ", 0, NULL, "trailing space rejected");
	check_iso_date("2026-13-01", 0, NULL, "invalid month rejected");
	check_iso_date("2026-12-32", 0, NULL, "invalid day rejected");
	check_iso_date("2026-02-29", 0, NULL, "non-leap Feb 29 rejected");
	check_iso_date("2024-02-29", 0, "2024-02-29", "leap Feb 29 valid");
	check_iso_date(NULL, 0, NULL, "null date rejected");

	check_iso_date("2026-12-26", 1, "2026-12-27", "shift next day");
	check_iso_date("2026-12-31", 1, "2027-01-01", "shift across year");
	check_iso_date("2024-02-28", 1, "2024-02-29", "shift leap day");
	check_iso_date("2026-03-01", -1, "2026-02-28", "shift backward");
	check_iso_date("invalid", 1, NULL, "shift invalid rejected");

	if (date_today_iso(today, sizeof(today)) != 0 || !date_is_iso(today)) {
		printf("FAIL %-32s [%s]\n", "today ISO format", today);
		failures++;
	} else {
		printf("OK   %-32s [%s]\n", "today ISO format", today);
	}

	check_split("", 4, 0, "split empty");
	check_split("  a\tb  ", 4, 2, "split spaces and tabs");
	check_split("rand 1 15 A1:A10", 4, 4, "split four args");
	check_split("a b c", 2, -1, "split overflow");

	snprintf(line, sizeof(line), "%s", "rand 1 15 A1:A10");
	if (split_args(line, argv, 4) != 4 || strcmp(argv[3], "A1:A10") != 0) {
		printf("FAIL split values\n");
		failures++;
	} else {
		printf("OK   split values\n");
	}

	printf(failures ? "FAILURES %d\n" : "ALL OK\n", failures);
	return failures != 0;
}
