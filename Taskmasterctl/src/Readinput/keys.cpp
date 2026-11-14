#pragma region "Includes"


	#include "Readinput/terminal.hpp"
	#include "Readinput/keys.hpp"
	#include "Readinput/terminfo.hpp"

	#include <cerrno>
	#include <climits>
	#include <csignal>
	#include <cstdlib>
	#include <cstring>
	#include <sys/select.h>
	#include <ctime>
	#include <unistd.h>
	#include <cctype>														// isspace(), isalnum()

#pragma endregion

// Todo lo que llega del terminal pasa por una cola. Se lee por bloques, así que pegar 4000
// caracteres son unas pocas llamadas a read(), y nada se pierde: lo que no forma parte de la
// tecla en curso, como lo escrito antes de la respuesta a ESC[6n, se queda para después.
//
// Las señales solo marcan una variable. La espera usa pselect con SIGINT y SIGWINCH bloqueadas
// hasta el último momento, así una señal que llega justo antes de esperar no se pierde.

#pragma region "Variables"

	#define ESCAPE_TIMEOUT		20		// ms para decidir si ESC va solo, en vi
	#define SEQUENCE_TIMEOUT	50		// ms para el resto de una secuencia o de un carácter UTF-8
	#define REPORT_TIMEOUT		500		// ms para la respuesta a ESC[6n
	#define RESIZE_QUIET		100		// ms sin otro SIGWINCH para dar por terminado un cambio de tamaño
	#define READ_BLOCK			4096
	#define CTRL_C				3

	typedef struct s_queue {
		unsigned char	*value;
		size_t			start;
		size_t			len;
		size_t			capacity;
	} t_queue;

	typedef enum e_fill {
		FILL_DATA,
		FILL_TIMEOUT,
		FILL_SIGNAL,
		FILL_END
	} t_fill;

	static t_queue g_queue;

	// El plazo de TMOUT para leer la orden, en el reloj monótono
	static struct timespec	g_deadline;
	static int				g_deadline_set;

#pragma endregion

#pragma region "Queue"

	#pragma region "Wait"

		// Espera a que haya algo que leer durante timeout ms, o sin límite si es negativo.
		// Con signals, una señal pendiente corta la espera antes de empezar
		static t_fill wait_input(int timeout, int signals) {
			sigset_t		blocked, previous;
			fd_set			readable;
			struct timespec	limit;
			struct timespec	*limit_pointer = NULL;

			sigemptyset(&blocked);
			sigaddset(&blocked, SIGINT);
			sigaddset(&blocked, SIGWINCH);
			sigprocmask(SIG_BLOCK, &blocked, &previous);

			if (signals && (terminal.pending_interrupt || terminal.pending_resize || terminal.pending_hangup || terminal.pending_child)) {
				sigprocmask(SIG_SETMASK, &previous, NULL);
				return (FILL_SIGNAL);
			}

			if (timeout >= 0) {
				limit.tv_sec = timeout / 1000;
				limit.tv_nsec = (long)(timeout % 1000) * 1000000L;
				limit_pointer = &limit;
			}

			FD_ZERO(&readable);
			FD_SET(STDIN_FILENO, &readable);
			int result = pselect(STDIN_FILENO + 1, &readable, NULL, NULL, limit_pointer, &previous);
			sigprocmask(SIG_SETMASK, &previous, NULL);

			if (result > 0)		return (FILL_DATA);
			if (result == 0)	return (FILL_TIMEOUT);
			if (errno == EINTR)	return (FILL_SIGNAL);
			return (FILL_END);
		}

	#pragma endregion

	#pragma region "Fill"

		// Añade a la cola lo que haya en el terminal, esperando como mucho timeout ms
		static t_fill fill(int timeout, int signals) {
			t_fill waited = wait_input(timeout, signals);
			if (waited != FILL_DATA) return (waited);

			if (g_queue.start && g_queue.start == g_queue.len) {
				g_queue.start = 0;
				g_queue.len = 0;
			}
			if (g_queue.len + READ_BLOCK > g_queue.capacity) {
				if (g_queue.start) {
					memmove(g_queue.value, g_queue.value + g_queue.start, g_queue.len - g_queue.start);
					g_queue.len -= g_queue.start;
					g_queue.start = 0;
				}
				size_t capacity = g_queue.capacity;
				if (!capacity) capacity = READ_BLOCK * 2;
				while (g_queue.len + READ_BLOCK > capacity) capacity *= 2;
				if (capacity != g_queue.capacity) {
					unsigned char *grown = static_cast<unsigned char *>(realloc(g_queue.value, capacity));
					if (!grown) return (FILL_END);
					g_queue.value = grown;
					g_queue.capacity = capacity;
				}
			}

			ssize_t readed = read(STDIN_FILENO, g_queue.value + g_queue.len, READ_BLOCK);
			if (readed < 0 && errno == EINTR)	return (FILL_SIGNAL);
			if (readed <= 0)					return (FILL_END);
			g_queue.len += readed;
			return (FILL_DATA);
		}

	#pragma endregion

	#pragma region "Access"

		static size_t queued(void) {
			return (g_queue.len - g_queue.start);
		}

		static unsigned char queue_at(size_t index) {
			return (g_queue.value[g_queue.start + index]);
		}

		// Se asegura de que la cola tenga count bytes, esperando cada bloque como mucho timeout ms
		static int ensure(size_t count, int timeout) {
			while (queued() < count) {
				t_fill result = fill(timeout, 0);
				if (result == FILL_SIGNAL && timeout < 0) continue;
				if (result != FILL_DATA) return (0);
			}
			return (1);
		}

		static void consume(size_t count) {
			g_queue.start += count;
		}

		// Hay bytes esperando, sin leer del terminal
		int key_pending(void) {
			return (queued() > 0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Decode"

	#pragma region "Take"

		// Pasa los primeros count bytes de la cola a la tecla, que siempre acaba en '\0'
		static t_key_status take(t_key *key, size_t count) {
			if (count > sizeof(key->bytes) - 1) count = sizeof(key->bytes) - 1;
			for (size_t i = 0; i < count; ++i) key->bytes[i] = queue_at(i);
			key->len = count;
			consume(count);
			return (KEY_OK);
		}

	#pragma endregion

	#pragma region "UTF-8"

		// Bytes del carácter UTF-8 que empieza en offset. Un byte que no forma un carácter válido va solo
		static size_t utf8_length(size_t offset) {
			unsigned char	lead = queue_at(offset);
			size_t			length = 1;

			if (lead >= 0xF0 && lead <= 0xF4)		length = 4;
			else if (lead >= 0xE0 && lead <= 0xEF)	length = 3;
			else if (lead >= 0xC2 && lead <= 0xDF)	length = 2;
			if (length == 1) return (1);

			if (!ensure(offset + length, SEQUENCE_TIMEOUT)) return (1);
			for (size_t i = 1; i < length; ++i)
				if ((queue_at(offset + i) & 0xC0) != 0x80) return (1);
			return (length);
		}

	#pragma endregion

	#pragma region "Paste"

		// Lo que va entre ESC[200~ y ESC[201~ es texto pegado. Se lee entero aunque lleguen señales
		static t_key_status read_paste(t_key *key) {
			static const char	end[] = "\033[201~";
			size_t				end_len = sizeof(end) - 1;
			size_t				capacity = 1024;
			size_t				len = 0;
			char *text = static_cast<char *>(malloc(capacity));

			if (!text) return (KEY_EOF);
			while (1) {
				// Si el terminal se cierra a mitad del pegado, se queda lo que haya llegado
				int complete = ensure(end_len, -1);
				if (!complete && !queued()) break;

				if (complete && queue_at(0) == '\033') {
					size_t matched = 0;
					while (matched < end_len && queue_at(matched) == (unsigned char)end[matched]) matched++;
					if (matched == end_len) {
						consume(end_len);
						break;
					}
				}

				if (len + 1 >= capacity) {
					char *grown = static_cast<char *>(realloc(text, capacity * 2));
					if (!grown) break;
					text = grown;
					capacity *= 2;
				}
				// Un NUL cortaría la línea, que es una cadena de C: no se inserta
				if (queue_at(0)) text[len++] = queue_at(0);
				consume(1);
			}

			text[len] = '\0';
			key->len = 0;
			key->paste = text;
			key->paste_len = len;
			return (KEY_OK);
		}

	#pragma endregion

	#pragma region "Escape"

		// ESC[...final, ESC O letra, ESC solo o, con meta, ESC y otra tecla
		static t_key_status read_escape(t_key *key, int meta) {
			// En emacs, ESC es prefijo de Meta y espera a la siguiente tecla, salvo que llegue una señal
			if (meta) {
				while (queued() < 2) {
					t_fill result = fill(-1, 1);
					if (result == FILL_END || result == FILL_SIGNAL) return (take(key, 1));
				}
			}
			else if (!ensure(2, ESCAPE_TIMEOUT)) return (take(key, 1));

			// Ctrl+C interrumpe siempre, como en bash, donde llega como señal: no se une al ESC
			unsigned char next = queue_at(1);
			if (next == CTRL_C) return (take(key, 1));
			if (next == '[') {
				size_t length = 2;
				while (length < sizeof(key->bytes) - 1) {
					if (!ensure(length + 1, SEQUENCE_TIMEOUT)) break;
					unsigned char c = queue_at(length);
					if (c < 0x20 || c > 0x7E) break;
					length++;
					if (c >= 0x40) break;
				}
				if (length == 6 && !memcmp(g_queue.value + g_queue.start, "\033[200~", 6)) {
					consume(6);
					return (read_paste(key));
				}
				return (take(key, length));
			}
			// La letra final de ESC O va de @ a ~. Otra cosa, como un Ctrl+C, ya es la tecla siguiente
			if (next == 'O') {
				if (!ensure(3, SEQUENCE_TIMEOUT)) return (take(key, 2));
				if (queue_at(2) < 0x40 || queue_at(2) > 0x7E) return (take(key, 2));
				return (take(key, 3));
			}

			// En vi, ESC y una tecla escrita deprisa siguen siendo dos teclas
			if (!meta) return (take(key, 1));
			return (take(key, 1 + utf8_length(1)));
		}

	#pragma endregion

	#pragma region "Normalize"

		// Inicio, Fin y las flechas llegan de forma distinta según el terminal y su modo: ESC O H
		// con el teclado en modo aplicación, ESC[1~ en tmux, screen y la consola de Linux, ESC[7~
		// en rxvt. Todas se convierten en la forma de xterm, ESC[H, ESC[F y ESC[A a ESC[D, que es
		// la que reconocen los modos. También las de khome y kend del terminfo del terminal
		static void normalize(t_key *key) {
			static const char *const	aliases[][2] = {
				{ "\033OH", "\033[H" }, { "\033[1~", "\033[H" }, { "\033[7~", "\033[H" },
				{ "\033OF", "\033[F" }, { "\033[4~", "\033[F" }, { "\033[8~", "\033[F" },
				{ "\033OA", "\033[A" }, { "\033OB", "\033[B" }, { "\033OC", "\033[C" }, { "\033OD", "\033[D" },
				{ NULL, NULL }
			};
			const char	*home = terminfo_string(TI_KEY_HOME);
			const char	*end = terminfo_string(TI_KEY_END);
			const char	*canonical = NULL;

			key->bytes[key->len] = '\0';
			for (size_t i = 0; aliases[i][0] && !canonical; ++i)
				if (!strcmp((const char *)key->bytes, aliases[i][0])) canonical = aliases[i][1];
			if (!canonical && home && *home && !strcmp((const char *)key->bytes, home))	canonical = "\033[H";
			if (!canonical && end && *end && !strcmp((const char *)key->bytes, end))	canonical = "\033[F";
			if (!canonical) return;

			key->len = strlen(canonical);
			memcpy(key->bytes, canonical, key->len + 1);
		}

	#pragma endregion

	#pragma region "Deadline"

		// Arma el plazo de TMOUT, en segundos desde ahora, o lo quita con 0 o menos
		void key_deadline_set(int seconds) {
			g_deadline_set = 0;
			if (seconds <= 0) return;
			clock_gettime(CLOCK_MONOTONIC, &g_deadline);
			g_deadline.tv_sec += seconds;
			g_deadline_set = 1;
		}

		// Los ms que faltan para el plazo: -1 sin plazo y 0 si ya ha vencido
		int key_deadline_remaining(void) {
			if (!g_deadline_set) return (-1);

			struct timespec now;
			clock_gettime(CLOCK_MONOTONIC, &now);
			long long left = (long long)(g_deadline.tv_sec - now.tv_sec) * 1000 + (g_deadline.tv_nsec - now.tv_nsec) / 1000000;
			if (left <= 0) return (0);
			if (left > INT_MAX) return (INT_MAX);
			return ((int)left);
		}

	#pragma endregion

	#pragma region "Read"

		// Devuelve la siguiente tecla. Mientras se espera, una señal pendiente corta la espera.
		// Ctrl+Espacio (Ctrl+@) da una tecla NUL: pone la marca en emacs y en lo demás se descarta
		t_key_status key_read(t_key *key, int meta) {
			memset(key, 0, sizeof(*key));

			// Una interrupción marcada, como Ctrl+C en una pregunta, va antes que lo que haya en la cola
			if (terminal.pending_interrupt) {
				terminal.pending_interrupt = 0;
				return (KEY_INTERRUPT);
			}

			while (1) {
				if (queued()) break;

				// Con TMOUT, al vencer el plazo; y hasta que se quite, cada lectura lo repite
				int timeout = key_deadline_remaining();
				if (!timeout) return (KEY_TIMEOUT);

				t_fill result = fill(timeout, 1);
				if (result == FILL_TIMEOUT) continue;
				if (result == FILL_END) return (KEY_EOF);
				// SIGHUP: el terminal se ha cerrado y la línea se da por terminada
				if (result == FILL_SIGNAL && terminal.pending_hangup) return (KEY_EOF);
				if (result == FILL_SIGNAL) {
					if (terminal.pending_interrupt) {
						terminal.pending_interrupt = 0;
						return (KEY_INTERRUPT);
					}
					if (terminal.pending_resize) {
						terminal.pending_resize = 0;
						return (KEY_RESIZE);
					}
					if (terminal.pending_child) {
						terminal.pending_child = 0;
						if (editor.notify) return (KEY_CHILD);
					}
				}
			}

			if (queue_at(0) == '\033') {
				t_key_status status = read_escape(key, meta);
				if (status == KEY_OK && !key->paste) normalize(key);
				return (status);
			}
			return (take(key, utf8_length(0)));
		}

	#pragma endregion

#pragma endregion

#pragma region "Resize"

	// Espera a que el tamaño del terminal deje de cambiar: RESIZE_QUIET ms sin otro SIGWINCH.
	// Al arrastrar el borde de la ventana llegan muchos seguidos, y repintar en cada uno deja
	// restos en los terminales que recolocan el texto. Lo que se escriba mientras se queda en el
	// terminal, y un SIGINT o un SIGHUP cortan la espera y quedan pendientes para key_read
	void key_settle_resize(void) {
		sigset_t		blocked, previous;
		struct timespec	limit;

		sigemptyset(&blocked);
		sigaddset(&blocked, SIGINT);
		sigaddset(&blocked, SIGWINCH);
		while (1) {
			sigprocmask(SIG_BLOCK, &blocked, &previous);
			terminal.pending_resize = 0;
			if (terminal.pending_interrupt || terminal.pending_hangup) {
				sigprocmask(SIG_SETMASK, &previous, NULL);
				return;
			}
			limit.tv_sec = RESIZE_QUIET / 1000;
			limit.tv_nsec = (long)(RESIZE_QUIET % 1000) * 1000000L;
			int result = pselect(0, NULL, NULL, NULL, &limit, &previous);
			sigprocmask(SIG_SETMASK, &previous, NULL);
			// Otra señal, como SIGCHLD, vuelve a empezar la espera
			if (!result) return;
		}
	}

#pragma endregion

#pragma region "Cursor Position"

	#pragma region "Find"

		static int digits(size_t *index, size_t *value) {
			size_t start = *index;

			*value = 0;
			while (*index < queued() && queue_at(*index) >= '0' && queue_at(*index) <= '9') {
				*value = *value * 10 + (queue_at(*index) - '0');
				(*index)++;
			}
			return (*index > start);
		}

		// Busca en la cola la respuesta ESC[fila;columnaR y la quita, dejando el resto como estaba
		static int find_report(size_t *row, size_t *column) {
			for (size_t start = 0; start + 1 < queued(); ++start) {
				if (queue_at(start) != '\033' || queue_at(start + 1) != '[') continue;

				size_t index = start + 2;
				if (!digits(&index, row) || index >= queued() || queue_at(index) != ';') continue;
				index++;
				if (!digits(&index, column) || index >= queued() || queue_at(index) != 'R') continue;
				index++;

				memmove(g_queue.value + g_queue.start + start, g_queue.value + g_queue.start + index, queued() - index);
				g_queue.len -= index - start;
				return (1);
			}
			return (0);
		}

	#pragma endregion

	#pragma region "Elapsed"

		static long elapsed_ms(const struct timespec *since) {
			struct timespec now;

			clock_gettime(CLOCK_MONOTONIC, &now);
			return ((now.tv_sec - since->tv_sec) * 1000 + (now.tv_nsec - since->tv_nsec) / 1000000);
		}

	#pragma endregion

	#pragma region "Query"

		// Pregunta al terminal la posición del cursor, contando desde 0. Lo que el usuario haya
		// escrito antes de la respuesta se queda en la cola. Devuelve 0 si no responde a tiempo
		int key_cursor_position(size_t *row, size_t *column) {
			static const char	query[] = "\033[6n";
			struct timespec		start;
			size_t				done = 0;

			while (done < sizeof(query) - 1) {
				ssize_t written = write(STDOUT_FILENO, query + done, sizeof(query) - 1 - done);
				if (written < 0 && errno == EINTR) continue;
				if (written <= 0) return (0);
				done += written;
			}

			clock_gettime(CLOCK_MONOTONIC, &start);
			while (!find_report(row, column)) {
				long remaining = REPORT_TIMEOUT - elapsed_ms(&start);
				if (remaining <= 0) return (0);
				t_fill result = fill((int)remaining, 0);
				if (result == FILL_END) return (0);
			}

			if (*row) (*row)--;
			if (*column) (*column)--;
			return (1);
		}

	#pragma endregion

#pragma endregion

#pragma region "Free"

	// Libera la cola de teclas, que dura toda la sesión. Se llama al salir del shell
	void key_free(void) {
		free(g_queue.value);
		g_queue = t_queue{};
	}

#pragma endregion
