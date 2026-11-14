#pragma once

#pragma region "Includes"

	#include <csignal>															// sig_atomic_t
	#include <cstddef>															// size_t
	#include <termios.h>														// struct termios

#pragma endregion

#pragma region "Variables"

	#pragma region "Structures"

		typedef struct s_terminal {
			struct termios	term;
			size_t			rows;
			size_t			cols;

			int				signal;
			int				input_closed;		// el terminal se ha cerrado: Ctrl+D no se puede ignorar
			int				timed_out;			// ha vencido el plazo esperando una orden

			// Las señales solo marcan estas variables. El editor las atiende entre tecla y tecla
			volatile sig_atomic_t	pending_interrupt;
			volatile sig_atomic_t	pending_resize;
			volatile sig_atomic_t	pending_hangup;		// SIGHUP: el terminal se ha cerrado
			volatile sig_atomic_t	pending_child;		// No se usa en taskmasterctl
		} t_terminal;

		// Lo que en 42sh eran opciones de la shell (set -o emacs, vi...)
		typedef struct s_editor {
			int				emacs;				// modo emacs (por defecto)
			int				vi;					// modo vi
			int				hide_ctrl_chars;	// no mostrar ^C al cortar la línea
			int				multiwidth_chars;	// aceptar caracteres de dos columnas
			int				system_clipboard;	// los cortes van también al portapapeles (OSC 52)
			int				notify;				// No se usa en taskmasterctl
		} t_editor;

	#pragma endregion

	extern t_terminal	terminal;
	extern t_editor		editor;

#pragma endregion

#pragma region "Methods"

	//	--------- SIGNALS ----------
	void	signals_set();
	void	signals_default();

#pragma endregion
