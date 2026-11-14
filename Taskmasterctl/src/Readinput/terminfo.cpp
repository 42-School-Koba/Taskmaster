#pragma region "Includes"

	#include "Readinput/terminal.hpp"
	#include "Readinput/terminfo.hpp"

	#include <cerrno>
	#include <fcntl.h>
	#include <cstdio>
	#include <cstdlib>
	#include <cstring>
	#include <sys/stat.h>
	#include <unistd.h>
	#include <cctype>														// isspace(), isalnum()

#pragma endregion

#pragma region "Information"

	// Lector propio de terminfo, en lugar de la librería termcap: libtinfo guarda en memoria
	// cachés que no se pueden liberar (al menos 4 bloques alcanzables al salir, 25 sin
	// del_curterm), y la hoja de evaluación pasa valgrind con --show-leak-kinds=all.
	//
	// El fichero compilado (term(5)) tiene una cabecera de seis enteros de 16 bits en little
	// endian: el número mágico (0432 con números de 16 bits, 01036 con números de 32), el tamaño
	// de los nombres, cuántos booleanos, cuántos números, cuántas cadenas y el tamaño de la tabla
	// de cadenas. Siguen los nombres, un byte por booleano (con un relleno para alinear a 2), los
	// números, un desplazamiento de 16 bits por cadena (negativo si no la tiene) y la tabla. La
	// sección extendida del final no se usa.
	//
	// Todo vive en un búfer estático: no se reserva memoria, así que no queda nada al salir.

	#define TERMINFO_MAX		32768		// el tamaño máximo de una entrada compilada
	#define MAGIC_LEGACY		0432
	#define MAGIC_EXTENDED		01036

	typedef struct s_terminfo {
		unsigned char	data[TERMINFO_MAX];
		size_t			size;
		int				number_size;
		size_t			bool_count;
		size_t			bools;				// desplazamientos dentro de data
		size_t			num_count;
		size_t			nums;
		size_t			str_count;
		size_t			offsets;
		size_t			table;
		size_t			table_size;
		int				loaded;
	} t_terminfo;

	static t_terminfo	g_terminfo;

#pragma endregion

#pragma region "Read"

	static int read_short(size_t at) {
		const unsigned char *bytes = g_terminfo.data + at;

		return ((short)(bytes[0] | (bytes[1] << 8)));
	}

	static int read_int(size_t at) {
		const unsigned char *bytes = g_terminfo.data + at;

		return ((int)((unsigned int)bytes[0] | ((unsigned int)bytes[1] << 8) | ((unsigned int)bytes[2] << 16) | ((unsigned int)bytes[3] << 24)));
	}

	// Comprueba la cabecera y calcula dónde empieza cada sección
	static int parse(void) {
		t_terminfo *info = &g_terminfo;

		if (info->size < 12) return (1);
		int magic = read_short(0);
		if (magic == MAGIC_LEGACY)			info->number_size = 2;
		else if (magic == MAGIC_EXTENDED)	info->number_size = 4;
		else								return (1);

		int names_size = read_short(2), bool_count = read_short(4), num_count = read_short(6);
		int str_count = read_short(8), table_size = read_short(10);
		if (names_size < 0 || bool_count < 0 || num_count < 0 || str_count < 0 || table_size < 0) return (1);

		size_t at = 12 + (size_t)names_size;
		info->bools = at;
		info->bool_count = (size_t)bool_count;
		at += info->bool_count;
		if (at % 2) at++;
		info->nums = at;
		info->num_count = (size_t)num_count;
		at += info->num_count * (size_t)info->number_size;
		info->offsets = at;
		info->str_count = (size_t)str_count;
		at += info->str_count * 2;
		info->table = at;
		info->table_size = (size_t)table_size;

		return (at + info->table_size > info->size);
	}

	// Lee el fichero entero. Devuelve 0, o 1 si no existe o no es una entrada válida
	static int load_file(const char *path) {
		int fd = open(path, O_RDONLY | O_CLOEXEC);
		if (fd < 0) return (1);

		size_t size = 0;
		while (size < TERMINFO_MAX) {
			ssize_t bytes = read(fd, g_terminfo.data + size, TERMINFO_MAX - size);
			if (bytes < 0 && errno == EINTR) continue;
			if (bytes <= 0) break;
			size += (size_t)bytes;
		}
		close(fd);

		g_terminfo.size = size;
		return (parse());
	}

#pragma endregion

#pragma region "Search"

	static int directory_exists(const char *path) {
		struct stat info;

		return (!stat(path, &info) && S_ISDIR(info.st_mode));
	}

	// Busca la entrada en un directorio, en la subcarpeta de su primera letra (Linux) o de su
	// código en hexadecimal (macOS). Devuelve 0 si la carga, 1 si no está, y anota si el
	// directorio existe
	static int search_directory(const char *directory, size_t len, const char *name, int *database) {
		char path[4096];

		if (!len || len > 2048) return (1);
		snprintf(path, sizeof(path), "%.*s", (int)len, directory);
		if (!directory_exists(path)) return (1);
		*database = 1;

		snprintf(path, sizeof(path), "%.*s/%c/%s", (int)len, directory, name[0], name);
		if (!load_file(path)) return (0);
		snprintf(path, sizeof(path), "%.*s/%02x/%s", (int)len, directory, (unsigned char)name[0], name);

		return (load_file(path));
	}

	// Los directorios del sistema, los de ncurses en Linux y macOS
	static int search_system(const char *name, int *database) {
		static const char *directories[] = {"/etc/terminfo", "/lib/terminfo", "/usr/share/terminfo", "/usr/lib/terminfo", NULL};

		for (size_t i = 0; directories[i]; ++i) {
			if (!search_directory(directories[i], strlen(directories[i]), name, database)) return (0);
		}

		return (1);
	}

	// TERMINFO_DIRS: una lista separada por :, donde un elemento vacío son los del sistema
	static int search_list(const char *list, const char *name, int *database) {
		while (list) {
			const char	*colon = strchr(list, ':');
			size_t		len = (colon) ? (size_t)(colon - list) : strlen(list);

			if (!len && !search_system(name, database))					return (0);
			if (len && !search_directory(list, len, name, database))	return (0);
			list = (colon) ? colon + 1 : NULL;
		}

		return (1);
	}

#pragma endregion

#pragma region "Padding"

	// Quita los retardos de relleno ($<50>, $<2*/>) de cada cadena, en su sitio: son para tputs,
	// que espera ese tiempo, y escritos tal cual saldrían en pantalla
	static void strip_padding(void) {
		for (size_t index = 0; index < g_terminfo.str_count; ++index) {
			char *value = (char *)terminfo_string((t_terminfo_string)index);
			if (!value) continue;

			size_t kept = 0;
			for (size_t i = 0; value[i]; ++i) {
				if (value[i] == '$' && value[i + 1] == '<') {
					size_t end = i + 2;
					while (value[end] && strchr("0123456789.*/", value[end])) end++;
					if (value[end] == '>') {
						i = end;
						continue;
					}
				}
				value[kept++] = value[i];
			}
			value[kept] = '\0';
		}
	}

#pragma endregion

#pragma region "Load"

	// Como tgetent: 1 si encuentra el terminal, 0 si no está definido y -1 si no hay ninguna base
	// de datos. El orden es el de ncurses: $TERMINFO, ~/.terminfo, $TERMINFO_DIRS y el sistema
	int terminfo_load(const char *name) {
		int database = 0;

		g_terminfo.loaded = 0;
		if (!name || !*name || strchr(name, '/') || name[0] == '.' || strlen(name) > 255) return (0);

		const char	*terminfo = getenv("TERMINFO");
		const char	*home = getenv("HOME");
		const char	*dirs = getenv("TERMINFO_DIRS");
		char		user[4096];
		int			found = 0;

		if (terminfo && *terminfo) found = !search_directory(terminfo, strlen(terminfo), name, &database);
		if (!found && home && *home) {
			snprintf(user, sizeof(user), "%s/.terminfo", home);
			found = !search_directory(user, strlen(user), name, &database);
		}
		if (!found && dirs && *dirs)	found = !search_list(dirs, name, &database);
		if (!found)						found = !search_system(name, &database);

		g_terminfo.loaded = found;
		if (found) strip_padding();
		if (found) return (1);

		return ((database) ? 0 : -1);
	}

#pragma endregion

#pragma region "Capabilities"

	int terminfo_flag(t_terminfo_flag flag) {
		size_t index = (size_t)flag;

		if (!g_terminfo.loaded || index >= g_terminfo.bool_count) return (0);

		return (g_terminfo.data[g_terminfo.bools + index] == 1);
	}

	// -1 si el terminal no la tiene
	int terminfo_number(t_terminfo_number number) {
		size_t index = (size_t)number;

		if (!g_terminfo.loaded || index >= g_terminfo.num_count) return (-1);

		size_t	at = g_terminfo.nums + index * (size_t)g_terminfo.number_size;
		int		value = (g_terminfo.number_size == 4) ? read_int(at) : read_short(at);

		return ((value < 0) ? -1 : value);
	}

	// NULL si el terminal no la tiene. La cadena vive en el búfer hasta el próximo terminfo_load
	const char *terminfo_string(t_terminfo_string string) {
		size_t index = (size_t)string;

		if (!g_terminfo.loaded || index >= g_terminfo.str_count) return (NULL);

		int offset = read_short(g_terminfo.offsets + index * 2);
		if (offset < 0 || (size_t)offset >= g_terminfo.table_size) return (NULL);

		const char *value = (const char *)g_terminfo.data + g_terminfo.table + offset;
		if (!memchr(value, '\0', g_terminfo.table_size - (size_t)offset)) return (NULL);

		return (value);
	}

#pragma endregion

#pragma region "Param"

	// Una capacidad con un parámetro (cuu, cud, cuf y cub), como tparm con la parte del lenguaje
	// de terminfo que usan: %p1 a %p9, %d, %i, %%, %{número}, %+ %- %* %/ y los formatos de
	// printf como %2d o %03d. Con cualquier otra cosa devuelve NULL, y el que llama mueve el
	// cursor paso a paso. El resultado vive hasta la siguiente llamada
	const char *terminfo_param(const char *capability, int value) {
		static char	out[256];
		long		params[9] = {value, 0, 0, 0, 0, 0, 0, 0, 0};
		long		stack[16];
		int			depth = 0;
		size_t		len = 0;

		if (!capability) return (NULL);
		for (const char *c = capability; *c; ++c) {
			if (len + 32 >= sizeof(out)) return (NULL);
			if (*c != '%') {
				out[len++] = *c;
				continue;
			}

			++c;
			if (*c == '%')							out[len++] = '%';
			else if (*c == 'i')						{ params[0]++; params[1]++; }
			else if (*c == 'p' && c[1] >= '1' && c[1] <= '9') {
				if (depth >= 16) return (NULL);
				stack[depth++] = params[*++c - '1'];
			}
			else if (*c == '{') {
				char *end = NULL;
				if (depth >= 16) return (NULL);
				stack[depth++] = strtol(c + 1, &end, 10);
				if (!end || *end != '}') return (NULL);
				c = end;
			}
			else if (*c && strchr("+-*/", *c)) {
				if (depth < 2) return (NULL);
				long right = stack[--depth], left = stack[--depth];
				if (*c == '/' && !right) return (NULL);
				if (*c == '+')	stack[depth++] = left + right;
				if (*c == '-')	stack[depth++] = left - right;
				if (*c == '*')	stack[depth++] = left * right;
				if (*c == '/')	stack[depth++] = left / right;
			}
			else {
				// %[flags][ancho]d: el formato de printf
				char		format[16] = "%";
				size_t		format_len = 1;
				if (*c == ':') ++c;
				while (*c && strchr("-+# 0123456789.", *c) && format_len < 12) format[format_len++] = *c++;
				if (*c != 'd' || !depth) return (NULL);
				format[format_len++] = 'l';
				format[format_len++] = 'd';
				format[format_len] = '\0';
				int written = snprintf(out + len, sizeof(out) - len, format, stack[--depth]);
				if (written < 0 || (size_t)written >= sizeof(out) - len) return (NULL);
				len += (size_t)written;
			}
			if (!*c) return (NULL);
		}
		out[len] = '\0';

		return (out);
	}

#pragma endregion
