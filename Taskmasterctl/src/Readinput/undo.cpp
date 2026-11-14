#pragma region "Includes"

	#include "Readinput/terminal.hpp"
	#include "Readinput/display.hpp"
	#include "Readinput/readinput.hpp"
	#include "Readinput/termcaps.hpp"
	#include <cstdlib>														// malloc(), free()
	#include <cstring>														// memcpy(), strlen(), strdup()
	#include <cctype>														// isspace(), isalnum()
	#include <unistd.h>														// write(), read()

#pragma endregion

// Cada paso de deshacer es una copia del buffer de antes del cambio. Los caracteres escritos
// seguidos en el mismo punto son un solo paso, como en readline. En vi, todo lo que se hace en
// el modo inserción, desde que se entra hasta ESC, es un solo paso.

#pragma region "Variables"

	typedef struct s_undo {
		char			*value;
		size_t			size, position, length;
		struct s_undo	*next;
	} t_undo;

	static t_undo	*stack;

	// La racha de inserción en curso: posición y longitud del buffer en la última inserción
	static int		inserting;
	static size_t	insert_position;
	static size_t	insert_length;

	// Grupo de vi: mientras está abierto no se guarda nada más
	static int		group_open;
	static int		group_saved;

#pragma endregion

#pragma region "Push"

	#pragma region "Save"

		// Guarda el buffer, salvo que sea igual que el último paso. Devuelve 1 si lo ha guardado
		static int save(void) {
			if (stack && stack->length == buffer.length && !memcmp(stack->value, buffer.value, buffer.length)) return (0);

			t_undo *entry_new = static_cast<t_undo *>(malloc(sizeof(t_undo)));
			if (!entry_new) return (0);
			entry_new->value = static_cast<char *>(malloc(buffer.size));
			if (!entry_new->value) {
				free(entry_new);
				return (0);
			}

			entry_new->size = buffer.size;
			entry_new->length = buffer.length;
			entry_new->position = buffer.position;
			memcpy(entry_new->value, buffer.value, buffer.size);
			entry_new->next = stack;
			stack = entry_new;
			return (1);
		}

	#pragma endregion

	#pragma region "Push"

		// Se llama antes de cada cambio. Una inserción que sigue a la anterior, justo donde acabó
		// y sin nada en medio, forma parte del mismo paso
		void undo_push(int insertion) {
			if (group_open || !buffer.value) return;

			int continues = (insertion && inserting
				&& buffer.position > insert_position && buffer.length >= insert_length
				&& buffer.position - insert_position == buffer.length - insert_length);

			inserting = insertion;
			insert_position = buffer.position;
			insert_length = buffer.length;
			if (!continues) save();
		}

	#pragma endregion

	#pragma region "Group"

		// vi: al entrar en el modo inserción se guarda el buffer y se abre el grupo
		void undo_group_begin(void) {
			if (group_open || !buffer.value) return;

			group_saved = save();
			group_open = 1;
			inserting = 0;
		}

		// Al volver al modo comando. Si no ha cambiado nada, el paso guardado sobra
		void undo_group_end(void) {
			if (!group_open) return;

			group_open = 0;
			inserting = 0;
			if (group_saved && stack && stack->length == buffer.length && !memcmp(stack->value, buffer.value, buffer.length)) {
				t_undo *top = stack;
				stack = top->next;
				free(top->value);
				free(top);
			}
			group_saved = 0;
		}

	#pragma endregion

#pragma endregion

#pragma region "Undo"

	void undo_pop() {
		undo_group_end();
		inserting = 0;
		if (!stack) { display_beep(); return; }

		t_undo *top = stack;
		char *value = static_cast<char *>(malloc(top->size));
		if (!value) return;

		free(buffer.value);
		memcpy(value, top->value, top->size);
		buffer.value = value;
		buffer.size = top->size;
		buffer.length = top->length;
		buffer.position = top->position;

		stack = top->next;
		free(top->value);
		free(top);
	}

#pragma endregion

#pragma region "Undo All"

	void undo_all() {
		undo_group_end();
		while (stack && stack->next) {
			t_undo *tmp = stack;
			stack = stack->next;
			free(tmp->value);
			free(tmp);
		}
		undo_pop();
	}

#pragma endregion

#pragma region "Clear"

	void undo_clear() {
		while (stack) {
			t_undo *tmp = stack;
			stack = stack->next;
			free(tmp->value);
			free(tmp);
		}
		inserting = 0;
		group_open = 0;
		group_saved = 0;
	}

#pragma endregion
