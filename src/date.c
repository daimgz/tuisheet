#include "date.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static int
iso_number(const char *text, int length)
{
	int value = 0;

	for (int i = 0; i < length; i++)
		value = value * 10 + (text[i] - '0');
	return value;
}

static int
parse_iso_date(const char *literal, int *year, int *month, int *day)
{
	static const int days_in_month[12] = {
		31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
	};
	int y;
	int m;
	int d;
	int max_day;

	if (!literal || strlen(literal) != 10)
		return -1;
	for (int index = 0; index < 10; index++) {
		if (index == 4 || index == 7) {
			if (literal[index] != '-')
				return -1;
		} else if (!isdigit((unsigned char)literal[index])) {
			return -1;
		}
	}
	y = iso_number(literal, 4);
	m = iso_number(literal + 5, 2);
	d = iso_number(literal + 8, 2);
	if (m < 1 || m > 12 || d < 1)
		return -1;
	max_day = days_in_month[m - 1];
	if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0))
		max_day = 29;
	if (d > max_day)
		return -1;
	*year = y;
	*month = m;
	*day = d;
	return 0;
}

int
date_is_iso(const char *literal)
{
	int year;
	int month;
	int day;

	return parse_iso_date(literal, &year, &month, &day) == 0;
}

int
date_shift_iso(const char *literal, int days, char *output, size_t output_size)
{
	int year;
	int month;
	int day;
	struct tm tm;
	time_t raw;

	if (parse_iso_date(literal, &year, &month, &day) != 0)
		return -1;
	memset(&tm, 0, sizeof(tm));
	tm.tm_year = year - 1900;
	tm.tm_mon = month - 1;
	tm.tm_mday = day + days;
	tm.tm_isdst = -1;
	raw = mktime(&tm);
	if (raw == (time_t)-1)
		return -1;
	if (!localtime_r(&raw, &tm))
		return -1;
	if (snprintf(output, output_size, "%04d-%02d-%02d",
	             tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday) < 0)
		return -1;
	return 0;
}

int
date_today_iso(char *output, size_t output_size)
{
	time_t now = time(NULL);
	struct tm local;

	if (!localtime_r(&now, &local))
		return -1;
	if (snprintf(output, output_size, "%04d-%02d-%02d",
	             local.tm_year + 1900, local.tm_mon + 1, local.tm_mday) < 0)
		return -1;
	return 0;
}
