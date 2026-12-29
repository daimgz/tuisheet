#include "term.h"
#include "config.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#define PUSHBUF_SIZE      8
#define PRINTF_BUF_SIZE   256
#define DEFAULT_ROWS      24
#define DEFAULT_COLS      80
#define ESC_BYTE          0x1b
#define CTRL_Q_BYTE       17
#define CTRL_S_BYTE       19
#define BACKSPACE_DEL     0x7f
#define BACKSPACE_BS      0x08
#define ASCII_PRINT_MIN   32
#define ASCII_PRINT_MAX   127
#define ESC_READ_TENTHS   1
#define MOUSE_MODIFIER_MASK 0x1Cu /* Shift=4, Alt=8, Ctrl=16 */
#define MOUSE_WHEEL_UP      64u
#define MOUSE_WHEEL_DOWN    65u
#define MOUSE_WHEEL_LEFT    66u
#define MOUSE_WHEEL_RIGHT   67u

static struct termios orig_termios;
static int raw_active = 0;

static char outbuf[OUTBUF_SIZE];
static size_t outlen = 0;

/* Bytes read ahead while probing an ESC sequence. Prevents losing an ESC
 * followed by another ESC or by a regular key. */
static unsigned char pushbuf[PUSHBUF_SIZE];
static size_t pushlen = 0;
static size_t pushpos = 0;

static void
out_flush_internal(void)
{
	if (outlen == 0)
		return;
	for (size_t offset = 0; offset < outlen;) {
		ssize_t written = write(STDOUT_FILENO, outbuf + offset,
		                        outlen - offset);
		if (written < 0) {
			if (errno == EINTR)
				continue;
			break;
		}
		offset += (size_t)written;
	}
	outlen = 0;
}

void
term_write(const char *text, size_t length)
{
	if (length == 0)
		return;
	if (length > sizeof(outbuf)) {
		out_flush_internal();
		for (size_t offset = 0; offset < length;) {
			ssize_t written = write(STDOUT_FILENO, text + offset,
			                        length - offset);
			if (written < 0) {
				if (errno == EINTR)
					continue;
				break;
			}
			offset += (size_t)written;
		}
		return;
	}
	if (outlen + length > sizeof(outbuf))
		out_flush_internal();
	memcpy(outbuf + outlen, text, length);
	outlen += length;
}

void
term_printf(const char *fmt, ...)
{
	char buffer[PRINTF_BUF_SIZE];
	va_list args;
	int length;

	va_start(args, fmt);
	length = vsnprintf(buffer, sizeof(buffer), fmt, args);
	va_end(args);

	if (length < 0)
		return;
	if ((size_t)length >= sizeof(buffer)) {
		term_write(buffer, sizeof(buffer) - 1);
		return;
	}
	term_write(buffer, (size_t)length);
}

void
term_flush(void)
{
	out_flush_internal();
}

int
term_init(void)
{
	struct termios raw;

	if (tcgetattr(STDIN_FILENO, &orig_termios) == -1)
		return -1;

	raw = orig_termios;
	raw.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
	raw.c_oflag &= ~(OPOST);
	raw.c_cflag |= CS8;
	raw.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
	raw.c_cc[VMIN] = 1;
	raw.c_cc[VTIME] = 0;

	if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == -1)
		return -1;

	raw_active = 1;
	pushlen = pushpos = 0;
	outlen = 0;
	term_hide_cursor(1);
	term_write("\x1b[?1000h\x1b[?1002h\x1b[?1006h", 28);
	term_clear();
	term_flush();
	return 0;
}

void
term_shutdown(void)
{
	if (!raw_active)
		return;

	term_hide_cursor(0);
	term_write("\x1b[?1000l\x1b[?1002l\x1b[?1006l", 28);
	term_clear();
	term_move(0, 0);
	term_flush();
	tcsetattr(STDIN_FILENO, TCSAFLUSH, &orig_termios);
	raw_active = 0;
}

int
term_size(int *rows, int *cols)
{
	struct winsize window_size;

	if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &window_size) == -1 ||
	    window_size.ws_col == 0) {
		if (rows)
			*rows = DEFAULT_ROWS;
		if (cols)
			*cols = DEFAULT_COLS;
		return -1;
	}
	if (rows)
		*rows = window_size.ws_row;
	if (cols)
		*cols = window_size.ws_col;
	return 0;
}

void
term_clear(void)
{
	term_write("\x1b[2J", 4);
}

void
term_move(int row, int col)
{
	term_printf("\x1b[%d;%dH", row + 1, col + 1);
}

void
term_hide_cursor(int hide)
{
	term_write(hide ? "\x1b[?25l" : "\x1b[?25h", 6);
}

static int
read_byte_raw(unsigned char *out_byte)
{
	for (;;) {
		ssize_t count = read(STDIN_FILENO, out_byte, 1);

		if (count == 1)
			return 1;
		if (count == 0)
			return 0;
		if (errno == EINTR)
			continue;
		return -1;
	}
}

static int
read_byte(unsigned char *out_byte)
{
	if (pushpos < pushlen) {
		*out_byte = pushbuf[pushpos++];
		return 1;
	}
	return read_byte_raw(out_byte);
}

static int
read_byte_timed(unsigned char *out_byte)
{
	struct termios current;
	struct termios timed;
	ssize_t count;

	if (pushpos < pushlen) {
		*out_byte = pushbuf[pushpos++];
		return 1;
	}
	if (tcgetattr(STDIN_FILENO, &current) == -1)
		return read_byte_raw(out_byte);

	timed = current;
	timed.c_cc[VMIN] = 0;
	timed.c_cc[VTIME] = ESC_READ_TENTHS;
	tcsetattr(STDIN_FILENO, TCSANOW, &timed);
	count = read(STDIN_FILENO, out_byte, 1);
	tcsetattr(STDIN_FILENO, TCSANOW, &current);

	return count == 1 ? 1 : 0;
}

static void
unread_bytes(const unsigned char *bytes, size_t count)
{
	size_t remaining;

	if (count == 0)
		return;
	remaining = pushlen - pushpos;
	if (count + remaining > sizeof(pushbuf))
		count = sizeof(pushbuf) - remaining;
	if (count == 0)
		return;

	memmove(pushbuf + count, pushbuf + pushpos, remaining);
	memcpy(pushbuf, bytes, count);
	pushlen = count + remaining;
	pushpos = 0;
}

int
term_read_key(Key *key)
{
	unsigned char byte;

	key->type = KEY_NONE;
	key->ch = 0;
	if (read_byte(&byte) <= 0)
		return -1;

	if (byte == ESC_BYTE) {
		unsigned char second;

		if (!read_byte_timed(&second)) {
			key->type = KEY_ESC; /* standalone ESC */
			return 0;
		}

		if (second == '[') {
			unsigned char third;

			if (!read_byte_timed(&third)) {
				unread_bytes(&second, 1);
				key->type = KEY_ESC;
				return 0;
			}
			if (third == '<') {
				unsigned char fourth;
				unsigned int button = 0;
				unsigned int col = 0;
				unsigned int row = 0;
				int phase = 0;

				for (;;) {
					if (!read_byte_timed(&fourth)) {
						key->type = KEY_NONE;
						return 0;
					}
					if (fourth >= '0' && fourth <= '9') {
						if (phase == 0)
							button = button * 10u + (unsigned int)(fourth - '0');
						else if (phase == 1)
							col = col * 10u + (unsigned int)(fourth - '0');
						else
							row = row * 10u + (unsigned int)(fourth - '0');
					} else if (fourth == ';') {
						phase++;
					} else if (fourth == 'M' || fourth == 'm') {
						unsigned int wheel = button & ~MOUSE_MODIFIER_MASK;
						int shift = (button & 4u) != 0;

						key->row = (row > 0) ? (int)row - 1 : 0;
						key->col = (col > 0) ? (int)col - 1 : 0;
						if (wheel >= MOUSE_WHEEL_UP &&
						    wheel <= MOUSE_WHEEL_RIGHT) {
							if (fourth != 'M') {
								key->type = KEY_NONE;
							} else if (shift && wheel == MOUSE_WHEEL_UP) {
								key->type = KEY_SCROLL_LEFT;
							} else if (shift && wheel == MOUSE_WHEEL_DOWN) {
								key->type = KEY_SCROLL_RIGHT;
							} else {
								key->type = (wheel == MOUSE_WHEEL_UP) ? KEY_SCROLL_UP :
								            (wheel == MOUSE_WHEEL_DOWN) ? KEY_SCROLL_DOWN :
								            (wheel == MOUSE_WHEEL_LEFT) ? KEY_SCROLL_LEFT :
								            KEY_SCROLL_RIGHT;
							}
						} else if (fourth == 'm' || (button & 3u) == 3u)
							key->type = KEY_MOUSE_RELEASE;
						else if ((button & 32u) != 0)
							key->type = KEY_MOUSE_DRAG;
						else
							key->type = KEY_MOUSE_PRESS;
						return 0;
					} else {
						key->type = KEY_NONE;
						return 0;
					}
				}
			}
			switch (third) {
			case 'A': key->type = KEY_UP; return 0;
			case 'B': key->type = KEY_DOWN; return 0;
			case 'C': key->type = KEY_RIGHT; return 0;
			case 'D': key->type = KEY_LEFT; return 0;
			case 'H': key->type = KEY_HOME; return 0;
			case 'F': key->type = KEY_END; return 0;
			case 'Z': key->type = KEY_SHIFT_TAB; return 0;
			case '1': /* Home ~ / CSI 1;2X (shift+arrow) */
			case '3': /* Delete ~ */
			case '4': /* End ~ */
			case '5': /* Page Up ~ */
			case '6': /* Page Down ~ */
			{
				unsigned char fourth;

				if (!read_byte_timed(&fourth)) {
					key->type = (third == '1') ? KEY_HOME :
					          (third == '3') ? KEY_DELETE : KEY_END;
					return 0;
				}
				if (fourth == '~') {
					key->type = (third == '1') ? KEY_HOME :
					          (third == '3') ? KEY_DELETE :
					          (third == '4') ? KEY_END :
					          (third == '5') ? KEY_PAGE_UP : KEY_PAGE_DOWN;
					return 0;
				}
				if (fourth == ';') {
					unsigned char modifier = 0;
					unsigned char direction = 0;

					if (read_byte_timed(&modifier) && read_byte_timed(&direction) &&
					    modifier == '2') {
						switch (direction) {
						case 'A': key->type = KEY_SHIFT_UP; return 0;
						case 'B': key->type = KEY_SHIFT_DOWN; return 0;
						case 'C': key->type = KEY_SHIFT_RIGHT; return 0;
						case 'D': key->type = KEY_SHIFT_LEFT; return 0;
						default:
							if (direction == '~')
								key->type = (third == '5') ? KEY_SHIFT_PAGE_UP : KEY_SHIFT_PAGE_DOWN;
							else
								key->type = KEY_NONE;
							return 0;
						}
					}
					/* Unknown/partial CSI 1;... sequence: ignore safely. */
					key->type = KEY_NONE;
					return 0;
				}
				unread_bytes(&fourth, 1);
				key->type = (third == '1') ? KEY_HOME :
				          (third == '3') ? KEY_DELETE : KEY_END;
				return 0;
			}
			default:
			{
				const unsigned char seq[2] = { second, third };

				unread_bytes(seq, 2);
				key->type = KEY_ESC;
				return 0;
			}
			}
		}

		if (second == 'O') {
			unsigned char third;

			if (!read_byte_timed(&third)) {
				unread_bytes(&second, 1);
				key->type = KEY_ESC;
				return 0;
			}
			if (third == 'H') { key->type = KEY_HOME; return 0; }
			if (third == 'F') { key->type = KEY_END; return 0; }
			{
				const unsigned char seq[2] = { second, third };

				unread_bytes(seq, 2);
			}
			key->type = KEY_ESC;
			return 0;
		}

		/* Not a sequence: push the byte back so it is not lost. */
		unread_bytes(&second, 1);
		key->type = KEY_ESC;
		return 0;
	}

	if (byte == '\r' || byte == '\n') { key->type = KEY_ENTER; return 0; }
	if (byte == '\t') { key->type = KEY_TAB; return 0; }
	if (byte == BACKSPACE_DEL || byte == BACKSPACE_BS) { key->type = KEY_BACKSPACE; return 0; }
	if (byte == CTRL_Q_BYTE) { key->type = KEY_CTRL_Q; return 0; }
	if (byte == CTRL_S_BYTE) { key->type = KEY_CTRL_S; return 0; }

	if (byte >= ASCII_PRINT_MIN && byte < ASCII_PRINT_MAX) {
		key->type = KEY_CHAR;
		key->ch = byte;
		return 0;
	}

	return 0; /* KEY_NONE */
}
