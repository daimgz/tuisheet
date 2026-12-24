include config.mk

SRC = src/main.c src/term.c src/sheet.c src/formula.c src/formula_functions.c src/file.c src/edit.c src/render.c src/ui.c src/util.c
OBJ = ${SRC:.c=.o}
BIN = tuisheet
PYTHON = python3

all: ${BIN}

config.h:
	cp config.def.h $@

${OBJ}: config.h config.mk

src/%.o: src/%.c
	${CC} ${CFLAGS} -c -o $@ $<

${BIN}: ${OBJ}
	${CC} ${CFLAGS} -o $@ ${OBJ} ${LDFLAGS}

clean:
	rm -f ${OBJ} ${BIN}

check: ${BIN}
	${PYTHON} test/smoke.py

install: all
	mkdir -p ${DESTDIR}${BINDIR}
	cp -f ${BIN} ${DESTDIR}${BINDIR}/${BIN}
	chmod 755 ${DESTDIR}${BINDIR}/${BIN}

uninstall:
	rm -f ${DESTDIR}${BINDIR}/${BIN}

dist: clean
	mkdir -p ${BIN}-${VERSION}
	cp -R Makefile README.md LICENSE config.def.h config.mk ${SRC} \
		src/term.h src/sheet.h src/formula.h src/file.h src/edit.h src/render.h src/ui.h src/util.h \
		patches test ${BIN}-${VERSION}
	tar -cf ${BIN}-${VERSION}.tar ${BIN}-${VERSION}
	gzip -f ${BIN}-${VERSION}.tar
	rm -rf ${BIN}-${VERSION}

.PHONY: all clean check install uninstall dist
