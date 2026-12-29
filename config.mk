VERSION = 0.1.0-alpha.3

PREFIX = /usr/local
BINDIR = ${PREFIX}/bin

CPPFLAGS = -I. -D_XOPEN_SOURCE=700 -DAPP_VERSION=\"${VERSION}\"
CFLAGS   = -std=c99 -pedantic -Wall -Wextra -Os ${CPPFLAGS}
LDFLAGS  = -lm

CC = cc
