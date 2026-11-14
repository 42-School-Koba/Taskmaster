#pragma region "Includes"

	#include "Readinput/terminal.hpp"
	#include "Readinput/display.hpp"
	#include "Readinput/history.hpp"
	#include "Readinput/readinput.hpp"
	#include <cstdlib>														// malloc(), free()
	#include <cstring>														// memcpy(), strlen(), strdup()
	#include <cctype>														// isspace(), isalnum()
	#include <unistd.h>														// write(), read()

#pragma endregion

#pragma region "Input"

	#pragma region "Insert"

		#pragma region "EOF"							("CTRL + D")

			static int ctrl_d() {
				if (buffer.c == 4 && !buffer.length) {
					display_finish("");
					free(buffer.value); buffer.value = NULL;

					return (1);
				} return (0);
			}

		#pragma endregion

		#pragma region "SIG_INT"						("CTRL + C")

			static int ctrl_c() {
				if (buffer.c == 3) {
					if (editor.hide_ctrl_chars)	display_finish("");
					else								display_finish("^C");

					buffer.value[0] = '\0'; buffer.position = 0; buffer.length = 0;

					terminal.signal = 2;
					return (1);
				} return (0);
			}

		#pragma endregion

		#pragma region "NewLine"						("Enter")

			static int enter() {
				if (buffer.c == '\r' || buffer.c == '\n') {
					buffer.value[buffer.length] = '\0';
					display_finish("");

					return (1);
				} return (0);
			}

		#pragma endregion

		#pragma region "Char"

			// La tecla ya trae el carácter UTF-8 entero
			static int print_char() {
				size_t c_size = buffer.key.len;

				// Expand buffer if necessary
				if (buffer.position + c_size >= buffer.size - 1) {
					buffer.value = static_cast<char *>(realloc(buffer.value, buffer.size * 2));
					buffer.size *= 2;
				}

				// Insert all bytes of the character into the buffer
				for (size_t i = 0; i < c_size; i++) buffer.value[buffer.position++] = buffer.key.bytes[i];
				buffer.length += c_size;
				buffer.value[buffer.length] = '\0';

				return (0);
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Handle"

		#pragma region "Navigation"

			#pragma region "Cursor"

				// Las secuencias de escape se ignoran: la tecla ya las trae enteras
				static int cursor() {
					return (buffer.c == 27);
				}

			#pragma endregion
	
		#pragma endregion

		#pragma region "Specials"

			static int specials() {
				if		(buffer.c >= 1 && buffer.c <= 26)	{ ;								}	//	Ignore all CTRL + X commands
				else if (buffer.c >= 28 && buffer.c <= 31)	{ ;								}	//	Ignore other CTRL + X commands
				else return (0);

				return (1);
			}

		#pragma endregion

	#pragma endregion

#pragma endregion

#pragma region "Dumb"

	int dumb(void) {
		int result = 0;

		if		(ctrl_d())			result = 1;
		else if	(ctrl_c())			result = 1;
		else if	(enter())			result = 1;
		else if (specials())		result = 0;
		else if (cursor())			result = 0;
		else if (print_char())		result = 0;

		return (result);
	}

#pragma endregion
