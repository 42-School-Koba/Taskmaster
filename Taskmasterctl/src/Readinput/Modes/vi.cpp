#pragma region "Includes"

	#include "Readinput/terminal.hpp"
	#include "Readinput/display.hpp"
	#include "Readinput/history.hpp"
	#include "Readinput/killring.hpp"
	#include "Readinput/readinput.hpp"
	#include "Readinput/termcaps.hpp"

	#include <sys/wait.h>
	#include <cstdlib>														// malloc(), free()
	#include <cstring>														// memcpy(), strlen(), strdup()
	#include <cctype>														// isspace(), isalnum()
	#include <cstdio>															// snprintf()
	#include <algorithm>														// std::max()
	#include <unistd.h>														// write(), read()

#pragma endregion

#pragma region "Variables"

	enum e_vi_mode { INSERT, EDIT };
	enum e_cursor_mode { CURSOR, AFTER_CURSOR, FIRST, LAST };

	static int	number_mode, replacement_mode, replacement_char;
	static char	n[7], last_cmd, last_char[7], *tmp_line;
	static int	rep_n;

	static void	insert_mode(int mode);
	static int	get_n();
	static void home();

#pragma endregion

#pragma region "Input"

	#pragma region "Insert"

		#pragma region "EOF"							("CTRL + D")

			static int ctrl_d() {
				if (buffer.c == 4) {
					display_finish("");
					if (!buffer.length) {
						free(buffer.value); buffer.value = NULL;
					} else {
						buffer.value[buffer.length] = '\0';
					}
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

		#pragma region "NewLine"						("CTRL + J, Enter")

			static int enter() {
				if (buffer.c == '\r' || buffer.c == '\n') {	
					buffer.value[buffer.length] = '\0';
					display_finish("");

					return (1);
				} return (0);
			}

		#pragma endregion

		#pragma region "BackSpace"						("BackSpace, CTRL + U")

			#pragma region "Char"						("BackSpace")

				static void backspace(int push) {
					if (!buffer.length || !buffer.position || buffer.position > buffer.length) { display_beep(); return; }

					if (buffer.position > 0) {
						if (push) undo_push(0);
						
						size_t back_pos = 1;
						while (buffer.position - back_pos > 0 && (buffer.value[buffer.position - back_pos] & 0xC0) == 0x80) back_pos++;
						if (buffer.position < buffer.length) memmove(&buffer.value[buffer.position - back_pos], &buffer.value[buffer.position], buffer.length - buffer.position);
						buffer.position -= back_pos; buffer.length -= back_pos;
						buffer.value[buffer.length] = '\0';
					}
				}

			#pragma endregion

			#pragma region "Start"						("CTRL + U")

				// Corta desde el principio de la línea hasta el cursor
				static void backspace_start() {
					if (!buffer.position || buffer.position > buffer.length) return;

					kill_ring_cut(0, buffer.position, KILL_ALONE);
				}

			#pragma endregion

			#pragma region "Word"						("CTRL + W")

				// Corta hasta el espacio anterior, como unix-word-rubout
				static void unix_word_rubout() {
					if (!buffer.position || buffer.position > buffer.length) { display_beep(); return; }

					size_t start = buffer.position;
					while (start > 0 && (buffer.value[start - 1] == ' ' || buffer.value[start - 1] == '\t'))	start--;
					while (start > 0 && buffer.value[start - 1] != ' ' && buffer.value[start - 1] != '\t')	start--;
					kill_ring_cut(start, buffer.position, KILL_ALONE);
				}

			#pragma endregion

		#pragma endregion

		#pragma region "Delete"							("Del, CTRL + Del, C, S, D")

			#pragma region "Char"						("Del")

				static void delete_char(int push) {
					if (buffer.position < buffer.length) {

						if (push) undo_push(0);

						size_t back_pos = 1;
						while (buffer.position + back_pos < buffer.length && (buffer.value[buffer.position + back_pos] & 0xC0) == 0x80) back_pos++;
				
						memmove(&buffer.value[buffer.position], &buffer.value[buffer.position + back_pos], buffer.length - (buffer.position + back_pos));
						buffer.length -= back_pos;
						buffer.value[buffer.length] = '\0';

						if (vi_mode == EDIT && buffer.position == buffer.length && push) {
							if (buffer.position) {
								do { (buffer.position)--; } while (buffer.position > 0 && (buffer.value[buffer.position] & 0xC0) == 0x80);
							}
						}
					} else if (push) display_beep();
				}

			#pragma endregion

			#pragma region "Word"						("CTRL + Del")

				static void delete_word() {
					if (buffer.position >= buffer.length) return;

					undo_push(0);

					size_t end_pos = buffer.position;
				
					while (end_pos < buffer.length && (isspace(buffer.value[end_pos]) || ispunct(buffer.value[end_pos])))
						end_pos++;
					while (end_pos < buffer.length && !isspace(buffer.value[end_pos]) && !ispunct(buffer.value[end_pos]))
						end_pos += char_size(buffer.value[end_pos]);
				
					size_t delete_len = end_pos - buffer.position;
					kill_ring_copy(buffer.position, end_pos, KILL_ALONE);

					if (delete_len > 0) {
						memmove(&buffer.value[buffer.position], &buffer.value[end_pos], buffer.length - end_pos + 1);
						buffer.length -= delete_len;
					}
					
					if (vi_mode == EDIT && buffer.position == buffer.length) {
						if (buffer.position) {
							do { (buffer.position)--; } while (buffer.position > 0 && (buffer.value[buffer.position] & 0xC0) == 0x80);
						}
					}
				}

			#pragma endregion

			#pragma region "End"						("C, S, D")

				// Borra hasta el final de la línea. C, S y D (push) guardan lo borrado en el anillo
				static void delete_end(int push) {
					if (!buffer.length || buffer.position > buffer.length) return;

					if (push) {
						kill_ring_copy(buffer.position, buffer.length, KILL_ALONE);
						undo_push(0);
					}

					size_t deleted = buffer.length - buffer.position;
					if (buffer.position < buffer.length) {
						memset(&buffer.value[buffer.position], 0, buffer.length - buffer.position);
						buffer.length = buffer.position;
					}

					if (deleted && vi_mode == EDIT && buffer.position && push)
						buffer.position = char_prev(buffer.position, buffer.value);
				}

			#pragma endregion

		#pragma endregion

		#pragma region "Navigation"						("Home, End, Up, Down, Left, CTRL + Left, Right, CTRL + Right")

			#pragma region "Home"						("Home")

				static void home() {
					if (!buffer.length || buffer.position > buffer.length) return;

					buffer.position = 0;
				}

			#pragma endregion

			#pragma region "End"						("End")

				static void end() {
					if (!buffer.length || buffer.position > buffer.length) return;

					size_t length = buffer.length;
					if (vi_mode == EDIT) length = char_prev(buffer.length, buffer.value);

					if (buffer.position < length) buffer.position = length;
				}

			#pragma endregion

			#pragma region "Arrow Up"					("Up")

				static void arrow_up() {
					int number = get_n();
					if (!vi_mode) number = 1;

					int hist_pos = history_position() - (number - 1);
					if (hist_pos < 0) hist_pos = 0;
					if (number > 1) history_set_pos(hist_pos);
					if (!history_length()) { display_beep(); return; }
					char *new_line = history_prev();

					if (!new_line) { display_beep(); return; }
					if (!tmp_line) tmp_line = strndup(buffer.value, buffer.length);

					home(); delete_end(0);
					while (strlen(new_line) >= buffer.size) {
						buffer.value = static_cast<char *>(realloc(buffer.value, buffer.size * 2));
						buffer.size *= 2;
					}
					strcpy(buffer.value, new_line);
					buffer.length = strlen(buffer.value);
					buffer.position = buffer.length;

					if (vi_mode) {
						home();
						buffer.position = 0;
					}
				}

			#pragma endregion

			#pragma region "Arrow Down"					("Down")

				static void arrow_down() {
					int number = get_n();
					if (!vi_mode) number = 1;

					int hist_pos = history_position() + (number - 1);
					if (number > 1) history_set_pos(hist_pos);
					if (!history_length()) { display_beep(); return; }

					char *new_line = history_next();
					int free_line = 0;

					if (!tmp_line && history_position() == history_length() - 1) { display_beep(); return; }
					if (!new_line && history_position() == history_length() - 1) {
						new_line = tmp_line;
						tmp_line = NULL;
						free_line = 1;
					}

					home(); delete_end(0);
					while (strlen(new_line) >= buffer.size) {
						buffer.value = static_cast<char *>(realloc(buffer.value, buffer.size * 2));
						buffer.size *= 2;
					}
					strcpy(buffer.value, new_line);
					buffer.length = strlen(buffer.value);
					buffer.position = buffer.length;

					if (vi_mode) {
						home();
						buffer.position = 0;
					}

					if (free_line && new_line) free(new_line);
				}

			#pragma endregion

			#pragma region "Arrow Left"					("Left, CTRL + Left")

				// CURSOR MOVEMENT (CTRL + Left)
				//
				// Consists of a sequence of alphanumeric characters.
				// Any non-alphanumeric character is considered a delimiter or space.
				// An empty line is also considered to be a word.

				static void arrow_left() {
					int number = get_n();
					if (!vi_mode) number = 1;

					while (number--) {
						if (!buffer.ALT && !buffer.SHIFT && buffer.position > 0) {
							if (buffer.CTRL) {
								while (buffer.position > 0 && (isspace(buffer.value[buffer.position - 1]) || ispunct(buffer.value[buffer.position - 1]))) {
									do { (buffer.position)--; } while (buffer.position > 0 && (buffer.value[buffer.position] & 0xC0) == 0x80);
								}
								while (buffer.position > 0 && !isspace(buffer.value[buffer.position - 1]) && !ispunct(buffer.value[buffer.position - 1])) {
									do { (buffer.position)--; } while (buffer.position > 0 && (buffer.value[buffer.position] & 0xC0) == 0x80);
								}
							} else if (buffer.position) {
								do { (buffer.position)--; } while (buffer.position > 0 && (buffer.value[buffer.position] & 0xC0) == 0x80);
							} else display_beep();
						} else display_beep();
					}
				}

			#pragma endregion

			#pragma region "Arrow Right"				("Right, CTRL + Right")

				// CURSOR MOVEMENT (CTRL + Right)
				//
				// Consists of a sequence of alphanumeric characters.
				// Any non-alphanumeric character is considered a delimiter or space.
				// An empty line is also considered to be a word.

				static void arrow_right() {
					size_t length = buffer.length;
					if (vi_mode == EDIT) length = char_prev(buffer.length, buffer.value);

					int number = get_n();
					if (!vi_mode) number = 1;

					while (number--) {
						if (!buffer.ALT && !buffer.SHIFT && buffer.position < length) {
							if (buffer.CTRL) {
								while (buffer.position < length && (isspace(buffer.value[buffer.position]) || ispunct(buffer.value[buffer.position]))) {
									(buffer.position)++;
								}
								while (buffer.position < length && !isspace(buffer.value[buffer.position]) && !ispunct(buffer.value[buffer.position])) {
									do { (buffer.position)++; } while (buffer.position < length && (buffer.value[buffer.position] & 0xC0) == 0x80);
								}
							} else {
								if (buffer.position < length) {
									do { (buffer.position)++; } while (buffer.position < length && (buffer.value[buffer.position] & 0xC0) == 0x80);
								} else display_beep();
							}
						} else display_beep();
					}
				}

			#pragma endregion

		#pragma endregion

		#pragma region "Char"

			static int print_char() {
				if (vi_mode && !replacement_char && !replacement_mode) return (1);

				// La tecla ya trae el carácter UTF-8 entero
				size_t		c_size = buffer.key.len;
				const char	*new_char = (const char *)buffer.key.bytes;
				if (!c_size) return (1);

				//	Ignore multi-space chars
				if (!editor.multiwidth_chars && char_width(0, new_char) > 1) return (1);

				undo_push(1);

				// Expand buffer if necessary
				if (buffer.position + c_size >= buffer.size - 1) {
					buffer.value = static_cast<char *>(realloc(buffer.value, buffer.size * 2));
					buffer.size *= 2;
				}

				// Replacement Char/Mode
				do {
					size_t prev_pos = buffer.position;
					if ((replacement_char || replacement_mode) && buffer.position < buffer.length) {
						size_t back_pos = 1;
						while (buffer.position + back_pos < buffer.length && (buffer.value[buffer.position + back_pos] & 0xC0) == 0x80) back_pos++;

						memmove(&buffer.value[buffer.position], &buffer.value[buffer.position + back_pos], buffer.length - (buffer.position + back_pos));
						buffer.length -= back_pos;
					}

					if (buffer.position < buffer.length) memmove(&buffer.value[buffer.position + c_size], &buffer.value[buffer.position], buffer.length - buffer.position);

					// Insert all bytes of the character into the buffer
					for (size_t i = 0; i < c_size; i++) buffer.value[buffer.position++] = new_char[i];
					buffer.length += c_size;
					buffer.value[buffer.length] = '\0';

					// Replacement Char/Mode
					if (replacement_char && rep_n == 1) buffer.position = prev_pos;
				} while (replacement_char && --rep_n && buffer.position < buffer.length);

				if (replacement_char && buffer.position == buffer.length) {
					do { (buffer.position)--; } while (buffer.position > 0 && (buffer.value[buffer.position] & 0xC0) == 0x80);
				}

				return (1);
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Edit"

		#pragma region "Insert Mode"					("i, I, a, A, c, s, S")

			// Todo lo que se haga hasta volver al modo comando es un solo paso de deshacer
			static void insert_mode(int mode) {
				undo_group_begin();
				vi_mode = INSERT;
				last_cmd = 0;
				memset(last_char, 0, 7);

				switch (mode) {
					case CURSOR: break;
					case AFTER_CURSOR: {
						arrow_right();
						break;
					}
					case FIRST:	{ home();	break; }
					case LAST:	{ end();	break; }
				}
			}

		#pragma endregion

		#pragma region "Navigation"						("b, w, e, B, W, E, f, F, t, T, |, ^, ;, ,")

			#pragma region "Word"						("b, w, e, B, W, E")

				// Una palabra son letras, dígitos y _ seguidos, o signos seguidos, entre blancos. Una
				// PALABRA (B, W, E) es todo lo que hay entre blancos. Los caracteres no ASCII cuentan
				// como letras. Los bucles no pasan del final del buffer, así que siempre terminan

				#pragma region "Helpers"

					// 0 para los blancos, 1 para las letras y 2 para los signos. Con big, lo que no es blanco es 1
					static int word_class(size_t position, int big) {
						unsigned char c = (unsigned char)buffer.value[position];

						if (c == ' ' || c == '\t' || c == '\n')			return (0);
						if (big || c >= 0x80 || isalnum(c) || c == '_')	return (1);
						return (2);
					}

					static size_t next_char(size_t position) {
						if (position < buffer.length) position++;
						while (position < buffer.length && ((unsigned char)buffer.value[position] & 0xC0) == 0x80) position++;
						return (position);
					}

					// En modo comando el cursor no pasa del último carácter
					static size_t last_position() {
						if (vi_mode == EDIT) return (char_prev(buffer.length, buffer.value));
						return (buffer.length);
					}

				#pragma endregion

				#pragma region "Positions"

					// Inicio de la palabra siguiente desde position, que está dentro del buffer
					static size_t next_word_start(size_t position, int big) {
						int word = word_class(position, big);

						while (word && position < buffer.length && word_class(position, big) == word) position = next_char(position);
						while (position < buffer.length && !word_class(position, big)) position = next_char(position);
						return (position);
					}

					// Inicio de la palabra anterior desde position, que es mayor que 0
					static size_t previous_word_start(size_t position, int big) {
						position = char_prev(position, buffer.value);
						while (position > 0 && !word_class(position, big)) position = char_prev(position, buffer.value);

						int word = word_class(position, big);
						while (position > 0 && word_class(char_prev(position, buffer.value), big) == word)
							position = char_prev(position, buffer.value);
						return (position);
					}

					// Último carácter de la palabra siguiente, o buffer.length si no hay más palabras
					static size_t next_word_end(size_t position, int big) {
						position = next_char(position);
						while (position < buffer.length && !word_class(position, big)) position = next_char(position);
						if (position >= buffer.length) return (buffer.length);

						int word = word_class(position, big);
						while (next_char(position) < buffer.length && word_class(next_char(position), big) == word)
							position = next_char(position);
						return (position);
					}

				#pragma endregion

				#pragma region "Start Back"				("b, B")

					static void word_start_back(int big) {
						int number = get_n();
						if (!vi_mode) number = 1;

						if (buffer.position == 0) { display_beep(); return; }
						while (number-- && buffer.position > 0) buffer.position = previous_word_start(buffer.position, big);
					}

				#pragma endregion

				#pragma region "Start Next"				("w, W")

					static void word_start_next(int big) {
						int number = get_n();
						if (!vi_mode) number = 1;

						size_t last = last_position();
						if (buffer.position >= last) { display_beep(); return; }
						while (number-- && buffer.position < last) {
							size_t position = next_word_start(buffer.position, big);
							if (position > last) position = last;
							buffer.position = position;
						}
					}

				#pragma endregion

				#pragma region "End Next"				("e, E")

					static void word_end_next(int big) {
						int number = get_n();
						if (!vi_mode) number = 1;

						size_t last = last_position();
						if (buffer.position >= last) { display_beep(); return; }
						while (number-- && buffer.position < last) {
							size_t position = next_word_end(buffer.position, big);
							if (position >= buffer.length) { buffer.position = last; return; }
							if (position > last) position = last;
							buffer.position = position;
						}
					}

				#pragma endregion

			#pragma endregion

			#pragma region "Go To"						("f, F, t, T, |, ^")

				#pragma region "Char"					("f, F, t, T")

					static void goto_char(char cmd) {
						char c[7];
						memset(c, 0, 7);

						if (!cmd) {
							t_key			key;
							t_key_status	status = key_read(&key, 0);

							// La señal se deja marcada para que la atienda el bucle del editor
							if (status == KEY_RESIZE)		terminal.pending_resize = 1;
							if (status == KEY_CHILD)		terminal.pending_child = 1;
							if (status == KEY_INTERRUPT)	terminal.pending_interrupt = 1;
							free(key.paste);
							if (status != KEY_OK || !key.len || key.len > 6) return;
							// Ctrl+C no es el carácter que se busca: corta la línea, como en bash
							if (key.len == 1 && key.bytes[0] == 3) { terminal.pending_interrupt = 1; return; }
							memcpy(c, key.bytes, key.len);
							memcpy(last_char, c, 7);
							last_cmd = cmd = buffer.c;
						} else memcpy(c, last_char, 7);

						int number = get_n();
						size_t last_match = buffer.position;

						if (cmd == 'F' || cmd == 'T') {
							for (size_t i = buffer.position - 1; i != (size_t)-1; --i) {
								if (!strncmp(&buffer.value[i], c, strlen(c))) {
									while (buffer.position > i) arrow_left();
									if (cmd == 'T') arrow_right();
									last_match = buffer.position;
									if (!--number) return;
								}
							}
						} else {
							for (size_t i = buffer.position + 1; i < buffer.length; ++i) {
								if (!strncmp(&buffer.value[i], c, strlen(c))) {
									while (buffer.position < i) arrow_right();
									if (cmd == 't') arrow_left();
									last_match = buffer.position;
									if (--number == 0) return;
								}
							}
						}

						if (buffer.position == last_match) display_beep();
						while (buffer.position > last_match) arrow_left();
						while (buffer.position < last_match) arrow_right();
					}

				#pragma endregion

				#pragma region "Position"				("|")

					static void goto_position() {
						int number = get_n();
						
						home();
						while (--number) arrow_right();
					}

				#pragma endregion

				#pragma region "No IsSpace"				("^")

					static void goto_no_isspace() {
						home();
						while (buffer.position < char_prev(buffer.length, buffer.value) && isspace(buffer.value[buffer.position]))
							arrow_right();
					}

				#pragma endregion

	#pragma endregion

			#pragma region "Repeat CMD"					(";, ,")

				static void repeat_cmd(int reverse) {
					if (!last_cmd || !last_char[0]) return;
					
					if (reverse) {
						if (last_cmd == 'f')	goto_char('F');
						if (last_cmd == 'F')	goto_char('f');
						if (last_cmd == 't')	goto_char('T');
						if (last_cmd == 'T')	goto_char('t');					
					} else						goto_char(last_cmd);
				}

			#pragma endregion

		#pragma endregion

		#pragma region "Swap"							("CTRL + T")

			#pragma region "Char"						("CTRL + T")

				// En modo comando el cursor no puede quedar detrás del último carácter
				static void swap_char() {
					if (!buffer_swap_chars()) { display_beep(); return; }
					if (vi_mode == EDIT && buffer.position > char_prev(buffer.length, buffer.value)) buffer.position = char_prev(buffer.length, buffer.value);
				}

			#pragma endregion

		#pragma endregion

		#pragma region "Delete"							("X, s, x, c, d")

			#pragma region "[N] BackSpace"				("X")

				static void n_backspace() {
					int		number = get_n();
					size_t	start = buffer.position;

					for (int i = 0; i < number && start > 0; ++i) start = char_prev(start, buffer.value);
					kill_ring_copy(start, buffer.position, KILL_ALONE);
					undo_push(0);

					while (number--) backspace(0);
				}

			#pragma endregion

			#pragma region "[N] Delete Char"			("s, x")

				static void n_delete_char() {
					if (buffer.position == buffer.length) { display_beep(); return; }
					int		number = get_n();
					size_t	end = buffer.position;

					for (int i = 0; i < number && end < buffer.length; ++i) end = next_char(end);
					kill_ring_copy(buffer.position, end, KILL_ALONE);
					undo_push(0);

					while (number--) delete_char(0);

					if (vi_mode == EDIT && buffer.position == buffer.length) {
						if (buffer.position) {
							do { (buffer.position)--; } while (buffer.position > 0 && (buffer.value[buffer.position] & 0xC0) == 0x80);
						}
					}
				}

			#pragma endregion

		#pragma endregion

		#pragma region "Operators"						("c, d, y")

			// c, d e y con un movimiento: 0 ^ $ | h l espacio w W e E b B f F t T ; , o el propio
			// operador para la línea entera (cc, dd, yy). El contador puede ir delante del
			// operador, delante del movimiento o en los dos sitios, y se multiplican, como en vi.
			// Lo borrado o copiado va al anillo de cortes, que pegan p y P

			#pragma region "Key"

				// Tecla del movimiento. Ctrl+C no es un movimiento: corta la línea, como en bash
				static int read_motion_key(char key[7]) {
					t_key			read;
					t_key_status	status = key_read(&read, 0);

					if (status == KEY_RESIZE)		terminal.pending_resize = 1;
					if (status == KEY_CHILD)		terminal.pending_child = 1;
					if (status == KEY_INTERRUPT)	terminal.pending_interrupt = 1;
					free(read.paste);
					if (status != KEY_OK || !read.len || read.len > 6) return (0);
					if (read.len == 1 && read.bytes[0] == 3) { terminal.pending_interrupt = 1; return (0); }
					memset(key, 0, 7);
					memcpy(key, read.bytes, read.len);
					return (1);
				}

			#pragma endregion

			#pragma region "Find Char"

				// Posición de la vez count que aparece c desde from, hacia delante con f y t y hacia
				// atrás con F y T. -1 si no aparece tantas veces
				static long find_char(char command, const char *c, size_t from, int count) {
					size_t length = strlen(c);

					if (!length) return (-1);
					if (command == 'F' || command == 'T') {
						for (size_t i = from; i-- > 0;)
							if (!strncmp(&buffer.value[i], c, length) && !--count) return ((long)i);
						return (-1);
					}
					for (size_t i = next_char(from); i < buffer.length; i = next_char(i))
						if (!strncmp(&buffer.value[i], c, length) && !--count) return ((long)i);
					return (-1);
				}

				// Rango de f, t, F y T: f incluye el carácter encontrado y t se queda antes de él
				static int find_range(char command, const char *c, int count, size_t *start, size_t *end) {
					long found = find_char(command, c, buffer.position, count);

					if (found < 0) return (0);
					if (command == 'f')	*end = found + strlen(c);
					if (command == 't')	*end = found;
					if (command == 'F')	*start = found;
					if (command == 'T')	*start = found + strlen(c);
					return (1);
				}

			#pragma endregion

			#pragma region "Words"

				// cw sobre una palabra cambia hasta su final, sin el blanco de detrás, como ce
				static size_t change_word_end(int count, int big) {
					size_t position = buffer.position;

					if (next_char(position) < buffer.length && word_class(next_char(position), big) == word_class(position, big))
						position = next_word_end(position, big);
					while (--count > 0 && position < buffer.length) position = next_word_end(position, big);
					if (position >= buffer.length) return (buffer.length);
					return (next_char(position));
				}

				static int word_range(char op, char motion, int count, size_t *start, size_t *end) {
					const int	big = (motion == 'W' || motion == 'E' || motion == 'B');
					size_t		position = buffer.position;

					if (motion == 'b' || motion == 'B') {
						if (!position) return (0);
						while (count-- && position > 0) position = previous_word_start(position, big);
						*start = position;
						return (1);
					}
					if (position >= buffer.length) return (0);
					if ((motion == 'w' || motion == 'W') && op == 'c' && word_class(position, big)) {
						*end = change_word_end(count, big);
						return (1);
					}
					if (motion == 'w' || motion == 'W') {
						while (count-- && position < buffer.length) position = next_word_start(position, big);
						*end = position;
						return (1);
					}
					// Sin más finales de palabra, e llega al final de la línea, como en readline
					while (count--) {
						size_t word_end = next_word_end(position, big);
						if (word_end >= buffer.length) { position = char_prev(buffer.length, buffer.value); break; }
						position = word_end;
					}
					*end = next_char(position);
					return (1);
				}

			#pragma endregion

			#pragma region "Range"

				// Rango [start, end) del movimiento, desde el cursor. 0 si el movimiento no vale
				static int motion_range(char op, const char *key, int count, size_t *start, size_t *end, int *whole_line) {
					const char	motion = key[0];
					size_t		position = buffer.position;

					*start = *end = position;
					if (key[1]) return (0);
					if (motion == op) {
						*start = 0;
						*end = buffer.length;
						*whole_line = 1;
						return (1);
					}
					if (strchr("wWeEbB", motion)) return (word_range(op, motion, count, start, end));
					if (motion == '0')	{ *start = 0; return (position > 0); }
					if (motion == '$')	{ *end = buffer.length; return (position < buffer.length); }
					if (motion == 'h') {
						while (count-- && position > 0) position = char_prev(position, buffer.value);
						*start = position;
						return (*start < *end);
					}
					if (motion == 'l' || motion == ' ') {
						while (count-- && position < buffer.length) position = next_char(position);
						*end = position;
						return (*start < *end);
					}
					if (motion == '^' || motion == '|') {
						size_t target = 0;
						if (motion == '^') {
							while (target < buffer.length && isspace((unsigned char)buffer.value[target])) target = next_char(target);
						} else {
							while (--count > 0 && next_char(target) < buffer.length) target = next_char(target);
						}
						if (target < position)	*start = target;
						else					*end = target;
						return (*start < *end);
					}
					if (strchr("fFtT", motion)) {
						char c[7];
						if (!read_motion_key(c)) return (0);
						memcpy(last_char, c, 7);
						last_cmd = motion;
						return (find_range(motion, c, count, start, end));
					}
					if ((motion == ';' || motion == ',') && last_cmd && last_char[0]) {
						char command = last_cmd;
						if (motion == ',' && command == 'f') command = 'F';
						else if (motion == ',' && command == 'F') command = 'f';
						else if (motion == ',' && command == 't') command = 'T';
						else if (motion == ',' && command == 'T') command = 't';
						return (find_range(command, last_char, count, start, end));
					}
					return (0);
				}

			#pragma endregion

			#pragma region "Apply"

				static void apply_operator(char op, size_t start, size_t end, int whole_line) {
					kill_ring_copy(start, end, KILL_ALONE);

					if (op == 'y') {
						if (!whole_line) buffer.position = start;
						return;
					}
					// c abre el grupo de deshacer antes de borrar: el cambio entero es un solo paso
					if (op == 'c') insert_mode(CURSOR);
					undo_push(0);
					memmove(&buffer.value[start], &buffer.value[end], buffer.length - end + 1);
					buffer.length -= end - start;
					buffer.position = start;
					if (op == 'd' && vi_mode == EDIT && buffer.length && buffer.position >= buffer.length)
						buffer.position = char_prev(buffer.length, buffer.value);
				}

			#pragma endregion

			#pragma region "Operator"

				static void operator_command(char op) {
					int		count = get_n();
					int		motion_count = 0;
					int		whole_line = 0;
					char	key[7];
					size_t	start, end;

					if (!read_motion_key(key)) return;
					// El 0 solo es parte del contador si va detrás de otra cifra; solo, es un movimiento
					while (isdigit((unsigned char)key[0]) && !key[1] && (key[0] != '0' || motion_count)) {
						if (motion_count < 10000) motion_count = motion_count * 10 + (key[0] - '0');
						if (!read_motion_key(key)) return;
					}
					if (motion_count) count *= motion_count;

					if (!motion_range(op, key, count, &start, &end, &whole_line)) {
						// cl o c$ al final de la línea no borran nada, pero entran en inserción
						if (op == 'c' && key[0] != 27 && !key[1] && strchr("l $", key[0])) insert_mode(CURSOR);
						else display_beep();
						return;
					}
					apply_operator(op, start, end, whole_line);
				}

			#pragma endregion

		#pragma endregion

		#pragma region "Copy"							("Y")

			static void copy_to_end() {
				kill_ring_copy(buffer.position, buffer.length, KILL_ALONE);
			}

		#pragma endregion

		#pragma region "Paste"							("p, P")

			// p pega detrás del cursor y P en el cursor. Con contador se pega el texto repetido de
			// una vez, y el cursor queda en el último carácter pegado, como en vi
			static void paste(int before) {
				const char *clipboard = kill_ring_top();
				if (!clipboard || !*clipboard) { display_beep(); return; }

				int		number = get_n();
				size_t	length = strlen(clipboard);
				size_t	total = length * number;
				size_t	position = buffer.position;

				if (!before && buffer.length) position = next_char(position);
				undo_push(0);
				while (buffer.length + total + 1 >= buffer.size) {
					buffer.value = static_cast<char *>(realloc(buffer.value, buffer.size * 2));
					buffer.size *= 2;
				}
				memmove(&buffer.value[position + total], &buffer.value[position], buffer.length - position + 1);
				for (int i = 0; i < number; ++i) memcpy(&buffer.value[position + i * length], clipboard, length);
				buffer.length += total;
				buffer.position = char_prev(position + total, buffer.value);
			}

		#pragma endregion

		#pragma region "Yank"							("CTRL + Y")

			// Ctrl+Y en el modo inserción, como en emacs: pega delante del cursor
			static void yank_insert() {
				if (!kill_ring_yank()) display_beep();
			}

		#pragma endregion

		#pragma region "Undo"							("u, U")

			static void n_undo(int all) {
				if (all) undo_all();
				else {
					int number = get_n();
					while (number--) undo_pop();
				}
			}

		#pragma endregion

		#pragma region "Comment"						("#")

			static int comment() {
				if (buffer.length + 1 >= buffer.size) {
					buffer.value = static_cast<char *>(realloc(buffer.value, buffer.size * 2));
					buffer.size *= 2;
				}

				home();
				memmove(&buffer.value[1], &buffer.value[0], buffer.length);
				buffer.value[0] = '#';
				buffer.length++;

				buffer.value[buffer.length] = '\0';
				buffer.position = buffer.length;
				display_finish("");

				return (2);
			}

		#pragma endregion

		#pragma region "Edit Input"						("v")

			// En 42sh abre la línea en un editor con fc. En taskmasterctl no hay editor: solo avisa
			static int edit_input() {
				display_beep();

				return (0);
			}

		#pragma endregion

		#pragma region "Number"							("0-9")

			#pragma region "Number Mode Off"

				static int num_mode_off() {
					number_mode = 0;
					display_set_prompt(term_prompt);

					if (buffer.c == 27) return (0);
					if (!strchr("csdxXrRypPbBwWeEfFtT;,|kjhlu ", buffer.c)) {
						if (buffer.c != 3 && buffer.c != 4 && buffer.c != '\r' && buffer.c != '\n') display_beep();
						return (1);
					}
					return (0);
				}

			#pragma endregion

			#pragma region "Get N"

				static int get_n() {
					int number = std::max<int>(1, atoi(n));
					number_mode = 0;
					memset(n, 0, 7);

					return (number);
				}

			#pragma endregion

			#pragma region "Set N"

				static void set_n() {
					if (!number_mode && buffer.c == 48) { home(); return; }					// Move to the start of the line
					if (!number_mode) memset(n, 0, 7);

					int pos = static_cast<int>(strlen(n));
					if (pos > 6) {
						num_mode_off();
						memset(n, 0, 7);
						return;
					}
					n[pos] = buffer.c;
					number_mode = 1;

					// Como readline, el número se muestra en lugar del prompt
					char argument[32];
					snprintf(argument, sizeof(argument), "(arg: %s) ", n);
					display_set_prompt(argument);
				}

			#pragma endregion

		#pragma endregion

	#pragma endregion

	#pragma region "Handle"

		#pragma region "Navigation"

			#pragma region "Modifiers"

				static char modifiers(char *seq) {
					int		modifier = 0;
					char	key = seq[1];
					size_t	i = 0;

					buffer.CTRL = 0; buffer.ALT = 0; buffer.SHIFT = 0;
					if (seq[1] == '3') return (seq[1]);
					if (seq[0] == '[') { while (seq[i] && seq[i] != ';') i++;
						if (seq[i] == ';') { i++;
							while (seq[i] >= '0' && seq[i] <= '9')
								modifier = modifier * 10 + (seq[i++] - '0');
							if (seq[i]) key = seq[i];
						}
					}
					if (modifier && key) {
						if (modifier == 2)		buffer.SHIFT = 1;
						if (modifier == 3)		buffer.ALT   = 1;
						if (modifier == 5)		buffer.CTRL  = 1;
						if (modifier == 6) {	buffer.SHIFT = 1; buffer.CTRL = 1; }
						if (modifier == 7) {	buffer.ALT   = 1; buffer.CTRL = 1; }
						if (modifier == 8) {	buffer.SHIFT = 1; buffer.ALT  = 1; buffer.CTRL = 1; }
					}
					return (key);
				}

			#pragma endregion

			#pragma region "Cursor"

				// ESC con su secuencia, como ESC[D, o ESC solo, que vuelve al modo comando
				static int cursor() {
					if (buffer.c == 27) {
						char	seq[sizeof(buffer.key.bytes)];
						size_t	result = buffer.key.len - 1;

						memcpy(seq, buffer.key.bytes + 1, result);
						seq[result] = '\0';

						if (result > 0) {
							if (seq[0] == '[') { seq[1] = modifiers(seq);
								if (seq[1] == 'A') 						arrow_up();				//	Up				History next
								if (seq[1] == 'B') 						arrow_down();			//	Down			History prev
								if (seq[1] == 'D') 						arrow_left();			//	Left			Cursor left
								if (seq[1] == 'C') 						arrow_right();			//	Right			Cursor right
								if (seq[1] == 'H') 						home();					//	Home			Cursor to the start
								if (seq[1] == 'F')						end();					//	End				Cursor to the end
								if (seq[1] == '3' && seq[2] == '~')		delete_char(1);			//	Del				Delete
								if (!strncmp(seq + 1, "3;5~", 4))	delete_word();				//	CTRL + Del		Delete current word
							}
						} else if (!vi_mode) {
							vi_mode = EDIT;														//	Esc				Edit mode
							undo_group_end();
							if (buffer.position) {
								do { (buffer.position)--; } while (buffer.position > 0 && (buffer.value[buffer.position] & 0xC0) == 0x80);
							}
						} return (1);
					} return (0);
				}

			#pragma endregion

		#pragma endregion

		#pragma region "Specials"

			static int specials() {
				if (buffer.c == 127 && !vi_mode)			{ backspace(1);					}	//	[BackSpace]	Delete the previous character									(Only in insertion mode)
				else if (buffer.c == 8 && !vi_mode)			{ backspace(1);					}	//	[CTRL + H]	Delete the previous character									(Only in insertion mode)
				else if (buffer.c == 9)						{ autocomplete();				}	//	[Tab]		Auto-Complete
				else if (buffer.c == 10)					{ enter();						}	//	[CTRL + J]	Enter
				else if (buffer.c == 12)					{ display_clear_screen();		}	//	[CTRL + L]	Clear screen
				else if (buffer.c == 18)					{ history_search();				}	//	[CTRL + R]	History incremental search
				else if (buffer.c == 20)					{ swap_char();					}	//	[CTRL + T]	Swap the current character with the previous one
				else if (buffer.c == 21)					{ backspace_start();			}	//	[CTRL + U]	Cut from the start of the line to the cursor
				else if (buffer.c == 22 && !vi_mode)		{ readinput_quote_next();		}	//	[CTRL + V]	Insert the next key as is									(Only in insertion mode)
				else if (buffer.c == 23)					{ unix_word_rubout();			}	//	[CTRL + W]	Cut to the previous space
				else if (buffer.c == 25 && !vi_mode)		{ yank_insert();				}	//	[CTRL + Y]	Paste the last cut											(Only in insertion mode)
				else if (buffer.c == 31)					{ n_undo(0);					}	//	[CTRL + _]	Undo the last change
				else if (buffer.c >= 1 && buffer.c <= 26)	{ ;								}	//	Ignore other CTRL + X commands
				else if (buffer.c >= 28 && buffer.c <= 31)	{ ;								}	//	Ignore other CTRL + X commands
				else if (vi_mode) {
					if (isdigit(buffer.c))	{ set_n();										}	//	Set the repetition number for commands

					else if (buffer.c == 'i')	{ insert_mode(CURSOR);						}	//	Enter insert mode at the cursor position
					else if (buffer.c == 'I')	{ insert_mode(FIRST);						}	//	Enter insert mode at the beginning of the line
					else if (buffer.c == 'a')	{ insert_mode(AFTER_CURSOR);				}	//	Enter insert mode after the cursor position
					else if (buffer.c == 'A')	{ insert_mode(LAST);						}	//	Enter insert mode at the end of the line
					else if (buffer.c == 'c')	{ operator_command('c');					}	//	[n] Delete up to the specified position and enter insert mode				(0, ^, $ , |, , ;,, fFtTbBeEwW, c)
					else if (buffer.c == 'C')	{ insert_mode(CURSOR); delete_end(1);		}	//	Delete from cursor to the end of the line and enter insert mode
					else if (buffer.c == 's')	{ insert_mode(CURSOR); n_delete_char();		}	//	[n] Delete the current character and enter insert mode
					else if (buffer.c == 'S')	{ insert_mode(FIRST);  delete_end(1);		}	//	Delete the entire line and enter insert mode
					else if (buffer.c == 'd')	{ operator_command('d');					}	//	[n] Delete up to the specified position										(0, ^, $, |, , ;,, fFtTbBeEwW, d)
					else if (buffer.c == 'D')	{ delete_end(1);							}	//	Delete from cursor to the end of the line
					else if (buffer.c == 'x')	{ n_delete_char();							}	//	[n] Delete the current character
					else if (buffer.c == 'X')	{ n_backspace();							}	//	[n] Delete the previous character

					else if (buffer.c == 'r')	{ replacement_char = 1; rep_n = get_n();	}	//	[n] Replace the current character with the specified one
					else if (buffer.c == 'R')	{ replacement_mode = 1;					}	//	Enter replace mode: allows replacing characters one by one
					else if (buffer.c == 'y')	{ operator_command('y');					}	//	[n] Copy up to the specified position										(0, ^, $, |, , ;,, fFtTbBeEwW, y)
					else if (buffer.c == 'Y')	{ copy_to_end();							}	//	Copy from the current position to the end of the line
					else if (buffer.c == 'p')	{ paste(0);								}	//	[n] Paste copied text after the cursor
					else if (buffer.c == 'P')	{ paste(1);								}	//	[n] Paste copied text before the cursor

					else if (buffer.c == 'b')	{ word_start_back(0);						}	//	[n] Move the cursor to the beginning of the previous word
					else if (buffer.c == 'B')	{ word_start_back(1);						}	//	[n] Move the cursor to the beginning of the previous big word
					else if (buffer.c == 'w')	{ word_start_next(0);						}	//	[n] Move the cursor to the beginning of the next word
					else if (buffer.c == 'W')	{ word_start_next(1);						}	//	[n] Move the cursor to the beginning of the next big word
					else if (buffer.c == 'e')	{ word_end_next(0);							}	//	[n] Move the cursor to the end of the current word
					else if (buffer.c == 'E')	{ word_end_next(1);							}	//	[n] Move the cursor to the end of the current big word

					else if (buffer.c == '^')	{ goto_no_isspace();						}	//	Move the cursor to the first non-whitespace character in the line
					else if (buffer.c == 'f')	{ goto_char(0);								}	//	[n] Move the cursor forward to the character specified
					else if (buffer.c == 'F')	{ goto_char(0);								}	//	[n] Move the cursor backward to the character specified
					else if (buffer.c == 't')	{ goto_char(0);								}	//	[n] Move the cursor forward one character before the character specified
					else if (buffer.c == 'T')	{ goto_char(0);								}	//	[n] Move the cursor backward one character after the character specified
					else if (buffer.c == ';')	{ repeat_cmd(0);						}	//	[n] Repeat the last character search command								(f, F, t, T)
					else if (buffer.c == ',')	{ repeat_cmd(1);							}	//	[n] Repeat the last character search command in reverse						(f, F, t, T)
					else if (buffer.c == '|')	{ goto_position();							}	//	[n] Move the cursor to a specific character position						(default is 1)

					else if (buffer.c == '-')	{ arrow_up();								}	//	[n] Move the cursor up
					else if (buffer.c == '+')	{ arrow_down();								}	//	[n] Move the cursor down
					else if (buffer.c == 'k')	{ arrow_up();								}	//	[n] Move the cursor up
					else if (buffer.c == 'j')	{ arrow_down();								}	//	[n] Move the cursor down
					else if (buffer.c == 'h')	{ arrow_left();								}	//	[n] Move the cursor left
					else if (buffer.c == 'l')	{ arrow_right();							}	//	[n] Move the cursor right
					else if (buffer.c == ' ')	{ arrow_right();							}	//	[n] Move the cursor right
					else if (buffer.c == '$')	{ end();									}	//	Move the cursor to the end of the line
					else if (buffer.c == 'u')	{ n_undo(0);								}	//	[n] Undo the last change
					else if (buffer.c == 'U')	{ n_undo(1);								}	//	Undo all changes
					else if (buffer.c == 'v')	{ return (edit_input());					}	//	Edit the input using the default editor and terminate the input
					else if	(buffer.c == '#')	{ return (comment());						}	//	Comment and terminate the input

					else return (0);
				} else return (0);

				return (1);
			}

		#pragma endregion

	#pragma endregion

#pragma endregion

#pragma region "Free"

	// Lo que el modo conserva entre líneas. Se libera al salir
	void vi_free(void) {
		free(tmp_line);
		tmp_line = NULL;
	}

#pragma endregion

#pragma region "Vi"

	int vi(void) {
		int result = 0;

		if (vi_mode && !isdigit(buffer.c) && !number_mode)	memset(n, 0, 7);
		if (vi_mode && !isdigit(buffer.c) && number_mode) {
			if (num_mode_off()) {
				if		(ctrl_d())				result = 1;
				else if	(ctrl_c())				result = 1;
				else if	(enter())				result = 1;

					return (result);
			}
		}

		if ((replacement_char || replacement_mode)) {
			if		(ctrl_d())				result = 1;
			else if	(ctrl_c())				result = 1;
			else if	(enter())				result = 1;
			else if (isprint(buffer.c)) {
				print_char();
				if (replacement_mode) return (0);
			}
			if (replacement_char) replacement_char = 0;
			if (replacement_mode) { replacement_mode = 0;
				if (buffer.position && !result) {
					do { (buffer.position)--; } while (buffer.position > 0 && (buffer.value[buffer.position] & 0xC0) == 0x80);
					if (buffer.c != 27) display_beep();
				}
			}

			return (result);
		} replacement_mode = 0;

		if		(ctrl_d())				result = 1;
		else if	(ctrl_c())				result = 1;
		else if	(enter())				result = 1;
		else if ((result = specials()))	result = (result == 2);
		else if (cursor())				result = 0;
		else if (print_char())			result = 0;

		if (result) insert_mode(CURSOR);
		if (result && tmp_line) { free(tmp_line); tmp_line = NULL; }
		return (result);
	}

#pragma endregion
