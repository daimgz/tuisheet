#include "util.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void
die(const char *fmt, ...)
{
	va_list ap;
	int saved_errno = errno;

	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);

	if (fmt[0] && fmt[strlen(fmt) - 1] == ':')
		fprintf(stderr, " %s", strerror(saved_errno));
	fputc('\n', stderr);

	exit(1);
}

void *
ecalloc(size_t nmemb, size_t size)
{
	void *p = calloc(nmemb, size);

	if (!p)
		die("calloc:");
	return p;
}


void *
erealloc(void *ptr, size_t size)
{
	void *next = realloc(ptr, size);

	if (!next)
		die("realloc:");
	return next;
}

char *
estrdup(const char *text)
{
	char *copy;

	if (!text)
		return NULL;
	copy = strdup(text);
	if (!copy)
		die("strdup:");
	return copy;
}

/* Splits line in place on spaces/tabs. Returns -1 if max_args is exceeded. */
int
split_args(char *line, char *argv[], int max_args)
{
	int argc = 0;
	char *cursor = line;

	while (*cursor != '\0') {
		while (*cursor == ' ' || *cursor == '\t')
			cursor++;
		if (*cursor == '\0')
			break;
		if (argc >= max_args)
			return -1;
		argv[argc++] = cursor;
		while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t')
			cursor++;
		if (*cursor == '\0')
			break;
		*cursor++ = '\0';
	}
	return argc;
}
