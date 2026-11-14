#pragma once

#pragma region "Includes"

	#include <cstddef>

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		typedef enum e_key_status {
			KEY_OK,						// hay una tecla
			KEY_EOF,					// fin de la entrada o error al leer
			KEY_INTERRUPT,				// ha llegado SIGINT
			KEY_RESIZE,					// ha llegado SIGWINCH
			KEY_CHILD,					// un hijo ha cambiado de estado y set -b está activo
			KEY_TIMEOUT					// ha vencido el plazo de TMOUT
		} t_key_status;

	#pragma endregion

	#pragma region "Structures"

		// Una tecla completa: un carácter UTF-8, una secuencia de escape o un pegado.
		// Un pegado tiene len a 0 y el texto en paste, que libera quien lo recibe
		typedef struct s_key {
			unsigned char	bytes[32];
			size_t			len;
			char			*paste;
			size_t			paste_len;
		} t_key;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	// La entrada del terminal se lee por bloques en una cola que dura toda la sesión.
	// Con meta, ESC seguido de otra tecla es una sola tecla, como Alt+T en emacs
	t_key_status	key_read(t_key *key, int meta);
	void			key_deadline_set(int seconds);
	int				key_deadline_remaining(void);
	int				key_cursor_position(size_t *row, size_t *column);
	void			key_settle_resize(void);
	int				key_pending(void);
	void			key_free(void);

#pragma endregion
