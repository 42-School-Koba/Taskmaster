#pragma region "Includes"

	#include "Readinput/terminal.hpp"
	#include "Readinput/display.hpp"
	#include "Readinput/history.hpp"
	#include "Readinput/killring.hpp"
	#include "Readinput/readinput.hpp"
	#include "Readinput/termcaps.hpp"
	#include <cstdlib>														// malloc(), free()
	#include <cstring>														// memcpy(), strlen(), strdup()
	#include <cctype>														// isspace(), isalnum()
	#include <unistd.h>														// write(), read()

#pragma endregion

#pragma region "Variables"

	typedef struct s_word {
		size_t	start, end, len;
		char	value[1024];
	}	t_word;

	static char	*tmp_line;
	static int	ctrl_x;				// Ctrl+X espera la segunda tecla

	static void home();

#pragma endregion

#pragma region "Input"

	#pragma region "Insert"

		#pragma region "EOF"							("CTRL + D")

			static int ctrl_d() {
				if (buffer.c == 4 && !buffer.length) {
					if (tmp_line) { free(tmp_line); tmp_line = NULL; }

					display_finish("");
					free(buffer.value); buffer.value = NULL;
					return (1);
				}
				
				return (0);
			}

		#pragma endregion

		#pragma region "SIG_INT"						("CTRL + C")

			static int ctrl_c() {
				if (buffer.c == 3) {
					if (tmp_line) { free(tmp_line); tmp_line = NULL; }

					if (editor.hide_ctrl_chars)	display_finish("");
					else								display_finish("^C");

					buffer.value[0] = '\0'; buffer.position = 0; buffer.length = 0;

					terminal.signal = 2;
					return (1);
				}
				
				return (0);
			}

		#pragma endregion

		#pragma region "NewLine"						("CTRL + J, Enter")

			static int enter() {
				if (buffer.c == '\r' || buffer.c == '\n') {
					if (tmp_line) { free(tmp_line); tmp_line = NULL; }

					buffer.value[buffer.length] = '\0';
					display_finish("");

					return (1);
				}
				
				return (0);
			}

		#pragma endregion

		#pragma region "BackSpace"						("BackSpace, CTRL + U")

			#pragma region "Char"						("BackSpace")

				static void backspace() {
					if (!buffer.length || !buffer.position || buffer.position > buffer.length) { display_beep(); return; }

					if (buffer.position > 0) {

						undo_push(0);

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
					if (!buffer.position || buffer.position > buffer.length) { display_beep(); return; }

					kill_ring_cut(0, buffer.position, KILL_BACKWARD);
				}

			#pragma endregion

		#pragma endregion

		#pragma region "Delete"							("Del, CTRL + Del, C, S, D")

			#pragma region "Char"						("Del")

				static void delete_char() {
					if (buffer.position < buffer.length) {
						undo_push(0);

						size_t back_pos = 1;
						while (buffer.position + back_pos < buffer.length && (buffer.value[buffer.position + back_pos] & 0xC0) == 0x80) back_pos++;

						memmove(&buffer.value[buffer.position], &buffer.value[buffer.position + back_pos], buffer.length - (buffer.position + back_pos));
						buffer.length -= back_pos;
						buffer.value[buffer.length] = '\0';
					} else display_beep();
				}

			#pragma endregion

			#pragma region "Word"						("CTRL + Del")

				// Corta hasta el final de la palabra, con los signos de puntuación como separadores
				static void delete_word() {
					if (buffer.position >= buffer.length) return;

					size_t end_pos = buffer.position;

					while (end_pos < buffer.length && (isspace(buffer.value[end_pos]) || ispunct(buffer.value[end_pos])))
						end_pos++;
					while (end_pos < buffer.length && !isspace(buffer.value[end_pos]) && !ispunct(buffer.value[end_pos]))
						end_pos += char_size(buffer.value[end_pos]);

					kill_ring_cut(buffer.position, end_pos, KILL_FORWARD);
				}

			#pragma endregion

			#pragma region "Kill Line"					("CTRL + K")

				// Corta desde el cursor hasta el final de la línea
				static void kill_line() {
					if (buffer.position > buffer.length) return;

					kill_ring_cut(buffer.position, buffer.length, KILL_FORWARD);
				}

			#pragma endregion

			#pragma region "End"						("C, S, D")

				static void delete_end(int push) {
					if (!buffer.length || buffer.position > buffer.length) return;

					if (push) undo_push(0);

					if (buffer.position < buffer.length) {
						memset(&buffer.value[buffer.position], 0, buffer.length - buffer.position);
						buffer.length = buffer.position;
					}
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

					buffer.position = buffer.length;
				}

			#pragma endregion

			#pragma region "Arrow Up"					("Up")

				static void arrow_up() {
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
				}

			#pragma endregion

			#pragma region "Arrow Down"					("Down")

				static void arrow_down() {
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

					if (free_line && new_line) free(new_line);
				}

			#pragma endregion

			#pragma region "Arrow Left"					("Left, CTRL + Left")

				// CURSOR MOVEMENT (CTRL + Left)
				//
				// Consists of a sequence of alphanumeric characters.
				// Any non-alphanumeric character is considered a delimiter or space.
				// An empty line is also considered to be a word.

				static void arrow_left(int simple) {
					if (!buffer.ALT && !buffer.SHIFT && buffer.position > 0) {
						if (buffer.CTRL && !simple) {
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

			#pragma endregion

			#pragma region "Arrow Right"				("Right, CTRL + Right")

				// CURSOR MOVEMENT (CTRL + Right)
				//
				// Consists of a sequence of alphanumeric characters.
				// Any non-alphanumeric character is considered a delimiter or space.
				// An empty line is also considered to be a word.

				static void arrow_right(int simple) {
					if (!buffer.ALT && !buffer.SHIFT && buffer.position < buffer.length) {
						if (buffer.CTRL && !simple) {
							while (buffer.position < buffer.length && (isspace(buffer.value[buffer.position]) || ispunct(buffer.value[buffer.position]))) {
								(buffer.position)++;
							}
							while (buffer.position < buffer.length && !isspace(buffer.value[buffer.position]) && !ispunct(buffer.value[buffer.position])) {
								do { (buffer.position)++; } while (buffer.position < buffer.length && (buffer.value[buffer.position] & 0xC0) == 0x80);
							}
						} else {
							if (buffer.position < buffer.length) {
								do { (buffer.position)++; } while (buffer.position < buffer.length && (buffer.value[buffer.position] & 0xC0) == 0x80);
							} else display_beep();
						}
					} else display_beep();
				}

			#pragma endregion

		#pragma endregion

		#pragma region "Char"

			// La tecla ya trae el carácter UTF-8 entero
			static int print_char() {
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

				if (buffer.position < buffer.length) memmove(&buffer.value[buffer.position + c_size], &buffer.value[buffer.position], buffer.length - buffer.position);

				// Insert all bytes of the character into the buffer
				for (size_t i = 0; i < c_size; i++) buffer.value[buffer.position++] = new_char[i];
				buffer.length += c_size;
				buffer.value[buffer.length] = '\0';

				return (1);
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Edit"

		#pragma region "Swap"							("CTRL + T, ALT + T")

			#pragma region "Char"						("CTRL + T")

				static void swap_char() {
					if (!buffer_swap_chars()) display_beep();
				}

			#pragma endregion

			#pragma region "Word"						("ALT + T")

				//	(Not working with multi-width chars 漢 🤬)
				static t_word get_word(size_t position, size_t len, int prev_word) {
					t_word	word;

					if (prev_word) {
						if (position == len && position > 0) do { (position)--; } while (position > 0 && (buffer.value[position] & 0xC0) == 0x80);
						while (position > 0 && (isspace(buffer.value[position]) || ispunct(buffer.value[position]))) position--;
						if (position == 0) { word.len = 0; return (word); }
						while (position > 0 && !isspace(buffer.value[position]) && !ispunct(buffer.value[position])) position--;
						word.start = position + (isspace(buffer.value[position]) || ispunct(buffer.value[position]));
					} else {
						while (position < len && (isspace(buffer.value[position]) || ispunct(buffer.value[position]))) position++;
						if (position == len) { do { (position)--; } while (position > 0 && (buffer.value[position] & 0xC0) == 0x80);
							while (position > 0 && (isspace(buffer.value[position]) || ispunct(buffer.value[position]))) position--;
							while (position > 0 && !isspace(buffer.value[position]) && !ispunct(buffer.value[position])) position--;
						} else
							while (position > 0 && !isspace(buffer.value[position]) && !ispunct(buffer.value[position])) position--;

						word.start = position + (isspace(buffer.value[position]) || ispunct(buffer.value[position]));
					}

					size_t	temp_pos = word.start;
					while (temp_pos < len && !isspace(buffer.value[temp_pos]) && !ispunct(buffer.value[temp_pos]))
						do { temp_pos++; } while (temp_pos < len && (buffer.value[temp_pos] & 0xC0) == 0x80);
					word.end = temp_pos;

					word.len = word.end - word.start;

					if (word.len > 0 && word.len < sizeof(word.value))
						for (size_t i = 0, pos = word.start; i < word.len; i++, pos++)
							word.value[i] = buffer.value[pos];

					return (word);
				}

				static void swap_word() {
					t_word prev, next, sep;
					size_t temp_pos = buffer.position;

					if (buffer.position == buffer.length && buffer.position == 0) { display_beep(); return; }

					undo_push(0);

					next = get_word(buffer.position, buffer.length, 0);
					if (next.len > sizeof(next.value)) { display_beep(); return; };
					if (!next.len) next = get_word(buffer.position, buffer.length, 1);
					if (!next.len || next.start == 0) { display_beep(); return; };
					temp_pos = next.start - 1;
					prev = get_word(temp_pos, buffer.length, 1);
					if (!prev.len || prev.len > sizeof(prev.value)) { display_beep(); return; };

					sep.start = prev.end;
					sep.end = next.start;
					if (sep.start < sep.end) {
						sep.len = sep.end - sep.start;
						if (sep.len > 0 && sep.len < sizeof(sep.value))
							for (size_t i = 0, pos = sep.start; i < sep.len; i++, pos++) sep.value[i] = buffer.value[pos];
					}

					memmove(&buffer.value[prev.start], next.value, next.len);
					memmove(&buffer.value[prev.start + next.len], sep.value, sep.len);
					memmove(&buffer.value[prev.start + next.len + sep.len], prev.value, prev.len);

					buffer.position = prev.start + next.len + sep.len + prev.len;
				}

			#pragma endregion

		#pragma endregion

		#pragma region "Words"							("ALT + F, ALT + B, ALT + D, ALT + BackSpace, CTRL + W")

			// Las palabras de readline: letras y cifras. Los bytes de un carácter UTF-8 cuentan
			// como letras, así que «añó» es una sola palabra
			static int is_word(size_t position) {
				unsigned char c = buffer.value[position];

				return (c >= 0x80 || isalnum(c));
			}

			static size_t word_forward(size_t position) {
				while (position < buffer.length && !is_word(position))	position++;
				while (position < buffer.length && is_word(position))	position++;
				return (position);
			}

			static size_t word_backward(size_t position) {
				while (position > 0 && !is_word(position - 1))	position--;
				while (position > 0 && is_word(position - 1))	position--;
				return (position);
			}

			// Alt+F y Alt+B: al final de la palabra siguiente y al principio de la anterior
			static void forward_word()	{ buffer.position = word_forward(buffer.position); }
			static void backward_word()	{ buffer.position = word_backward(buffer.position); }

			// Alt+D: corta hasta el final de la palabra
			static void kill_word() {
				kill_ring_cut(buffer.position, word_forward(buffer.position), KILL_FORWARD);
			}

			// Alt+Backspace: corta hasta el principio de la palabra
			static void backward_kill_word() {
				if (!buffer.position) { display_beep(); return; }

				kill_ring_cut(word_backward(buffer.position), buffer.position, KILL_BACKWARD);
			}

			// Ctrl+W: corta hasta el espacio anterior, como unix-word-rubout
			static void unix_word_rubout() {
				if (!buffer.position) { display_beep(); return; }

				size_t start = buffer.position;
				while (start > 0 && (buffer.value[start - 1] == ' ' || buffer.value[start - 1] == '\t'))	start--;
				while (start > 0 && buffer.value[start - 1] != ' ' && buffer.value[start - 1] != '\t')	start--;
				kill_ring_cut(start, buffer.position, KILL_BACKWARD);
			}

		#pragma endregion

		#pragma region "Yank"							("CTRL + Y, ALT + Y")

			static void yank() {
				if (!kill_ring_yank()) display_beep();
			}

			static void yank_pop() {
				if (!kill_ring_yank_pop()) display_beep();
			}

		#pragma endregion

		#pragma region "Mark"							("CTRL + Space, ALT + W, CTRL + X CTRL + X")

			// Ctrl+Espacio: pone la marca en el cursor
			static void set_mark() {
				buffer.mark = buffer.position;
				buffer.mark_set = 1;
			}

			// Alt+W: copia lo que hay entre la marca y el cursor sin borrarlo. Sin marca, la línea
			// entera. Cada copia es una entrada nueva, aunque siga a un corte
			static void copy_region() {
				size_t start = 0, end = buffer.length;

				if (buffer.mark_set) {
					start = buffer.mark;
					end = buffer.position;
					if (start > buffer.length) start = buffer.length;
					if (start > end) { size_t swap = start; start = end; end = swap; }
				}
				if (start == end) { display_beep(); return; }
				kill_ring_copy(start, end, KILL_ALONE);
			}

			// Ctrl+X Ctrl+X: cambia el cursor y la marca. Sin marca, la marca está al principio
			static void exchange_mark() {
				if (buffer.mark > buffer.length) { display_beep(); return; }

				size_t position = buffer.position;
				buffer.position = buffer.mark;
				buffer.mark = position;
				buffer.mark_set = 1;
			}

			// La tecla que sigue a Ctrl+X: Ctrl+X cambia cursor y marca, Ctrl+U deshace
			static void ctrl_x_command() {
				ctrl_x = 0;
				if		(buffer.c == 24)	exchange_mark();
				else if	(buffer.c == 21)	undo_pop();
				else						display_beep();
			}

		#pragma endregion

		#pragma region "Undo"							("CTRL + _")

			static void undo() {
				undo_pop();
			}

		#pragma endregion

		#pragma region "Clear Screen"					("CTRL + L")

			static void clear_screen() {
				display_clear_screen();
			}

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

				// ESC con su secuencia, como ESC[D, o con otra tecla, como ESC t para Alt+T
				static int cursor() {
					if (buffer.c == 27) {
						char	seq[sizeof(buffer.key.bytes)];
						size_t	result = buffer.key.len - 1;

						memcpy(seq, buffer.key.bytes + 1, result);
						seq[result] = '\0';

						if (result > 0) {
							char meta = tolower((unsigned char)seq[0]);
							if (result == 1 && meta == 't') { swap_word();			return (1); }	//	ALT + T			Swap word				(Not working with multi-width chars 漢 🤬)
							if (result == 1 && meta == 'f') { forward_word();		return (1); }	//	ALT + F			Next word end
							if (result == 1 && meta == 'b') { backward_word();		return (1); }	//	ALT + B			Previous word start
							if (result == 1 && meta == 'd') { kill_word();			return (1); }	//	ALT + D			Cut to the word end
							if (result == 1 && meta == 'y') { yank_pop();			return (1); }	//	ALT + Y			Paste the previous cut
							if (result == 1 && meta == 'w') { copy_region();		return (1); }	//	ALT + W			Copy the region or the line
							if (result == 1 && (seq[0] == 127 || seq[0] == 8)) { backward_kill_word(); return (1); }	//	ALT + BackSpace	Cut to the word start
							if (seq[0] == '[') { seq[1] = modifiers(seq);
								if (seq[1] == 'A') 						arrow_up();				//	Up				History prev
								if (seq[1] == 'B') 						arrow_down();			//	Down			History next
								if (seq[1] == 'D') 						arrow_left(0);			//	Left			Cursor left
								if (seq[1] == 'C') 						arrow_right(0);			//	Right			Cursor right
								if (seq[1] == 'H') 						home();					//	Home			Cursor to the start
								if (seq[1] == 'F')						end();					//	End				Cursor to the end
								if (seq[1] == '3' && seq[2] == '~')		delete_char();			//	Delete			Delete
								if (!strncmp(seq + 1, "3;5~", 4))	delete_word();				//	CTRL + Delete	Delete current word
							}
						} return (1);
					} return (0);
				}

			#pragma endregion

		#pragma endregion

		#pragma region "Specials"

			static int specials() {
				if (buffer.c == 0)							{ set_mark();					}	//	[CTRL + Space]	Set the mark
				else if (buffer.c == 127)					{ backspace();					}	//	[BackSpace]	Delete the previous character
				else if	(buffer.c == 1)						{ home();						}	//	[CTRL + A]	Cursor to the start
				else if (buffer.c == 2)						{ arrow_left(1);				}	//	[CTRL + B]	Cursor left
				else if (buffer.c == 4)						{ delete_char();				}	//	[CTRL + D]	Delete
				else if (buffer.c == 5)						{ end();						}	//	[CTRL + E]	Cursor to the end
				else if (buffer.c == 6)						{ arrow_right(1);				}	//	[CTRL + F]	Cursor right
				else if (buffer.c == 8)						{ backspace();					}	//	[CTRL + H]	Delete the previous character
				else if (buffer.c == 9)						{ autocomplete();				}	//	[Tab]		Auto-Complete
				else if (buffer.c == 10)					{ enter();						}	//	[CTRL + J]	Enter
				else if (buffer.c == 11)					{ kill_line();					}	//	[CTRL + K]	Cut from cursor to end
				else if (buffer.c == 12)					{ clear_screen();				}	//	[CTRL + L]	Clear screen
				else if (buffer.c == 14)					{ arrow_down();					}	//	[CTRL + N]	History prev
				else if (buffer.c == 16)					{ arrow_up();					}	//	[CTRL + P]	History next
				else if (buffer.c == 18)					{ history_search();				}	//	[CTRL + R]	History incremental search
				else if (buffer.c == 20)					{ swap_char();					}	//	[CTRL + T]	Swap the current character with the previous one
				else if (buffer.c == 21)					{ backspace_start();			}	//	[CTRL + U]	Cut from the start of the line to the cursor
				else if (buffer.c == 22)					{ readinput_quote_next();		}	//	[CTRL + V]	Insert the next key as is
				else if (buffer.c == 23)					{ unix_word_rubout();			}	//	[CTRL + W]	Cut to the previous space
				else if (buffer.c == 24)					{ ctrl_x = 1;					}	//	[CTRL + X]	Prefix: CTRL + X exchanges cursor and mark, CTRL + U undoes
				else if (buffer.c == 25)					{ yank();						}	//	[CTRL + Y]	Paste the last cut
				else if (buffer.c == 31)					{ undo();						}	//	[CTRL + _]	Undo last action
				else if (buffer.c >= 1 && buffer.c <= 26)	{ ;								}	//	Ignore other CTRL + X commands
				else if (buffer.c >= 28 && buffer.c <= 31)	{ ;								}	//	Ignore other CTRL + X commands
				else return (0);

				return (1);
			}

		#pragma endregion

	#pragma endregion

#pragma endregion

#pragma region "ReadLine"

	int readline(void) {
		int result = 0;

		// Ctrl+C corta la línea también tras Ctrl+X
		if (ctrl_x && buffer.c != 3) { ctrl_x_command(); return (0); }
		ctrl_x = 0;

		if		(ctrl_d())			result = 1;
		else if	(ctrl_c())			result = 1;
		else if	((result = enter())) ;
		else if (specials())		result = 0;
		else if (cursor())			result = 0;
		else if (print_char())		result = 0;

		return (result);
	}

#pragma endregion
