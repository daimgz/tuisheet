#include "src/date.h"
#include "src/util.h"

#include <stdio.h>
#include <string.h>

#define MAX_TEST_ARGS 8

static int failures = 0;

static void
check_date_valid(const char *input, int expect, const char *label)
{
	int valid = date_is_iso(input);

	if (valid != expect) {
		printf("FAIL %-32s expected=%d got=%d\n", label, expect, valid);
		failures++;
	} else {
		printf("OK   %-32s\n", label);
	}
}

static void
check_date_shift(const char *input, int days, const char *expect,
                 const char *label)
{
	char output[32] = { 0 };
	int result = date_shift_iso(input, days, output, sizeof(output));

	if (!expect) {
		if (result == 0) {
			printf("FAIL %-32s expected error got=[%s]\n", label, output);
			failures++;
		} else {
			printf("OK   %-32s\n", label);
		}
	} else if (result != 0 || strcmp(output, expect) != 0) {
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
	char *argv[MAX_TEST_ARGS];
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
	char *argv[MAX_TEST_ARGS];

	check_date_valid("2026-12-26", 1, "ISO date valid");
	check_date_valid("2026-2-26", 0, "single-digit month rejected");
	check_date_valid("12-3-4", 0, "short date rejected");
	check_date_valid("2026-12-26 ", 0, "trailing space rejected");
	check_date_valid("2026-13-01", 0, "invalid month rejected");
	check_date_valid("2026-12-32", 0, "invalid day rejected");
	check_date_valid("2026-02-29", 0, "non-leap Feb 29 rejected");
	check_date_valid("2024-02-29", 1, "leap Feb 29 valid");
	check_date_valid(NULL, 0, "null date rejected");

	check_date_shift("2026-12-26", 1, "2026-12-27", "shift next day");
	check_date_shift("2026-12-31", 1, "2027-01-01", "shift across year");
	check_date_shift("2024-02-28", 1, "2024-02-29", "shift leap day");
	check_date_shift("2026-03-01", -1, "2026-02-28", "shift backward");
	check_date_shift("2026-01-01", 365, "2027-01-01", "shift 365 days");
	check_date_shift("2024-01-01", 365, "2024-12-31", "shift leap year 365");
	check_date_shift("invalid", 1, NULL, "shift invalid rejected");

	if (date_today_iso(today, sizeof(today)) != 0 || !date_is_iso(today)) {
		printf("FAIL %-32s [%s]\n", "today ISO format", today);
		failures++;
	} else {
		printf("OK   %-32s [%s]\n", "today ISO format", today);
	}

	check_split("", MAX_TEST_ARGS, 0, "split empty");
	check_split("  a\tb  ", MAX_TEST_ARGS, 2, "split spaces and tabs");
	check_split("rand 1 15 A1:A10", MAX_TEST_ARGS, 4, "split four args");
	check_split("a b c d e f g h", MAX_TEST_ARGS, 8, "split eight args");
	check_split("a b c d e f g h i", MAX_TEST_ARGS, -1, "split nine args");
	check_split("a b c", 2, -1, "split overflow");

	snprintf(line, sizeof(line), "%s", "rand 1 15 A1:A10");
	if (split_args(line, argv, MAX_TEST_ARGS) != 4 ||
	    strcmp(argv[3], "A1:A10") != 0) {
		printf("FAIL split values\n");
		failures++;
	} else {
		printf("OK   split values\n");
	}

	printf(failures ? "FAILURES %d\n" : "ALL OK\n", failures);
	return failures != 0;
}
