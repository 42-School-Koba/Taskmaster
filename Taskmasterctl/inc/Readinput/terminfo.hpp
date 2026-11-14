#pragma once

#pragma region "Variables"

	#pragma region "Enumerators"

		// Las capacidades que usa el editor, con su posición en el fichero compilado de terminfo
		// (el orden estándar de term.h)
		typedef enum e_terminfo_flag {
			TI_AUTO_MARGIN			= 1,		// am
			TI_EAT_NEWLINE			= 4			// xenl (xn en termcap)
		} t_terminfo_flag;

		typedef enum e_terminfo_number {
			TI_COLUMNS				= 0,		// cols (co)
			TI_LINES				= 2			// lines (li)
		} t_terminfo_number;

		typedef enum e_terminfo_string {
			TI_BELL					= 1,		// bel (bl)
			TI_CARRIAGE_RETURN		= 2,		// cr
			TI_CLEAR_SCREEN			= 5,		// clear (cl)
			TI_CLEAR_LINE			= 6,		// el (ce)
			TI_CLEAR_END			= 7,		// ed (cd)
			TI_CURSOR_DOWN			= 11,		// cud1 (do)
			TI_CURSOR_LEFT			= 14,		// cub1 (le)
			TI_CURSOR_RIGHT			= 17,		// cuf1 (nd)
			TI_CURSOR_UP			= 19,		// cuu1 (up)
			TI_KEY_HOME				= 76,		// khome (kh)
			TI_PARM_DOWN			= 107,		// cud (DO)
			TI_PARM_LEFT			= 111,		// cub (LE)
			TI_PARM_RIGHT			= 112,		// cuf (RI)
			TI_PARM_UP				= 114,		// cuu (UP)
			TI_KEY_END				= 164,		// kend (@7)
			TI_CURSOR_REPORT		= 294		// u7
		} t_terminfo_string;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	int			terminfo_load(const char *name);
	int			terminfo_flag(t_terminfo_flag flag);
	int			terminfo_number(t_terminfo_number number);
	const char	*terminfo_string(t_terminfo_string string);
	const char	*terminfo_param(const char *capability, int value);

#pragma endregion
