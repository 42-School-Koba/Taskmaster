#pragma once

#pragma region "Includes"

	#include <string>															// std::string
	#include <vector>															// std::vector

#pragma endregion

#pragma region "Variables"

	#pragma region "Types"

		// Da todas las opciones para la palabra que se completa: words son las palabras de la línea
		// hasta el cursor, ya sin comillas, y la última es la que se completa (puede estar vacía).
		// El autocompletado se queda con las que empiezan por ella
		typedef std::vector<std::string> (*t_completion_provider)(const std::vector<std::string>& words);

	#pragma endregion

#pragma endregion

#pragma region "Methods"

	void		autocomplete_set_provider(t_completion_provider provider);
	void		autocomplete(void);
	void		autocomplete_forget(void);

	// Palabras de una línea con comillas y \ (las mismas reglas que el autocompletado)
	std::vector<std::string>	completion_split(const std::string& line, bool *open_quote = nullptr);
	std::string					completion_quote(const std::string& word);

#pragma endregion
