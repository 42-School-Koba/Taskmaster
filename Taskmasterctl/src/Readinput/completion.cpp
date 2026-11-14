#pragma region "Includes"

	#include "Readinput/terminal.hpp"
	#include "Readinput/completion.hpp"
	#include "Readinput/display.hpp"
	#include "Readinput/keys.hpp"
	#include "Readinput/readinput.hpp"

	#include <cstdio>															// snprintf()
	#include <cstdlib>															// free()
	#include <cstring>															// strdup(), strcmp(), strlen()
	#include <algorithm>														// std::sort(), std::unique()

#pragma endregion

// Tab, como en readline y en 42sh: con una sola opción se completa entera; con varias se
// escribe lo que tienen en común, y si eso no añade nada, suena el aviso. El segundo Tab seguido
// las lista en columnas. Las opciones las da taskmasterctl (órdenes, programas, procesos...).

#pragma region "Variables"

	// Fuera de comillas se escapan con \ al insertarlas
	#define SPECIAL_CHARS	" \t\n\\\"'"

	// Cuántas opciones se listan sin preguntar antes, como completion-query-items
	#define QUERY_ITEMS		100

	static t_completion_provider	g_provider;

	// El buffer tras el último Tab que no ha completado del todo
	static char						*g_tab_line;
	static size_t					g_tab_position;

#pragma endregion

#pragma region "Provider"

	void autocomplete_set_provider(t_completion_provider provider) {
		g_provider = provider;
	}

#pragma endregion

#pragma region "Repeated Tab"

	static void forget_tab(void) {
		free(g_tab_line);
		g_tab_line = NULL;
	}

	// Cualquier otra tecla entre dos Tab hace que el segundo no liste, como en readline
	void autocomplete_forget(void) {
		forget_tab();
	}

	static void remember_tab(void) {
		forget_tab();
		g_tab_line = strdup(buffer.value);
		g_tab_position = buffer.position;
	}

	// La tecla anterior fue un Tab que no completó del todo, y el buffer está igual
	static int repeated_tab(void) {
		return (g_tab_line && g_tab_position == buffer.position && !strcmp(g_tab_line, buffer.value));
	}

#pragma endregion

#pragma region "Words"

	#pragma region "Split"

		// Parte la línea en palabras como lo hará taskmasterctl: espacios fuera de comillas, '...'
		// tal cual, "..." con \ para " y \, y \ fuera de comillas para el carácter siguiente
		std::vector<std::string> completion_split(const std::string& line, bool *open_quote) {
			std::vector<std::string>	words;
			std::string					word;
			bool						in_word = false;
			char						quote = 0;

			for (size_t i = 0; i < line.size(); ++i) {
				char c = line[i];

				if (quote == '\'') {
					if (c == '\'')	quote = 0;
					else			word += c;
					continue;
				}
				if (quote == '"') {
					if (c == '"')												quote = 0;
					else if (c == '\\' && i + 1 < line.size() && (line[i + 1] == '"' || line[i + 1] == '\\')) word += line[++i];
					else														word += c;
					continue;
				}

				if (c == ' ' || c == '\t') {
					if (in_word) { words.push_back(word); word.clear(); in_word = false; }
					continue;
				}

				in_word = true;
				if		(c == '\'' || c == '"')			quote = c;
				else if	(c == '\\' && i + 1 < line.size())	word += line[++i];
				else									word += c;
			}

			if (in_word || quote) words.push_back(word);
			if (open_quote) *open_quote = (quote != 0);

			return (words);
		}

	#pragma endregion

	#pragma region "Quote"

		// La palabra lista para escribirla en la línea: los caracteres especiales con \ delante
		std::string completion_quote(const std::string& word) {
			std::string result;

			for (char c : word) {
				if (strchr(SPECIAL_CHARS, c)) result += '\\';
				result += c;
			}

			return (result);
		}

	#pragma endregion

	#pragma region "Word Start"

		// Dónde empieza en el buffer la palabra que acaba en el cursor (tras el último espacio sin comillas)
		static size_t word_start(void) {
			size_t	start = 0;
			char	quote = 0;

			for (size_t i = 0; i < buffer.position; ++i) {
				char c = buffer.value[i];

				if (quote == '\'')	{ if (c == '\'') quote = 0; continue; }
				if (quote == '"')	{ if (c == '"') quote = 0; else if (c == '\\' && i + 1 < buffer.position) i++; continue; }

				if		(c == ' ' || c == '\t')			start = i + 1;
				else if	(c == '\'' || c == '"')			quote = c;
				else if	(c == '\\' && i + 1 < buffer.position)	i++;
			}

			return (start);
		}

	#pragma endregion

#pragma endregion

#pragma region "Insert"

	// Cambia lo que va de start al cursor por text, como un paso de deshacer
	static void replace_text(size_t start, const std::string& text) {
		undo_push(0);
		buffer_remove(start, buffer.position);
		buffer.position = start;
		if (buffer_insert(buffer.position, text.c_str(), text.size())) buffer.position += text.size();
	}

#pragma endregion

#pragma region "Common Prefix"

	// Bytes que comparten todas las opciones, sin cortar un carácter UTF-8
	static size_t common_prefix(const std::vector<std::string>& matches) {
		size_t len = matches[0].size();

		for (size_t i = 1; i < matches.size(); ++i) {
			size_t same = 0;
			while (same < len && same < matches[i].size() && matches[i][same] == matches[0][same]) same++;
			len = same;
		}
		while (len && len < matches[0].size() && (matches[0][len] & 0xC0) == 0x80) len--;

		return (len);
	}

#pragma endregion

#pragma region "List"

	#pragma region "Width"

		// Columnas que ocupa el texto en el terminal
		static size_t text_width(const std::string& text) {
			const char	*value = text.c_str();
			size_t		len = text.size();
			size_t		width = 0;

			while (len) {
				size_t bytes;
				width += display_char_width(value, len, &bytes);
				value += bytes;
				len -= bytes;
			}

			return (width);
		}

	#pragma endregion

	#pragma region "Format"

		// Las opciones en columnas, de arriba abajo y de izquierda a derecha, como readline:
		// cada columna mide lo que la más ancha más 2
		static std::string format_matches(const std::vector<std::string>& matches) {
			std::string	out;
			size_t		widest = 0;

			for (const auto& match : matches) widest = std::max(widest, text_width(match));

			size_t column_width = widest + 2;
			size_t columns = terminal.cols / column_width;
			if (!columns) columns = 1;
			size_t rows = (matches.size() + columns - 1) / columns;

			for (size_t row = 0; row < rows; ++row) {
				for (size_t column = 0; column < columns; ++column) {
					size_t index = row + column * rows;
					if (index >= matches.size()) break;

					out += matches[index];

					// La última de la fila no se rellena
					if (index + rows < matches.size() && column + 1 < columns)
						for (size_t pad = text_width(matches[index]); pad < column_width; ++pad) out += ' ';
				}
				out += "\r\n";
			}

			return (out);
		}

	#pragma endregion

	#pragma region "Ask"

		// Con muchas opciones se pregunta antes de listarlas. y, Y o espacio dicen que sí
		static int ask_display(size_t count) {
			char question[96];

			snprintf(question, sizeof(question), "Display all %zu possibilities? (y or n)", count);
			display_write(question, strlen(question));

			while (1) {
				t_key			key;
				t_key_status	status = key_read(&key, 0);

				free(key.paste);
				if (status == KEY_RESIZE)		terminal.pending_resize = 1;
				if (status == KEY_INTERRUPT)	terminal.pending_interrupt = 1;
				if (status != KEY_OK) return (0);
				if (key.len != 1) continue;

				// Ctrl+C no solo dice que no: como en bash, corta también la línea
				unsigned char c = key.bytes[0];
				if (c == 3)								terminal.pending_interrupt = 1;
				if (c == 'y' || c == 'Y' || c == ' ')	return (1);
				if (c == 'n' || c == 'N' || c == 127 || c == 3 || c == 7 || c == 27) return (0);
				display_beep();
				display_write("", 0);
			}
		}

	#pragma endregion

	#pragma region "Show"

		// Lista las opciones debajo de la línea y vuelve a empezarla debajo del listado
		static void show_matches(const std::vector<std::string>& matches) {
			display_finish("");

			int show = 1;
			if (matches.size() > QUERY_ITEMS) {
				show = ask_display(matches.size());
				display_write("\r\n", 2);
			}
			if (show) {
				std::string list = format_matches(matches);
				display_write(list.c_str(), list.size());
			}
			display_restart();
		}

	#pragma endregion

#pragma endregion

#pragma region "AutoComplete"							("Tab")

	void autocomplete(void) {
		if (!buffer.value) return;
		if (!g_provider) { display_beep(); return; }

		int		repeated = repeated_tab();
		size_t	start = word_start();

		bool						open_quote = false;
		std::string					before(buffer.value, buffer.position);
		std::vector<std::string>	words = completion_split(before, &open_quote);
		if (start == buffer.position) words.push_back("");							// The cursor is after a space: a new word

		const std::string&			prefix = words.back();
		std::vector<std::string>	matches;
		for (const auto& option : g_provider(words))
			if (option.compare(0, prefix.size(), prefix) == 0) matches.push_back(option);

		std::sort(matches.begin(), matches.end());
		matches.erase(std::unique(matches.begin(), matches.end()), matches.end());

		if (matches.empty()) {
			display_beep();
			forget_tab();
		} else if (matches.size() == 1) {
			// Entera, con un espacio detrás
			replace_text(start, completion_quote(matches[0]) + " ");
			forget_tab();
		} else {
			size_t common = common_prefix(matches);
			if (common > prefix.size())	replace_text(start, completion_quote(matches[0].substr(0, common)));
			else if (repeated)			show_matches(matches);
			else						display_beep();
			remember_tab();
		}
	}

#pragma endregion
