VERSION = 0.1.0-alpha.1

PREFIX = /usr/local
BINDIR = ${PREFIX}/bin

CPPFLAGS = -I. -D_XOPEN_SOURCE=700
CFLAGS   = -std=c99 -pedantic -Wall -Wextra -Os ${CPPFLAGS}
LDFLAGS  = -lm

CC = cc
