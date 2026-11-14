#pragma region "Includes"


	#include "Readinput/terminal.hpp"
	#include "Readinput/display.hpp"
	#include "Readinput/keys.hpp"
	#include "Readinput/readinput.hpp"
	#include "Readinput/termcaps.hpp"

	#include <cerrno>
	#include <cstdio>
	#include <cstdlib>
	#include <cstring>
	#include "Readinput/terminfo.hpp"
	#include <unistd.h>
	#include <cwchar>
	#include <cctype>														// isspace(), isalnum()

#pragma endregion

// La línea en edición es el prompt seguido del texto del buffer. Se guarda lo último que se
// ha pintado y, en cada tecla, se repinta desde el primer carácter que ha cambiado hasta el
// final, se borra lo que sobra con cd y se vuelve a la posición del cursor. El cursor se mueve
// siempre de forma relativa, contando filas y columnas desde la posición conocida, y todo se
// envía al terminal en un único write().
//
// Reglas de salto de fila, como xterm, VTE o el terminal de VS Code:
//	- Un carácter ancho que no cabe en lo que queda de fila deja esas columnas vacías y pasa a
//	  la fila siguiente.
//	- Al escribir en la última columna, con las capacidades am y xn, el cursor se queda en esa
//	  columna con el salto pendiente: el siguiente carácter imprimible salta de fila. Sin xn, el
//	  terminal salta en el momento. Sin am, no salta nunca y el cursor se mueve a mano.
//
// Una línea más alta que la pantalla se ve por una ventana de filas que siempre contiene el
// cursor. Nunca se escribe fuera de ella, así que el terminal solo hace scroll cuando la
// ventana baja.

#pragma region "Variables"

	// Capacidades de termcap, cargadas una sola vez. Las que faltan valen NULL
	typedef struct s_caps {
		const char	*carriage_return;	// cr
		const char	*up;				// up
		const char	*down;				// do
		const char	*right;				// nd
		const char	*left;				// le
		const char	*up_n;				// UP
		const char	*down_n;			// DO
		const char	*right_n;			// RI
		const char	*left_n;			// LE
		const char	*clear_end;			// cd
		const char	*clear_line;		// ce
		const char	*clear_screen;		// cl
		const char	*bell;				// bl
		const char	*cursor_report;		// u7, la consulta ESC[6n
		int			auto_margin;		// am
		int			eat_newline;		// xn
		int			loaded;
	} t_caps;

	// Lo que se envía al terminal en la tecla en curso
	typedef struct s_output {
		char		*value;
		size_t		len;
		size_t		capacity;
	} t_output;

	// Posición en pantalla. Las filas cuentan desde la del principio del prompt.
	// col == columnas es el salto pendiente tras escribir en la última columna
	typedef struct s_position {
		size_t		row;
		size_t		col;
		int			wrapped;			// se ha llegado aquí saltando de fila al final de una
	} t_position;

	// Lo que hay pintado en el terminal. Las filas de la línea que están en pantalla van de top
	// a bottom: las de arriba han salido por arriba y las de abajo todavía no se han pintado
	typedef struct s_screen {
		char		*prompt;			// prompt de la línea en edición
		char		*shown_prompt;		// prompt pintado, o NULL si no hay nada pintado
		char		*shown_text;
		size_t		shown_len;
		size_t		origin;				// columna en la que empieza el prompt
		t_position	cursor;				// posición del cursor del terminal
		size_t		cursor_offset;		// byte de la línea en el que se ha dejado el cursor
		size_t		top;
		size_t		bottom;
	} t_screen;

	// El repintado en curso
	typedef struct s_paint {
		int			active;				// 0 al solo calcular posiciones
		int			emitted;			// se ha escrito algo
		size_t		first_row;			// filas en las que se puede escribir
		size_t		last_row;
		size_t		old_bottom;			// las filas posteriores se pintan aunque no hayan cambiado
	} t_paint;

	// La línea que se pinta: el prompt, con secuencias de escape de ancho 0, y el texto
	typedef struct s_line {
		const char	*prompt;
		size_t		prompt_len;
		const char	*text;
		size_t		text_len;
	} t_line;

	typedef enum e_cell_kind {
		CELL_CHAR,						// ocupa columnas
		CELL_ZERO,						// se escribe sin mover el cursor: colores, combinantes
		CELL_TAB,
		CELL_NEWLINE
	} t_cell_kind;

	// Un carácter de la línea tal como se pinta
	typedef struct s_cell {
		t_cell_kind	kind;
		size_t		bytes;				// bytes que ocupa en la línea
		size_t		width;				// columnas, en CELL_CHAR
		const char	*out;				// lo que se escribe
		size_t		out_len;
		char		visible[8];			// ^X o \ooo, cuando no se escribe tal cual
	} t_cell;

	static t_caps	g_caps;
	static t_output	g_output;
	static t_screen	g_screen;
	static t_paint	g_paint;

#pragma endregion

#pragma region "Capabilities"

	// Las cadenas viven en el búfer de terminfo, que dura todo el programa
	static void load_caps(void) {
		if (g_caps.loaded) return;
		g_caps.loaded = 1;
		g_caps.carriage_return = terminfo_string(TI_CARRIAGE_RETURN);
		g_caps.up = terminfo_string(TI_CURSOR_UP);
		g_caps.down = terminfo_string(TI_CURSOR_DOWN);
		g_caps.right = terminfo_string(TI_CURSOR_RIGHT);
		g_caps.left = terminfo_string(TI_CURSOR_LEFT);
		g_caps.up_n = terminfo_string(TI_PARM_UP);
		g_caps.down_n = terminfo_string(TI_PARM_DOWN);
		g_caps.right_n = terminfo_string(TI_PARM_RIGHT);
		g_caps.left_n = terminfo_string(TI_PARM_LEFT);
		g_caps.clear_end = terminfo_string(TI_CLEAR_END);
		g_caps.clear_line = terminfo_string(TI_CLEAR_LINE);
		g_caps.clear_screen = terminfo_string(TI_CLEAR_SCREEN);
		g_caps.bell = terminfo_string(TI_BELL);
		g_caps.cursor_report = terminfo_string(TI_CURSOR_REPORT);
		g_caps.auto_margin = terminfo_flag(TI_AUTO_MARGIN);
		g_caps.eat_newline = terminfo_flag(TI_EAT_NEWLINE);
		if (!g_caps.carriage_return) g_caps.carriage_return = "\r";
		if (!g_caps.down) g_caps.down = "\n";
		if (!g_caps.bell) g_caps.bell = "\a";
	}

	static size_t columns(void) {
		if (terminal.cols < 2) return (80);
		return (terminal.cols);
	}

#pragma endregion

#pragma region "Output"

	#pragma region "Append"

		static void out_append(const char *value, size_t len) {
			if (!value || !len) return;

			if (g_output.len + len > g_output.capacity) {
				size_t capacity = g_output.capacity;
				if (!capacity) capacity = 1024;
				while (g_output.len + len > capacity) capacity *= 2;

				char *grown = static_cast<char *>(realloc(g_output.value, capacity));
				if (!grown) return;
				g_output.value = grown;
				g_output.capacity = capacity;
			}

			memcpy(g_output.value + g_output.len, value, len);
			g_output.len += len;
		}

		static void out_string(const char *value) {
			if (value) out_append(value, strlen(value));
		}

	#pragma endregion

	#pragma region "Flush"

		// Envía todo lo acumulado con un único write(), salvo que el terminal acepte menos
		void display_flush(void) {
			size_t done = 0;

			while (done < g_output.len) {
				ssize_t written = write(STDOUT_FILENO, g_output.value + done, g_output.len - done);
				if (written < 0 && errno == EINTR) continue;
				if (written <= 0) break;
				done += written;
			}
			g_output.len = 0;
		}

	#pragma endregion

	#pragma region "Beep"

		// El aviso sale en el mismo write() que el repintado de la tecla
		void display_beep(void) {
			load_caps();
			out_string(g_caps.bell);
		}

	#pragma endregion

#pragma endregion

#pragma region "Cells"

	#pragma region "Width"

		// Ancho en columnas del carácter UTF-8 de value, y sus bytes. Un byte que no forma un
		// carácter válido cuenta como uno de ancho 4, porque se muestra como \ooo
		size_t display_char_width(const char *value, size_t len, size_t *bytes) {
			mbstate_t	state;
			wchar_t		wide;

			memset(&state, 0, sizeof(state));
			size_t read = mbrtowc(&wide, value, len, &state);
			if (read == (size_t)-1 || read == (size_t)-2 || read == 0) {
				*bytes = 1;
				return (4);
			}

			*bytes = read;
			int width = wcwidth(wide);
			if (width < 0) return (1);
			return ((size_t)width);
		}

	#pragma endregion

	#pragma region "Character"

		// Un carácter UTF-8. Los combinantes tienen ancho 0 y se pintan sobre el anterior
		static void char_cell(const char *value, size_t len, t_cell *cell) {
			size_t bytes;
			size_t width = display_char_width(value, len, &bytes);

			cell->bytes = bytes;
			cell->out = value;
			cell->out_len = bytes;
			cell->width = width;
			cell->kind = CELL_CHAR;
			if (!width) cell->kind = CELL_ZERO;

			// Un byte suelto se muestra como \ooo, como hace readline
			if (bytes == 1 && width == 4) {
				snprintf(cell->visible, sizeof(cell->visible), "\\%03o", (unsigned char)value[0]);
				cell->out = cell->visible;
				cell->out_len = 4;
			}
		}

	#pragma endregion

	#pragma region "Escape"

		// Bytes de una secuencia de escape del prompt: CSI como los colores, OSC como el título,
		// o ESC y un carácter
		static size_t escape_length(const char *value, size_t len) {
			size_t i = 2;

			if (len < 2) return (len);
			if (value[1] == '[') {
				while (i < len && !((unsigned char)value[i] >= 0x40 && (unsigned char)value[i] <= 0x7E)) i++;
				if (i < len) i++;
				return (i);
			}
			if (value[1] == ']') {
				while (i < len && value[i] != '\a' && !(value[i] == '\033' && i + 1 < len && value[i + 1] == '\\')) i++;
				if (i < len && value[i] == '\a')	i++;
				else if (i < len)				i += 2;
				return (i);
			}

			return (2);
		}

	#pragma endregion

	#pragma region "Prompt Cell"

		// En el prompt, las secuencias de escape y lo que va entre \001 y \002 no ocupan columnas
		static void prompt_cell(const char *value, size_t len, t_cell *cell) {
			unsigned char c = value[0];

			cell->kind = CELL_ZERO;
			cell->out = value;
			cell->bytes = 1;
			cell->out_len = 1;
			cell->width = 0;

			if (c == '\001') {
				size_t end = 1;
				while (end < len && value[end] != '\002') end++;
				cell->out = value + 1;
				cell->out_len = end - 1;
				cell->bytes = end + (end < len);
			}
			else if (c == '\033') {
				cell->bytes = escape_length(value, len);
				cell->out_len = cell->bytes;
			}
			else if (c == '\n')				cell->kind = CELL_NEWLINE;
			else if (c == '\t')				cell->kind = CELL_TAB;
			else if (c >= 0x20 && c != 0x7F)	char_cell(value, len, cell);
		}

	#pragma endregion

	#pragma region "Text Cell"

		// En el texto, los caracteres de control se muestran como ^X
		static void text_cell(const char *value, size_t len, t_cell *cell) {
			unsigned char c = value[0];

			cell->bytes = 1;
			cell->width = 0;
			if (c == '\n')			{ cell->kind = CELL_NEWLINE; return; }
			if (c == '\t')			{ cell->kind = CELL_TAB; return; }
			if (c >= 0x20 && c != 0x7F) {
				char_cell(value, len, cell);
				return;
			}

			cell->kind = CELL_CHAR;
			cell->width = 2;
			cell->visible[0] = '^';
			cell->visible[1] = c ^ 0x40;
			cell->out = cell->visible;
			cell->out_len = 2;
		}

	#pragma endregion

	#pragma region "Next"

		// La celda que empieza en la posición offset de la línea
		static void next_cell(const t_line *line, size_t offset, t_cell *cell) {
			if (offset < line->prompt_len)	prompt_cell(line->prompt + offset, line->prompt_len - offset, cell);
			else							text_cell(line->text + offset - line->prompt_len, line->text_len - (offset - line->prompt_len), cell);
		}

	#pragma endregion

#pragma endregion

#pragma region "Layout"

	#pragma region "Rows"

		static size_t screen_rows(void) {
			if (!terminal.rows) return (24);
			return (terminal.rows);
		}

		// La fila ya existe en pantalla. Si la pantalla está llena, la primera ha salido por arriba
		static void note_row(size_t row) {
			if (row <= g_screen.bottom) return;

			g_screen.bottom = row;
			if (g_screen.bottom - g_screen.top + 1 > screen_rows()) g_screen.top = g_screen.bottom - screen_rows() + 1;
		}

	#pragma endregion

	#pragma region "Advance"

		// Avanza width columnas en la fila. Al llegar al final, el salto queda pendiente con am y
		// xn, y ocurre en el momento solo con am. Sin am el terminal no salta, y emitted lo tiene en cuenta
		static void advance(t_position *position, size_t width) {
			size_t width_limit = columns();

			position->col += width;
			position->wrapped = 0;
			if (position->col < width_limit) return;

			position->col = width_limit;
			position->wrapped = 1;
			if (g_caps.auto_margin && g_caps.eat_newline) return;

			position->row++;
			position->col = 0;
		}

	#pragma endregion

	#pragma region "Normalize"

		// Una posición con el salto pendiente es, para el cursor, el principio de la fila siguiente
		static t_position normalize(t_position position) {
			if (position.col < columns()) return (position);

			position.row++;
			position.col = 0;
			position.wrapped = 0;
			return (position);
		}

	#pragma endregion

#pragma endregion

#pragma region "Cursor"

	#pragma region "Repeat"

		// Un movimiento de count pasos, con la capacidad con parámetro si existe y se entiende.
		// Devuelve 1 si ha escrito un salto de línea, que con ONLCR deja el cursor en la columna 0
		static int move_steps(const char *single, const char *with_count, size_t count) {
			if (!count) return (0);
			const char *moved = NULL;
			if (with_count && count > 1) moved = terminfo_param(with_count, (int)count);
			if (moved) {
				out_string(moved);
				return (strchr(moved, '\n') != NULL);
			}
			if (!single) return (0);
			while (count--) out_string(single);
			return (strchr(single, '\n') != NULL);
		}

	#pragma endregion

	#pragma region "Move"

		// Mueve el cursor del terminal a la posición, siempre de forma relativa. Las filas que
		// todavía no existen se crean con saltos de línea, que hacen scroll al llegar abajo
		static void move_to(t_position target) {
			t_position	*cursor = &g_screen.cursor;
			size_t		from_col = cursor->col;

			// Con el salto pendiente, cada terminal deja el cursor en una columna distinta al
			// moverlo. Un retorno de carro lo deja siempre en la 0
			if (from_col >= columns() && !(target.row == cursor->row && target.col == cursor->col)) {
				out_string(g_caps.carriage_return);
				from_col = 0;
			}
			if (target.row < cursor->row) move_steps(g_caps.up, g_caps.up_n, cursor->row - target.row);
			if (target.row > cursor->row) {
				size_t existing = target.row;
				if (existing > g_screen.bottom) existing = g_screen.bottom;
				if (existing > cursor->row && move_steps(g_caps.down, g_caps.down_n, existing - cursor->row)) from_col = 0;

				size_t row = cursor->row;
				if (existing > row) row = existing;
				for (; row < target.row; ++row) {
					out_append("\n", 1);
					from_col = 0;
				}
				note_row(target.row);
			}

			// Un salto de línea, con OPOST y ONLCR como en readline, vuelve a la columna 0
			if (target.col == 0 && from_col != 0)	out_string(g_caps.carriage_return);
			else if (target.col < from_col)		move_steps(g_caps.left, g_caps.left_n, from_col - target.col);
			else if (target.col > from_col)		move_steps(g_caps.right, g_caps.right_n, target.col - from_col);

			cursor->row = target.row;
			cursor->col = target.col;
			cursor->wrapped = 0;
		}

	#pragma endregion

#pragma endregion

#pragma region "Emit"

	#pragma region "Writable"

		// Solo se escribe dentro de la ventana, y solo lo que ha cambiado o lo que aún no está en pantalla
		static int writable(size_t row, int changed) {
			if (!g_paint.active) return (0);
			if (row < g_paint.first_row || row > g_paint.last_row) return (0);
			return (changed || row > g_paint.old_bottom);
		}

	#pragma endregion

	#pragma region "At"

		// Escribe en la posición at, moviendo antes el cursor si no está ahí. Un carácter visible
		// también vale con el cursor en el salto pendiente de la fila anterior: el terminal salta solo
		static void emit_at(t_position at, const char *value, size_t len, int visible) {
			t_position	cursor = g_screen.cursor;
			int			there = (cursor.row == at.row && cursor.col == at.col);

			if (visible && at.col == 0 && cursor.row + 1 == at.row && cursor.col == columns()) there = 1;
			if (!there) move_to(normalize(at));
			out_append(value, len);
			g_paint.emitted = 1;
		}

		static void emit_spaces(t_position at, size_t count) {
			emit_at(at, " ", 1, 1);
			while (--count) out_append(" ", 1);
		}

	#pragma endregion

	#pragma region "Emitted"

		// El cursor del terminal ha quedado tras lo escrito. Sin am, se queda en la última columna
		static void emitted(t_position position) {
			if (position.wrapped && !g_caps.auto_margin) {
				g_screen.cursor.row = position.row - 1;
				g_screen.cursor.col = columns() - 1;
				g_screen.cursor.wrapped = 0;
				note_row(position.row - 1);
				return;
			}

			g_screen.cursor = position;
			note_row(position.row);
		}

	#pragma endregion

#pragma endregion

#pragma region "Place"

	#pragma region "Newline"

		// Un salto de línea del texto borra el resto de la fila y pasa a la siguiente
		static void place_newline(t_position *position, int changed) {
			size_t	width_limit = columns();
			int		row_writable = writable(position->row, changed);

			if (row_writable && position->col < width_limit && g_caps.clear_line)
				emit_at(*position, g_caps.clear_line, strlen(g_caps.clear_line), 0);

			// Sin xn, el terminal ya ha saltado de fila al llenar la anterior
			if (position->wrapped && position->col == 0) {
				position->wrapped = 0;
				return;
			}

			t_position next = { position->row + 1, 0, 0 };
			if (row_writable && next.row <= g_paint.last_row) {
				t_position at = *position;
				if (at.col >= width_limit) at.col = width_limit - 1;
				emit_at(at, "\r\n", 2, 0);
				emitted(next);
			}
			*position = next;
		}

	#pragma endregion

	#pragma region "Spaces"

		static void place_spaces(t_position *position, size_t count, int changed) {
			if (!count) return;
			if (!writable(position->row, changed)) {
				advance(position, count);
				return;
			}

			emit_spaces(*position, count);
			advance(position, count);
			emitted(*position);
		}

	#pragma endregion

	#pragma region "Cell"

		// Coloca la celda en la posición y la deja tras ella. Escribe lo que haga falta según
		// la ventana y lo que haya cambiado
		static void place_cell(t_position *position, const t_cell *cell, int changed) {
			size_t width_limit = columns();

			// Sin mover el cursor, pegado a lo anterior: colores y combinantes
			if (cell->kind == CELL_ZERO) {
				if (writable(position->row, changed)) emit_at(*position, cell->out, cell->out_len, 0);
				return;
			}
			if (cell->kind == CELL_NEWLINE) {
				place_newline(position, changed);
				return;
			}

			// El salto pendiente se resuelve al escribir el siguiente carácter
			if (position->col == width_limit) {
				position->row++;
				position->col = 0;
			}

			if (cell->kind == CELL_TAB) {
				size_t width = 8 - position->col % 8;
				if (width > width_limit - position->col) width = width_limit - position->col;
				place_spaces(position, width, changed);
				return;
			}

			// Un carácter ancho que no cabe deja la fila con espacios y pasa a la siguiente
			size_t width = cell->width;
			if (width > width_limit) width = width_limit;
			if (position->col + width > width_limit) {
				place_spaces(position, width_limit - position->col, changed);
				if (position->col == width_limit) {
					position->row++;
					position->col = 0;
				}
			}

			if (!writable(position->row, changed)) {
				advance(position, width);
				return;
			}
			emit_at(*position, cell->out, cell->out_len, 1);
			advance(position, width);
			emitted(*position);
		}

	#pragma endregion

	#pragma region "Start"

		// Dónde se pinta de verdad la celda que empieza en position: tras el salto pendiente o,
		// si es un carácter ancho que no cabe, al principio de la fila siguiente
		static t_position cell_start(t_position position, const t_cell *cell) {
			size_t width_limit = columns();

			if (cell->kind == CELL_ZERO || cell->kind == CELL_NEWLINE) return (position);
			position = normalize(position);
			if (cell->kind == CELL_CHAR && position.col && position.col + cell->width > width_limit) {
				position.row++;
				position.col = 0;
			}
			return (position);
		}

	#pragma endregion

#pragma endregion

#pragma region "Draw"

	#pragma region "Layout"

		// Recorre la línea sin escribir nada: dónde se ve el cursor y dónde acaba la línea
		static void layout(const t_line *line, size_t cursor, t_position *cursor_position, t_position *end) {
			t_position	position = { 0, g_screen.origin, 0 };
			size_t		total = line->prompt_len + line->text_len;
			size_t		offset = 0;
			int			found = 0;
			t_cell		cell;

			while (offset < total) {
				next_cell(line, offset, &cell);
				if (!found && cursor < offset + cell.bytes) {
					*cursor_position = cell_start(position, &cell);
					found = 1;
				}
				place_cell(&position, &cell, 0);
				offset += cell.bytes;
			}
			if (!found) *cursor_position = position;
			*end = position;
		}

	#pragma endregion

	#pragma region "Difference"

		// Primer byte en el que la línea difiere de lo pintado
		static size_t first_difference(const t_line *line) {
			const char	*shown_prompt = g_screen.shown_prompt;
			size_t		shown_prompt_len = strlen(shown_prompt);
			size_t		i = 0;

			while (i < line->prompt_len && i < shown_prompt_len && line->prompt[i] == shown_prompt[i]) i++;
			if (i < line->prompt_len || i < shown_prompt_len) return (i);

			size_t j = 0;
			while (j < line->text_len && j < g_screen.shown_len && line->text[j] == g_screen.shown_text[j]) j++;
			return (line->prompt_len + j);
		}

	#pragma endregion

	#pragma region "Start Of Change"

		// Indica si en offset empieza una celda de ancho 0, como un combinante
		static int zero_cell_at(const t_line *line, size_t offset) {
			t_cell cell;

			if (!line || offset >= line->prompt_len + line->text_len) return (0);
			next_cell(line, offset, &cell);
			return (cell.kind == CELL_ZERO);
		}

		// Devuelve dónde empieza la celda que contiene el primer cambio. Se empieza en el carácter
		// visible anterior si ahí hay un salto pendiente, para que el terminal salte de fila por sí
		// mismo, y si la celda que cambia es de ancho 0, porque el terminal la ha unido al carácter
		// anterior y solo se borra escribiéndolo otra vez
		static size_t start_of_change(const t_line *line, const t_line *shown, size_t change) {
			t_position	position = { 0, g_screen.origin, 0 };
			size_t		total = line->prompt_len + line->text_len;
			size_t		offset = 0;
			size_t		visible_offset = 0;
			int			pending_back = (change < total || change < line->prompt_len + g_screen.shown_len);
			t_cell		cell;

			while (offset < total) {
				next_cell(line, offset, &cell);
				if (offset + cell.bytes > change) break;
				if (cell.kind != CELL_ZERO) visible_offset = offset;
				place_cell(&position, &cell, 0);
				offset += cell.bytes;
			}

			int zero_change = (zero_cell_at(line, offset) || zero_cell_at(shown, offset));
			if (pending_back && (position.col == columns() || zero_change) && offset > 0) return (visible_offset);
			return (offset);
		}

	#pragma endregion

	#pragma region "Save"

		static void save_shown(const t_line *line) {
			free(g_screen.shown_prompt);
			free(g_screen.shown_text);

			g_screen.shown_prompt = static_cast<char *>(malloc(line->prompt_len + 1));
			g_screen.shown_text = static_cast<char *>(malloc(line->text_len + 1));
			if (!g_screen.shown_prompt || !g_screen.shown_text) {
				free(g_screen.shown_prompt);
				free(g_screen.shown_text);
				g_screen.shown_prompt = NULL;
				g_screen.shown_text = NULL;
				g_screen.shown_len = 0;
				return;
			}

			memcpy(g_screen.shown_prompt, line->prompt, line->prompt_len);
			g_screen.shown_prompt[line->prompt_len] = '\0';
			memcpy(g_screen.shown_text, line->text, line->text_len);
			g_screen.shown_text[line->text_len] = '\0';
			g_screen.shown_len = line->text_len;
		}

		static void forget_shown(void) {
			free(g_screen.shown_prompt);
			free(g_screen.shown_text);
			g_screen.shown_prompt = NULL;
			g_screen.shown_text = NULL;
			g_screen.shown_len = 0;
		}

	#pragma endregion

	#pragma region "Window"

		// El cursor ha quedado por encima de la pantalla en una línea más alta que ella. La línea
		// ocupa toda la pantalla, así que se sube a la primera fila, se borra y la pantalla pasa
		// a mostrar las filas que empiezan en la del cursor
		static void shift_window(size_t new_top) {
			t_position top_left = { g_screen.top, 0, 0 };

			move_to(top_left);
			out_string(g_caps.clear_end);

			g_screen.top = new_top;
			g_screen.bottom = new_top + screen_rows() - 1;
			g_screen.cursor.row = new_top;
			g_screen.cursor.col = 0;
			g_screen.cursor.wrapped = 0;
			forget_shown();
		}

	#pragma endregion

	#pragma region "End"

		// Tras pintar, se borra lo que sobra desde el final de la línea. Con el salto pendiente
		// al final, un espacio fuerza el salto y deja creada la fila siguiente
		static void finish_rows(t_position end) {
			if (end.col == columns()) {
				t_position next = { end.row + 1, 0, 0 };
				if (next.row > g_paint.last_row) return;

				if (g_screen.cursor.row == end.row && g_screen.cursor.col == end.col) {
					out_string(" ");
					out_string(g_caps.carriage_return);
					g_screen.cursor = next;
					note_row(next.row);
				}
				else move_to(next);
				out_string(g_caps.clear_end);
				return;
			}

			if (g_screen.cursor.row != end.row || g_screen.cursor.col != end.col) move_to(end);
			out_string(g_caps.clear_end);
		}

	#pragma endregion

	#pragma region "Paint"

		// Pinta la línea desde lo que ha cambiado y deja el cursor del terminal en la posición
		// cursor, contada en bytes desde el principio del prompt. Si la línea no cabe en la
		// pantalla, solo se pintan las filas de la ventana que contiene el cursor. Devuelve la
		// posición del final de la línea
		static t_position paint(const t_line *line, size_t cursor) {
			size_t		total = line->prompt_len + line->text_len;
			t_position	cursor_position;
			t_position	end;

			load_caps();
			layout(line, cursor, &cursor_position, &end);
			t_position target = normalize(cursor_position);
			if (target.row < g_screen.top) shift_window(target.row);

			size_t	change = 0;
			int		identical = 0;
			t_line	shown;
			t_line	*shown_line = NULL;
			if (g_screen.shown_prompt) {
				change = first_difference(line);
				identical = (change == total && g_screen.shown_len == line->text_len && strlen(g_screen.shown_prompt) == line->prompt_len);
				shown.prompt = g_screen.shown_prompt;
				shown.prompt_len = strlen(g_screen.shown_prompt);
				shown.text = g_screen.shown_text;
				shown.text_len = g_screen.shown_len;
				shown_line = &shown;
			}

			size_t from = total;
			if (!identical) from = start_of_change(line, shown_line, change);

			g_paint.active = 1;
			g_paint.emitted = 0;
			g_paint.first_row = g_screen.top;
			g_paint.last_row = g_screen.top + screen_rows() - 1;
			if (target.row > g_paint.last_row) g_paint.last_row = target.row;
			g_paint.old_bottom = g_screen.bottom;

			t_position	position = { 0, g_screen.origin, 0 };
			size_t		offset = 0;
			t_cell		cell;
			while (offset < total && position.row <= g_paint.last_row) {
				next_cell(line, offset, &cell);
				place_cell(&position, &cell, offset >= from);
				offset += cell.bytes;
			}

			int dirty = (!identical || g_paint.emitted);
			if (dirty && end.row <= g_paint.last_row) finish_rows(end);
			g_paint.active = 0;

			if (dirty) save_shown(line);
			g_screen.cursor_offset = cursor;
			move_to(target);
			return (end);
		}

	#pragma endregion

	#pragma region "Draw"

		// Pinta un prompt y un texto cualesquiera. El cursor se cuenta en bytes desde el principio
		// del prompt, así que también puede estar dentro de él, como en la búsqueda con Ctrl+R
		void display_draw(const char *prompt, const char *text, size_t text_len, size_t cursor) {
			t_line line;

			if (!prompt) prompt = "";
			if (!text) text_len = 0;
			line.prompt = prompt;
			line.prompt_len = strlen(prompt);
			line.text = text;
			if (!text) line.text = "";
			line.text_len = text_len;

			paint(&line, cursor);
			display_flush();
		}

	#pragma endregion

	#pragma region "Refresh"

		// La línea en edición: el prompt actual y el buffer, con el cursor en su posición
		void display_refresh(void) {
			const char *prompt = g_screen.prompt;

			if (!prompt) prompt = "";
			if (!buffer.value) {
				display_flush();
				return;
			}
			display_draw(prompt, buffer.value, buffer.length, strlen(prompt) + buffer.position);
		}

	#pragma endregion

#pragma endregion

#pragma region "Lifecycle"

	#pragma region "Reset"

		// La línea empieza en la fila del cursor, en la columna column
		static void reset_screen(size_t column) {
			if (column >= columns()) column = 0;

			forget_shown();
			g_screen.origin = column;
			g_screen.cursor.row = 0;
			g_screen.cursor.col = column;
			g_screen.cursor.wrapped = 0;
			g_screen.cursor_offset = 0;
			g_screen.top = 0;
			g_screen.bottom = 0;
		}

	#pragma endregion

	#pragma region "Start"

		// Empieza una línea nueva donde esté el cursor, con su prompt. La columna se pregunta al
		// terminal, porque una salida sin salto de línea deja el prompt detrás de ella, como en
		// bash. Si el terminal no contesta, no se le vuelve a preguntar
		void display_start(const char *prompt) {
			static int	no_report;
			size_t		row = 0;
			size_t		column = 0;

			load_caps();
			display_set_prompt(prompt);
			display_flush();

			if (!no_report && g_caps.cursor_report && !key_cursor_position(&row, &column)) {
				no_report = 1;
				column = 0;
			}
			reset_screen(column);
		}

	#pragma endregion

	#pragma region "Set Prompt"

		// Cambia el prompt de la línea en edición, como (arg: 3) en vi. Se pinta en el siguiente repintado
		void display_set_prompt(const char *prompt) {
			char *copy = NULL;

			if (prompt) copy = strdup(prompt);
			free(g_screen.prompt);
			g_screen.prompt = copy;
		}

	#pragma endregion

	#pragma region "Finish"

		// Termina la línea: la pinta entera con tail detrás, como ^C, y deja el cursor al principio
		// de la fila siguiente. Si el texto llena la última fila, esa fila nueva ya existe
		void display_finish(const char *tail) {
			const char	*prompt = g_screen.prompt;
			const char	*text = "";
			size_t		text_len = 0;
			t_line		line;

			if (!prompt) prompt = "";
			if (!tail) tail = "";
			if (buffer.value) {
				text = buffer.value;
				text_len = buffer.length;
			}

			char *full = static_cast<char *>(malloc(text_len + strlen(tail) + 1));
			if (!full) return;
			memcpy(full, text, text_len);
			memcpy(full + text_len, tail, strlen(tail) + 1);

			line.prompt = prompt;
			line.prompt_len = strlen(prompt);
			line.text = full;
			line.text_len = text_len + strlen(tail);

			size_t		total = line.prompt_len + line.text_len;
			t_position	end = paint(&line, total);
			if (!end.wrapped) out_string("\r\n");
			display_flush();

			free(full);
			forget_shown();
		}

	#pragma endregion

	#pragma region "Resize"

		// Cómo ha quedado la línea en pantalla tras el cambio de tamaño
		typedef enum e_reflow {
			REFLOW_UNKNOWN,				// no se sabe: el terminal no contesta o los dos casos coinciden
			REFLOW_NONE,				// las filas siguen donde estaban, como en xterm
			REFLOW_DONE					// el terminal ha recolocado el texto, como Windows Terminal o VTE
		} t_reflow;

		// Pregunta al terminal dónde ha quedado el cursor. Si ha recolocado el texto, el cursor
		// está donde lo pondría la línea pintada con el ancho nuevo; si no, sigue en su columna.
		// Además, el principio de la línea no puede estar por encima de la pantalla
		static t_reflow detect_reflow(size_t kept_col, size_t kept_up, size_t moved_col, size_t moved_up, size_t *row) {
			static int	no_report;
			size_t		column = 0;

			if (no_report || !g_caps.cursor_report) return (REFLOW_UNKNOWN);
			if (!key_cursor_position(row, &column)) {
				no_report = 1;
				return (REFLOW_UNKNOWN);
			}
			if (column >= columns()) column = columns() - 1;

			int kept = (column == kept_col && *row >= kept_up);
			int moved = (column == moved_col && *row >= moved_up);
			if (kept && !moved) return (REFLOW_NONE);
			if (moved && !kept) return (REFLOW_DONE);
			return (REFLOW_UNKNOWN);
		}

		// El terminal ha cambiado de tamaño. Se sube a la primera fila visible de la línea, se borra
		// y se vuelve a empezar ahí con el tamaño nuevo. Hay terminales que recolocan el texto al
		// cambiar el ancho y otros que no, y la posición del cursor dice cuál es el caso. Si no se
		// sabe, se sube lo menor de las dos cuentas, que nunca borra lo que había encima de la
		// línea, aunque se quede corto y deje restos de ella arriba
		void display_resize(void) {
			load_caps();
			key_settle_resize();

			size_t old_up = g_screen.cursor.row - g_screen.top;
			size_t old_col = g_screen.cursor.col;
			size_t old_origin = g_screen.origin;
			int		old_top = (g_screen.top != 0);

			terminal_update_limits();
			size_t width = columns();

			// Las filas no se han movido: el cursor sigue en su columna, o en la última si ya no cabe
			size_t kept_up = old_up;
			size_t kept_col = old_col;
			if (kept_col >= width) kept_col = width - 1;

			// El terminal ha recolocado el texto: la línea está pintada con el ancho nuevo, y lo que
			// había delante del prompt en su fila ocupa ahora otras columnas
			size_t moved_origin = old_origin % width;
			size_t moved_up = old_up;
			size_t moved_col = kept_col;
			if (g_screen.shown_prompt) {
				t_line		line = { g_screen.shown_prompt, strlen(g_screen.shown_prompt), g_screen.shown_text, g_screen.shown_len };
				t_position	cursor_position;
				t_position	end;

				g_screen.origin = moved_origin;
				layout(&line, g_screen.cursor_offset, &cursor_position, &end);
				cursor_position = normalize(cursor_position);
				moved_up = cursor_position.row;
				moved_col = cursor_position.col;
			}

			size_t		row = screen_rows() - 1;
			t_reflow	reflow = detect_reflow(kept_col, kept_up, moved_col, moved_up, &row);

			size_t up = kept_up;
			if (reflow == REFLOW_DONE || (reflow == REFLOW_UNKNOWN && moved_up < up)) up = moved_up;
			if (up > row) up = row;
			if (up >= screen_rows()) up = screen_rows() - 1;

			// La columna del prompt solo se conserva si se ha llegado de verdad a su fila
			size_t column = 0;
			if (reflow == REFLOW_DONE && up == moved_up)							column = moved_origin;
			else if (reflow != REFLOW_DONE && !old_top && up == old_up && old_origin < width)	column = old_origin;

			out_string(g_caps.carriage_return);
			move_steps(g_caps.up, g_caps.up_n, up);
			move_steps(g_caps.right, g_caps.right_n, column);
			out_string(g_caps.clear_end);

			reset_screen(column);
		}

	#pragma endregion

	#pragma region "Below"

		// Escribe text tal cual, con la línea ya terminada con display_finish, como el listado
		// del autocompletado. Los saltos de línea van como \r\n, que también sirve sin ONLCR
		void display_write(const char *text, size_t len) {
			out_append(text, len);
			display_flush();
		}

		// Vuelve a empezar la línea en edición donde esté el cursor, con el mismo prompt
		void display_restart(void) {
			char *prompt = NULL;

			if (g_screen.prompt) prompt = strdup(g_screen.prompt);
			display_start(prompt);
			free(prompt);
		}

	#pragma endregion

	#pragma region "Bracketed Paste"

		// Con el modo activo, el terminal envía lo pegado entre ESC[200~ y ESC[201~
		void display_paste_mode(int enable) {
			if (enable)	out_string("\033[?2004h");
			else		out_string("\033[?2004l");
		}

	#pragma endregion

	#pragma region "Free"

		// Libera el prompt y el búfer de salida, que duran toda la sesión. Se llama al salir del shell
		void display_free(void) {
			free(g_output.value);
			free(g_screen.prompt);
			free(g_screen.shown_prompt);
			free(g_screen.shown_text);
			g_output = t_output{};
			g_screen.prompt = NULL;
			g_screen.shown_prompt = NULL;
			g_screen.shown_text = NULL;
		}

	#pragma endregion

	#pragma region "Clear Screen"

		// Ctrl+L: limpia la pantalla. La línea se vuelve a pintar entera arriba del todo
		void display_clear_screen(void) {
			load_caps();
			if (g_caps.clear_screen)	out_string(g_caps.clear_screen);
			else						out_string("\033[H\033[2J");

			reset_screen(0);
		}

	#pragma endregion

#pragma endregion
