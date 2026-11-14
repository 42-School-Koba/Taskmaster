#pragma once

#pragma region "Includes"

	#include <cstddef>

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		// Hacia dónde crece un corte que sigue a otro: lo cortado hacia delante va al final de la
		// entrada y lo cortado hacia atrás, al principio. Los de vi nunca se juntan
		typedef enum e_kill_direction {
			KILL_FORWARD,
			KILL_BACKWARD,
			KILL_ALONE
		} t_kill_direction;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	void		kill_ring_next_key(void);
	int			kill_ring_cut(size_t start, size_t end, t_kill_direction direction);
	void		kill_ring_copy(size_t start, size_t end, t_kill_direction direction);
	const char	*kill_ring_top(void);
	int			kill_ring_yank(void);
	int			kill_ring_yank_pop(void);
	void		kill_ring_free(void);

#pragma endregion
