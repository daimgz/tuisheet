include config.mk

SRC = src/main.c src/term.c src/cell.c src/sheet.c src/formula.c src/formula_functions.c src/file.c src/edit.c src/render.c src/commands.c src/date.c src/ui.c src/util.c
HDR = src/term.h src/cell.h src/sheet.h src/formula.h src/formula_functions.h \
	src/file.h src/edit.h src/render.h src/commands.h src/date.h \
	src/ui.h src/ui_internal.h src/util.h
OBJ = ${SRC:.c=.o}
BIN = tuisheet
PYTHON = python3

all: ${BIN}

config.h:
	cp config.def.h $@

${OBJ}: config.h ${HDR} config.mk

src/%.o: src/%.c
	${CC} ${CFLAGS} -c -o $@ $<

${BIN}: ${OBJ}
	${CC} ${CFLAGS} -o $@ ${OBJ} ${LDFLAGS}

clean:
	rm -f ${OBJ} ${BIN} test/cell_sheet test/commands

test-c:
	${CC} ${CFLAGS} -o test/cell_sheet test/cell_sheet.c src/cell.c src/sheet.c src/formula.c src/formula_functions.c src/file.c src/util.c ${LDFLAGS}
	./test/cell_sheet
	${CC} ${CFLAGS} -o test/commands test/commands.c src/date.c src/util.c ${LDFLAGS}
	./test/commands

check: ${BIN} test-c
	${PYTHON} test/smoke.py

install: all
	mkdir -p ${DESTDIR}${BINDIR}
	cp -f ${BIN} ${DESTDIR}${BINDIR}/${BIN}
	chmod 755 ${DESTDIR}${BINDIR}/${BIN}

uninstall:
	rm -f ${DESTDIR}${BINDIR}/${BIN}

dist: clean
	mkdir -p ${BIN}-${VERSION}
	cp -R Makefile README.md LICENSE config.def.h config.mk ${SRC} ${HDR} \
		examples patches test ${BIN}-${VERSION}
	tar -cf ${BIN}-${VERSION}.tar ${BIN}-${VERSION}
	gzip -f ${BIN}-${VERSION}.tar
	rm -rf ${BIN}-${VERSION}

.PHONY: all clean check install uninstall dist
