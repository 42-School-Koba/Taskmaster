#pragma region "Includes"

	#include "Readinput/terminal.hpp"
	#include "Readinput/display.hpp"
	#include "Readinput/killring.hpp"
	#include "Readinput/readinput.hpp"

	#include <cstdlib>
	#include <cstring>
	#include <cctype>														// isspace(), isalnum()
	#include <unistd.h>														// write(), read()

#pragma endregion

#pragma region "Information"

	// El anillo de cortes, como el kill ring de readline, que comparten los modos emacs y vi.
	//
	// Lo que borran Ctrl+K, Ctrl+U, Ctrl+W, Alt+D, Alt+Backspace y los borrados de vi entra en el
	// anillo, que guarda las 10 últimas entradas durante toda la sesión. En emacs, los cortes
	// seguidos, sin otra tecla en medio, forman una sola entrada: lo cortado hacia delante se añade
	// al final y lo cortado hacia atrás, al principio. En vi, como en bash, cada corte es una entrada
	// nueva, también Ctrl+W y Ctrl+U en el modo inserción.
	//
	// Ctrl+Y pega la entrada actual, y Alt+Y, justo después de pegar, cambia lo pegado por la
	// entrada anterior, dando la vuelta al llegar a la primera. La entrada a la que se llega así
	// pasa a ser la actual. p y P de vi pegan también la entrada actual.
	//
	// Con set -o system_clipboard, cada entrada nueva o ampliada va además al portapapeles del
	// sistema con la secuencia OSC 52, que entienden xterm, Windows Terminal, kitty o tmux.

	#define KILL_RING_MAX	10

	typedef enum e_last_key {
		LAST_OTHER,
		LAST_KILL,
		LAST_YANK
	} t_last_key;

	static char			*g_ring[KILL_RING_MAX];
	static size_t		g_count;
	static size_t		g_index;					// la entrada actual

	static t_last_key	g_previous;					// lo que hizo la tecla anterior
	static t_last_key	g_current;					// lo que hace la tecla en curso

	static size_t		g_yank_start;				// lo último pegado, para Alt+Y
	static size_t		g_yank_len;

#pragma endregion

#pragma region "Keys"

	// Antes de cada tecla: lo que hizo la anterior decide si un corte se junta o si Alt+Y vale
	void kill_ring_next_key(void) {
		g_previous = g_current;
		g_current = LAST_OTHER;
	}

#pragma endregion

#pragma region "System Clipboard"

	// Envía la entrada al portapapeles del sistema: ESC ] 52 ; c ; texto en base64 BEL
	static void system_clipboard(const char *text) {
		static const char	digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		static const char	start[] = "\033]52;c;";
		if (!editor.system_clipboard) return;

		size_t	len = strlen(text);
		char *out = static_cast<char *>(malloc(sizeof(start) - 1 + (len + 2) / 3 * 4 + 1));
		if (!out) return;

		size_t at = sizeof(start) - 1;
		memcpy(out, start, at);
		for (size_t i = 0; i < len; i += 3) {
			unsigned int	group = (unsigned char)text[i] << 16;
			size_t			left = len - i;

			if (left > 1) group |= (unsigned char)text[i + 1] << 8;
			if (left > 2) group |= (unsigned char)text[i + 2];
			out[at++] = digits[(group >> 18) & 0x3F];
			out[at++] = digits[(group >> 12) & 0x3F];
			if (left > 1)	out[at++] = digits[(group >> 6) & 0x3F];
			else			out[at++] = '=';
			if (left > 2)	out[at++] = digits[group & 0x3F];
			else			out[at++] = '=';
		}
		out[at++] = '\a';
		display_write(out, at);
		free(out);
	}

#pragma endregion

#pragma region "Save"

	#pragma region "Join"

		// Junta el texto con la entrada actual, delante o detrás
		static int join(const char *text, size_t len, t_kill_direction direction) {
			size_t	current_len = strlen(g_ring[g_index]);
			char *joined = static_cast<char *>(malloc(current_len + len + 1));

			if (!joined) return (0);
			if (direction == KILL_BACKWARD) {
				memcpy(joined, text, len);
				memcpy(joined + len, g_ring[g_index], current_len);
			} else {
				memcpy(joined, g_ring[g_index], current_len);
				memcpy(joined + current_len, text, len);
			}
			joined[current_len + len] = '\0';
			free(g_ring[g_index]);
			g_ring[g_index] = joined;
			return (1);
		}

	#pragma endregion

	#pragma region "Add"

		// Una entrada nueva, la actual. Con el anillo lleno se olvida la más antigua
		static int add(const char *text, size_t len) {
			char *entry = static_cast<char *>(malloc(len + 1));

			if (!entry) return (0);
			memcpy(entry, text, len);
			entry[len] = '\0';

			if (g_count == KILL_RING_MAX) {
				free(g_ring[0]);
				memmove(g_ring, g_ring + 1, (KILL_RING_MAX - 1) * sizeof(char *));
				g_count--;
			}
			g_ring[g_count++] = entry;
			g_index = g_count - 1;
			return (1);
		}

	#pragma endregion

	#pragma region "Save"

		// Guarda lo que va de start a end en el buffer. Un corte vacío no guarda nada, pero no
		// rompe la racha: Ctrl+K al final de la línea entre dos Ctrl+W no los separa
		static void save(size_t start, size_t end, t_kill_direction direction) {
			int joins = (direction != KILL_ALONE && g_previous == LAST_KILL && g_count);

			if (start >= end) {
				if (joins) g_current = LAST_KILL;
				return;
			}

			int saved;
			if (joins)	saved = join(buffer.value + start, end - start, direction);
			else		saved = add(buffer.value + start, end - start);
			if (!saved) return;

			g_current = LAST_KILL;
			system_clipboard(g_ring[g_index]);
		}

	#pragma endregion

#pragma endregion

#pragma region "Cut"

	// Guarda lo que va de start a end y lo borra, como un paso de deshacer. El cursor queda en
	// start. Devuelve 0 si no había nada que cortar
	int kill_ring_cut(size_t start, size_t end, t_kill_direction direction) {
		if (end > buffer.length) end = buffer.length;
		save(start, end, direction);
		if (start >= end) return (0);

		undo_push(0);
		buffer_remove(start, end);
		buffer.position = start;
		return (1);
	}

#pragma endregion

#pragma region "Copy"

	// Guarda lo que va de start a end sin borrarlo: Alt+W de emacs, y e Y de vi
	void kill_ring_copy(size_t start, size_t end, t_kill_direction direction) {
		if (end > buffer.length) end = buffer.length;
		save(start, end, direction);
	}

#pragma endregion

#pragma region "Top"

	// La entrada actual, la que pegan Ctrl+Y, p y P. NULL si el anillo está vacío
	const char *kill_ring_top(void) {
		if (!g_count) return (NULL);
		return (g_ring[g_index]);
	}

#pragma endregion

#pragma region "Yank"

	#pragma region "Yank"

		// Ctrl+Y: pega la entrada actual en el cursor, que queda detrás. La marca va al principio
		// de lo pegado, como en readline
		int kill_ring_yank(void) {
			if (!g_count) return (0);

			size_t len = strlen(g_ring[g_index]);
			undo_push(0);
			if (!buffer_insert(buffer.position, g_ring[g_index], len)) return (0);

			g_yank_start = buffer.position;
			g_yank_len = len;
			buffer.mark = buffer.position;
			buffer.mark_set = 1;
			buffer.position += len;
			g_current = LAST_YANK;
			return (1);
		}

	#pragma endregion

	#pragma region "Yank Pop"

		// Alt+Y, solo justo después de Ctrl+Y o de otro Alt+Y: cambia lo pegado por la entrada
		// anterior del anillo
		int kill_ring_yank_pop(void) {
			if (g_previous != LAST_YANK || !g_count) return (0);
			if (g_yank_start + g_yank_len > buffer.length) return (0);

			undo_push(0);
			buffer_remove(g_yank_start, g_yank_start + g_yank_len);
			buffer.position = g_yank_start;

			g_index = (g_index + g_count - 1) % g_count;
			size_t len = strlen(g_ring[g_index]);
			if (!buffer_insert(g_yank_start, g_ring[g_index], len)) return (0);

			g_yank_len = len;
			buffer.position = g_yank_start + len;
			g_current = LAST_YANK;
			return (1);
		}

	#pragma endregion

#pragma endregion

#pragma region "Free"

	// El anillo dura toda la sesión. Se libera al salir
	void kill_ring_free(void) {
		for (size_t i = 0; i < g_count; ++i) free(g_ring[i]);
		memset(g_ring, 0, sizeof(g_ring));
		g_count = 0;
		g_index = 0;
		g_previous = LAST_OTHER;
		g_current = LAST_OTHER;
	}

#pragma endregion
