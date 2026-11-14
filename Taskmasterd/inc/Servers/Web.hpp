#pragma once

#pragma region "Includes"

	#include <cstddef>															// size_t

#pragma endregion

#pragma region "Web"

	// The page is web/index.html: the Makefile turns it into build/gen/Web.cpp
	namespace Web {

		extern const char	index_html[];
		extern const size_t	index_size;

	}

#pragma endregion
