#include "date.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

int
date_is_iso(const char *literal)
{
	static const int days_in_month[12] = {
		31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
	};
	int year;
	int month;
	int day;
	int max_day;

	if (!literal || strlen(literal) != 10)
		return 0;
	for (int index = 0; index < 10; index++) {
		if (index == 4 || index == 7) {
			if (literal[index] != '-')
				return 0;
		} else if (!isdigit((unsigned char)literal[index])) {
			return 0;
		}
	}
	if (sscanf(literal, "%d-%d-%d", &year, &month, &day) != 3)
		return 0;
	if (month < 1 || month > 12 || day < 1)
		return 0;
	max_day = days_in_month[month - 1];
	if (month == 2 && ((year % 4 == 0 && year % 100 != 0) ||
	                   year % 400 == 0))
		max_day = 29;
	return day <= max_day;
}

int
date_shift_iso(const char *literal, int days, char *output, size_t output_size)
{
	int year;
	int month;
	int day;
	struct tm tm;
	time_t raw;

	if (!date_is_iso(literal) ||
	    sscanf(literal, "%d-%d-%d", &year, &month, &day) != 3)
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
