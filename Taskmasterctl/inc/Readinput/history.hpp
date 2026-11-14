#pragma once

#pragma region "Includes"

	#include <cstddef>															// size_t
	#include <ctime>															// time_t

#pragma endregion

#pragma region "Variables"

	#pragma region "Structures"

		typedef struct s_HIST_ENTRY {
			char	*line;
			time_t	timestamp;
			size_t	length;
		} HIST_ENTRY;

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	//	---------- SEARCH ----------
	int			history_search();
	void		history_search_redisplay();
	//	----------- FILE -----------
	void		history_initialize(const char *filename, size_t max_size);
	int			history_save();
	//	----------- ADD ------------
	int			history_add(char *line, int force);
	//	---------- CLEAR -----------
	void		history_clear();
	void		history_free();
	//	---------- GET -------------
	HIST_ENTRY	*history_entry_position(size_t pos);
	size_t		history_position();
	size_t		history_length();
	//	--------- NAVIGATE ---------
	char		*history_prev();
	char		*history_next();
	void		history_set_pos(size_t pos);
	void		history_set_pos_last();
	//	---------- PRINT -----------
	void		history_print(size_t count);

#pragma endregion
