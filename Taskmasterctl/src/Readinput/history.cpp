#pragma region "Includes"

	#include "Readinput/history.hpp"

	#include <cstdio>															// snprintf()
	#include <cstdlib>															// malloc(), free()
	#include <cstring>															// strdup(), strlen(), strcmp()
	#include <cctype>															// isspace()
	#include <cerrno>															// errno
	#include <fcntl.h>															// open()
	#include <unistd.h>															// read(), write(), close(), rename()

#pragma endregion

// El historial de las órdenes de taskmasterctl. La navegación es la del historial de 42sh, que
// usan los modos emacs y vi y la búsqueda con Ctrl+R:
//	- history_prev() da la entrada anterior y se queda en la primera
//	- history_next() da la siguiente y NULL al pasar de la última
//	- history_set_pos_last() vuelve al final al empezar cada línea
// Las órdenes repetidas seguidas y las que empiezan por espacio no se guardan. El fichero
// (~/.taskmasterctl_history) se lee al empezar y se escribe al salir, con las últimas entradas.

#pragma region "Variables"

	#define DEFAULT_SIZE	1000

	static HIST_ENTRY	**history;
	static size_t		length;
	static size_t		capacity;
	static size_t		max_size = DEFAULT_SIZE;
	static size_t		position;
	static int			begining;
	static int			middle;
	static char			*hist_file;

#pragma endregion

#pragma region "Entries"

	#pragma region "Free"

		static void entry_free(HIST_ENTRY *entry) {
			if (!entry) return;
			free(entry->line);
			free(entry);
		}

	#pragma endregion

	#pragma region "Drop Oldest"

		static void drop_oldest() {
			if (!length) return;

			entry_free(history[0]);
			memmove(history, history + 1, (length - 1) * sizeof(HIST_ENTRY *));
			length--;
		}

	#pragma endregion

	#pragma region "Push"

		// Añade una copia de la línea al final. Devuelve 1 si no hay memoria
		static int push(const char *line, time_t timestamp) {
			if (!max_size) return (0);
			while (length >= max_size) drop_oldest();

			if (length + 1 > capacity) {
				size_t new_capacity = (capacity) ? capacity * 2 : 64;
				HIST_ENTRY **grown = static_cast<HIST_ENTRY **>(realloc(history, new_capacity * sizeof(HIST_ENTRY *)));
				if (!grown) return (1);
				history = grown;
				capacity = new_capacity;
			}

			HIST_ENTRY *entry = static_cast<HIST_ENTRY *>(malloc(sizeof(HIST_ENTRY)));
			if (!entry) return (1);
			entry->line = strdup(line);
			if (!entry->line) { free(entry); return (1); }
			entry->length = strlen(line);
			entry->timestamp = timestamp;

			history[length++] = entry;
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "File"

	#pragma region "Load"

		// Lee el fichero entero y añade cada línea. Las líneas vacías se saltan
		static void load(const char *filename) {
			int fd = open(filename, O_RDONLY | O_CLOEXEC);
			if (fd == -1) return;

			char	*content = NULL;
			size_t	content_len = 0, content_capacity = 0;
			char	block[4096];
			ssize_t	readed;

			while ((readed = read(fd, block, sizeof(block))) > 0 || (readed < 0 && errno == EINTR)) {
				if (readed < 0) continue;
				if (content_len + static_cast<size_t>(readed) + 1 > content_capacity) {
					size_t new_capacity = (content_capacity) ? content_capacity * 2 : 8192;
					while (content_len + static_cast<size_t>(readed) + 1 > new_capacity) new_capacity *= 2;
					char *grown = static_cast<char *>(realloc(content, new_capacity));
					if (!grown) break;
					content = grown;
					content_capacity = new_capacity;
				}
				memcpy(content + content_len, block, static_cast<size_t>(readed));
				content_len += static_cast<size_t>(readed);
			}
			close(fd);
			if (!content) return;
			content[content_len] = '\0';

			char *start = content;
			while (start < content + content_len) {
				char *end = strchr(start, '\n');
				if (end) *end = '\0';
				if (*start) push(start, 0);
				if (!end) break;
				start = end + 1;
			}
			free(content);
		}

	#pragma endregion

	#pragma region "Initialize"

		void history_initialize(const char *filename, size_t size) {
			max_size = size;
			free(hist_file);
			hist_file = (filename && *filename) ? strdup(filename) : NULL;
			if (hist_file) load(hist_file);
			history_set_pos_last();
		}

	#pragma endregion

	#pragma region "Save"

		// Escribe el historial en un fichero temporal y lo cambia por el bueno con rename, para
		// no dejar el fichero a medias si se corta. Devuelve 1 si no se ha podido
		int history_save() {
			if (!hist_file) return (0);

			char temp[4096];
			snprintf(temp, sizeof(temp), "%s.tmp.%d", hist_file, static_cast<int>(getpid()));

			int fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
			if (fd == -1) return (1);

			int failed = 0;
			for (size_t i = 0; i < length && !failed; ++i) {
				const char	*line = history[i]->line;
				size_t		len = history[i]->length;

				if (strchr(line, '\n')) continue;
				if (write(fd, line, len) != static_cast<ssize_t>(len) || write(fd, "\n", 1) != 1) failed = 1;
			}
			if (close(fd) == -1) failed = 1;

			if (failed || rename(temp, hist_file) == -1) {
				unlink(temp);
				return (1);
			}
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "Add"

	// Añade la línea al final. Sin force, las vacías, las que empiezan por espacio y las iguales
	// a la última no se guardan. Devuelve 1 si no hay memoria
	int history_add(char *line, int force) {
		if (!line) return (0);
		if (!force && (!*line || isspace(static_cast<unsigned char>(*line)))) return (0);
		if (!force && length && !strcmp(history[length - 1]->line, line)) { history_set_pos_last(); return (0); }

		int result = push(line, time(NULL));
		history_set_pos_last();
		return (result);
	}

#pragma endregion

#pragma region "Clear"

	void history_clear() {
		for (size_t i = 0; i < length; ++i) entry_free(history[i]);
		length = 0;
		history_set_pos_last();
	}

	// Libera todo al salir
	void history_free() {
		history_clear();
		free(history);
		free(hist_file);
		history = NULL;
		hist_file = NULL;
		capacity = 0;
	}

#pragma endregion

#pragma region "Get"

	HIST_ENTRY *history_entry_position(size_t pos) {
		return ((history && pos < length) ? history[pos] : NULL);
	}

	size_t history_position() {
		return (position);
	}

	size_t history_length() {
		return (length);
	}

#pragma endregion

#pragma region "Navigate"

	// La entrada anterior. Se queda en la primera, como en 42sh
	char *history_prev() {
		if (!history || !length) return (NULL);
		if (position == length) position = length - 1;
		if (begining) return (NULL);
		if (position > 0 && middle) position--;
		if (position == 0) begining = 1;
		middle = 1;
		return (history[position]->line);
	}

	// La entrada siguiente, o NULL al pasar de la última
	char *history_next() {
		if (!history || !length) return (NULL);
		if (position == length) position = length - 1;
		begining = 0; middle = 1;
		if (position >= length - 1) { middle = 0; return (NULL); }
		position++;
		return (history[position]->line);
	}

	void history_set_pos(size_t pos) {
		if (!length) { position = 0; return; }
		position = (pos < length) ? pos : length - 1;
	}

	void history_set_pos_last() {
		begining = middle = 0;
		position = (length) ? length - 1 : 0;
	}

#pragma endregion

#pragma region "Print"

	// Las últimas count entradas numeradas, como history en bash (0: todas)
	void history_print(size_t count) {
		size_t start = (count && count < length) ? length - count : 0;
		char number[32];

		for (size_t i = start; i < length; ++i) {
			int len = snprintf(number, sizeof(number), "%5zu  ", i + 1);
			ssize_t ignored = write(STDOUT_FILENO, number, static_cast<size_t>(len));
			ignored = write(STDOUT_FILENO, history[i]->line, history[i]->length);
			ignored = write(STDOUT_FILENO, "\n", 1);
			(void) ignored;
		}
	}

#pragma endregion
