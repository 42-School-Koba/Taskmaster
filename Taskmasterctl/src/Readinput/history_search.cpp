#pragma region "Includes"

	#include "Readinput/terminal.hpp"
	#include "Readinput/display.hpp"
	#include "Readinput/history.hpp"
	#include "Readinput/readinput.hpp"
	#include "Readinput/termcaps.hpp"
	#include <cstdlib>														// malloc(), free()
	#include <cstring>														// memcpy(), strlen(), strdup()
	#include <cctype>														// isspace(), isalnum()
	#include <unistd.h>														// write(), read()

	#include <string>															// std::string

#pragma endregion

#pragma region "Variables"

	enum e_search_mode { START, FORWARD, BACKWARD };

	t_buffer		search_buffer;
	int				hist_searching;							//	Indicates whether the terminal is in searching mode
	
	static int		initialized;

	static size_t	original_size, original_position, original_length;
	static char		*original_buffer;

	static size_t	history_pos;
	static int		no_match;
	static char		*match_show;

	static int		search_find(int mode);

#pragma endregion

#pragma region "Input"

	#pragma region "BackSpace"					("BackSpace")

		static void backspace() {
			if (!search_buffer.length || !search_buffer.position || search_buffer.position > search_buffer.length) { display_beep(); return; }

			size_t back_pos = 1;
			while (search_buffer.position - back_pos > 0 && (search_buffer.value[search_buffer.position - back_pos] & 0xC0) == 0x80) back_pos++;
			if (search_buffer.position < search_buffer.length)
				memmove(&search_buffer.value[search_buffer.position - back_pos], &search_buffer.value[search_buffer.position], search_buffer.length - search_buffer.position);
			search_buffer.position -= back_pos; search_buffer.length -= back_pos;
			search_buffer.value[search_buffer.length] = '\0';

			search_find(START);
		}

	#pragma endregion

	#pragma region "Char"

		// La tecla ya trae el carácter UTF-8 entero
		static int print_char() {
			size_t		c_size = buffer.key.len;
			const char	*new_char = (const char *)buffer.key.bytes;

			// Ignore multi-space chars
			if (!editor.multiwidth_chars && char_width(0, new_char) > 1) return (1);

			// Expand buffer if necessary
			if (search_buffer.position + c_size >= search_buffer.size - 1) {
				search_buffer.value = static_cast<char *>(realloc(search_buffer.value, search_buffer.size * 2));
				search_buffer.size *= 2;
			}

			// Insert all bytes of the character into the buffer
			for (size_t i = 0; i < c_size; i++) search_buffer.value[search_buffer.position++] = new_char[i];
			search_buffer.length += c_size;
			search_buffer.value[search_buffer.length] = '\0';

			search_find(START);
			return (1);
		}

	#pragma endregion

#pragma endregion

#pragma region "Internal"

	#pragma region "Exit"

		static int search_exit() {
			hist_searching = 0;
			initialized = 0;

			free(search_buffer.value);
			free(original_buffer);
			free(match_show);
			search_buffer.value = NULL;
			original_buffer = NULL;
			match_show = NULL;

			undo_push(0);

			return (0);
		}

	#pragma endregion

	#pragma region "Cancel"						("CTRL + G")
			
		// Vuelve a la línea de antes de la búsqueda, también su longitud: si no, se pintaría con la
		// de la última coincidencia, con NUL detrás
		static void restore_original() {
			char *value = static_cast<char *>(malloc(original_size));
			if (!value) return;

			memcpy(value, original_buffer, original_size);
			free(buffer.value);
			buffer.value = value;
			buffer.size = original_size;
			buffer.length = original_length;
			buffer.position = original_position;
		}

		static int search_cancel() {
			restore_original();
			return (search_exit());
		}
		
	#pragma endregion

	#pragma region "Find"

		#pragma region "Match"
			
			// La coincidencia se muestra resaltada, pero el buffer guarda la línea tal cual
			static int process_match(HIST_ENTRY *hist, size_t pos) {
				no_match = 0;
				free(match_show);
				std::string shown = std::string(hist->line, pos) + "\033[30;47m" + search_buffer.value + "\033[0m" + (hist->line + pos + strlen(search_buffer.value));
				match_show = strdup(shown.c_str());

				// Expand buffer if necessary
				while (hist->length >= buffer.size - 1) {
					buffer.value = static_cast<char *>(realloc(buffer.value, buffer.size * 2));
					buffer.size *= 2;
				}

				memset(buffer.value, 0, buffer.size);
				strcpy(buffer.value, hist->line);
				buffer.length = hist->length;
				buffer.position = 0;

				return (1);
			}

	#pragma endregion

		#pragma region "Find"

			static int search_find(int mode) {
				if (!search_buffer.value) return (0);
				if (*search_buffer.value) {				
					size_t len = history_length();
					if (mode == FORWARD && !history_pos)				{ display_beep();	return (0); }
					if (mode == BACKWARD && history_pos >= len)			{ display_beep();	return (0); }
					if (mode == START)									history_pos = len;
					
					if (mode == BACKWARD) {
						size_t i = history_pos + 1;
						for (; i < len; ++i) {
							HIST_ENTRY *hist = history_entry_position(i);
							if (hist && hist->line) {
								char *match = strstr(hist->line, search_buffer.value);
								if (match) {
									history_pos = i;
									return (process_match(hist, match - hist->line));
								}
							}
						}
					} else {
						size_t i = history_pos - (mode == FORWARD);
						for (; i >= 0; --i) {
							HIST_ENTRY *hist = history_entry_position(i);
							if (hist && hist->line) {
								char *match = strstr(hist->line, search_buffer.value);
								if (match) {
									history_pos = i;
									return (process_match(hist, match - hist->line));
								}
							}
							if (i == 0) break;
						}
					}
				}
				
				display_beep();
				if (mode == START) {
					restore_original();
					no_match = 1;
				}
				return (0);
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Init"

		static void search_init() {
			undo_push(0);

			no_match = 0;
			original_size = buffer.size;
			original_position = buffer.position;
			original_length = buffer.length;
			original_buffer = static_cast<char *>(malloc(buffer.size));
			memcpy(original_buffer, buffer.value, buffer.size);

			hist_searching = 1;
			initialized = 1;
			search_buffer.size = 1024;
			search_buffer.position = 0, search_buffer.length = 0;
			search_buffer.value = static_cast<char *>(calloc(search_buffer.size, sizeof(char)));
		}

	#pragma endregion

#pragma endregion

#pragma region "Redisplay"

	// La búsqueda se pinta como un prompt con el texto buscado, la línea encontrada detrás
	// y el cursor al final del texto buscado
	void history_search_redisplay() {
		const char *label = "(reverse-i-search)`";
		const char *shown = match_show;

		if (no_match) label = "(failed reverse-i-search)`";
		if (!shown) shown = buffer.value;
		if (!shown) shown = "";

		std::string line = std::string(label) + search_buffer.value + "': " + shown;
		display_draw(line.c_str(), NULL, 0, strlen(label) + search_buffer.position);
	}

#pragma endregion

#pragma region "Search"

	int history_search() {
		if (!initialized) { search_init(); return (1); }

		if 		(buffer.c == 3)			{ search_cancel(); return (0); }	//	[CTRL + C]	SIG_INT
		else if	(buffer.c == 7)			return (search_cancel());			//	[CTRL + G]	Cancel search
		else if (buffer.c == 18)		search_find(FORWARD);				//	[CTRL + R]	Search up
		else if (buffer.c == 19)		search_find(BACKWARD);				//	[CTRL + S]	Search down
		else if	(buffer.c == 127)		backspace();						//	[BackSpace]	Delete the previous character
		else if (isprint(buffer.c) || (buffer.c >= 0x80 && buffer.key.len > 1))	print_char();			
		else							return (search_exit());

		return (1);
	}

#pragma endregion
