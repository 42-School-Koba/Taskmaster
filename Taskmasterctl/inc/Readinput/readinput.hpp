#pragma once

#pragma region "Includes"

	#include "Readinput/keys.hpp"

	#include <cstddef>

#pragma endregion

#pragma region "Variables"

	#pragma region "Enumerators"

		enum e_input_mode {
			READLINE,
			VI
		};

	#pragma endregion

	#pragma region "Structures"

		typedef struct s_buffer {
			unsigned char	c;				// primer byte de la tecla
			t_key			key;			// la tecla completa
			char			*value;
			size_t			size, position, length;
			size_t			mark;			// la marca de emacs (Ctrl+Espacio), si mark_set
			int				mark_set;
			int				SHIFT, ALT, CTRL;
		} t_buffer;

	#pragma endregion

	extern t_buffer	buffer;
	extern char		*term_prompt;
	extern int		raw_mode;
	extern int		hist_searching;
	extern int		vi_mode;

#pragma endregion

#pragma region "Methods"

	//	--------- READINPUT --------
	void	disable_raw_mode();
	char	*readinput(char *prompt);
	char	*readinput_line(const char *prompt, const char *initial);
	void	readinput_reedit(char *line);
	int		buffer_swap_chars(void);
	int		buffer_insert(size_t position, const char *text, size_t len);
	void	buffer_remove(size_t start, size_t end);
	void	readinput_quote_next(void);
	void	readinput_free(void);

	//	---------- MODES -----------
	int		readline(void);
	int		vi(void);
	void	vi_free(void);
	int		dumb(void);

	//	------- AUTOCOMPLETE -------
	void	autocomplete(void);
	void	autocomplete_forget(void);

	//	-------- UNDO/REDO ---------
	void	undo_push(int insertion);
	void	undo_group_begin(void);
	void	undo_group_end(void);
	void	undo_pop();
	void	undo_all();
	void	undo_clear();

#pragma endregion
