#pragma region "Includes"

	#include "Readinput/terminal.hpp"
	#include "Readinput/display.hpp"
	#include "Readinput/readinput.hpp"
	#include "Readinput/termcaps.hpp"

	#include <sys/ioctl.h>
	#include "Readinput/terminfo.hpp"
	#include <cstdlib>														// malloc(), free()
	#include <cstring>														// memcpy(), strlen(), strdup()
	#include <cctype>														// isspace(), isalnum()
	#include <unistd.h>														// write(), read()

#pragma endregion

#pragma region "Variables"

	t_terminal		terminal;
	t_editor		editor = { 1, 0, 0, 1, 0, 0 };							// emacs, vi, hide_ctrl_chars, multiwidth_chars, system_clipboard, notify

#pragma endregion

#pragma region "Utils"

	#pragma region "Char Size"

		size_t char_size(unsigned char c) {
			if (c >= 0xF0) return(4);
			if (c >= 0xE0) return(3);
			if (c >= 0xC0) return(2);

			return (1);
		}

	#pragma endregion

	#pragma region "Char Width"

		#pragma region "Width"

			// Ancho en columnas del carácter que empieza en position, con wcwidth
			size_t char_width(size_t position, const char *value) {
				size_t bytes;

				if (!value[position]) return (0);
				return (display_char_width(&value[position], strlen(&value[position]), &bytes));
			}

			size_t chars_width(size_t from, size_t to, const char *value) {
				size_t total_chars = 0;

				if (from < to) {
					while (from < to) {
						total_chars += char_width(from, value);
						do { from++; } while (from < to && (value[from] & 0xC0) == 0x80);
					}
				} else if (to < from) {
					while (to < from) {
						total_chars += char_width(to, value);
						do { to++; } while (to < from && (value[to] & 0xC0) == 0x80);
					}
				}

				return (total_chars);
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Char Prev"

		size_t char_prev(size_t position, const char *value) {
			if (position > 0)
				do { position--; } while (position > 0 && (value[position] & 0xC0) == 0x80);
			return (position);
		}

	#pragma endregion

	#pragma region "Colors"

		#pragma region "Length"
			
			size_t nocolor_length(const char *str) {
				if (!str)
					return 0;

				int length = 0;
				size_t i = 0;
				while (str[i]) {
					if (str[i] == '\033') {
						i++;
						if (str[i] == '[') {
							while (str[i] && str[i] != 'm') i++;
							if (str[i] == 'm') i++;
						}
					} else {
						length++;
						i++;
					}
				}
				return length;
			}

		#pragma endregion

		#pragma region "Remove"

			char *remove_colors(const char *str) {
				if (!str) return (NULL);

				size_t length = nocolor_length(str);
				if (length == strlen(str)) return (strdup(str));

				char *result = static_cast<char *>(malloc(length + 1));
				size_t i = 0, j = 0;

				while (str[i]) {
					if (str[i] == '\033') {
						i++;
						if (str[i] == '[') {
							while (str[i] && str[i] != 'm') i++;
							if (str[i] == 'm') i++;
						}
					} else result[j++] = str[i++];
				} result[j] = '\0';

				return (result);
			}

		#pragma endregion

	#pragma endregion

#pragma endregion

#pragma region "Initialize"

	// El tamaño real sale del terminal. terminfo solo sirve si no responde, como en un fichero
	void terminal_update_limits() {
		struct winsize size;

		if (!ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) && size.ws_col && size.ws_row) {
			terminal.rows = size.ws_row;
			terminal.cols = size.ws_col;
			return;
		}

		int rows = terminfo_number(TI_LINES);
		int cols = terminfo_number(TI_COLUMNS);
		terminal.rows = 24;
		terminal.cols = 80;
		if (rows > 0) terminal.rows = rows;
		if (cols > 0) terminal.cols = cols;
	}

	int terminal_initialize() {
		const char *termtype = getenv("TERM");
		if (!termtype) { termtype = "dumb"; editor.emacs = 0; editor.vi = 0; }

		int success = terminfo_load(termtype);
		if (success < 0)	{ write(STDERR_FILENO, "Could not access the termcap data base.\n", 41);	return (1); }
		if (success == 0)	{ write(STDERR_FILENO, "Terminal type is not defined.\n", 31);				return (1); }

		terminal_update_limits();

		return (0);
	}

#pragma endregion
