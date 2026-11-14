#pragma once

#pragma region "Includes"

	#include <cstddef>

#pragma endregion

#pragma region "Methods"

	// Pintado de la línea en edición. Los modos solo cambian el buffer y piden un repintado:
	// cada tecla acaba en un único write() con lo que ha cambiado desde el último pintado
	void	display_start(const char *prompt);
	void	display_set_prompt(const char *prompt);
	void	display_draw(const char *prompt, const char *text, size_t text_len, size_t cursor);
	void	display_refresh(void);
	void	display_finish(const char *tail);
	void	display_resize(void);
	void	display_paste_mode(int enable);
	void	display_write(const char *text, size_t len);
	void	display_restart(void);
	void	display_clear_screen(void);
	void	display_beep(void);
	void	display_flush(void);
	void	display_free(void);

	// Anchos
	size_t	display_char_width(const char *value, size_t len, size_t *bytes);

#pragma endregion
