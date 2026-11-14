#pragma region "Includes"

	#include <iostream>
	#include <string>
	#include <stdlib.h>
	#include <cstring>


	#include "Readline/readinput.hpp"
	#include "Readline/History.hpp"
	#include "signals.hpp"

#pragma endregion

	History history;

#pragma region "Main"

	int main(int argc, char **argv) {
		(void) argc;
		(void) argv;

		int result = 0;

		
		std::cout << "Taskmaster Control Terminal (C++ Readline)" << std::endl;
		std::cout << "Type 'exit' to quit, 'history' to show command history" << std::endl;
		std::cout << "Use Ctrl+R for history search, Tab for completion" << std::endl;

		char *input;
		std::string new_input;

		while (true) {
			try {
				signals_set();
				char *prompt = strdup("taskmasterctl> ");
				input = readinput(prompt);
				if (!input) return (1);
				new_input = std::string(input);
				if (new_input.empty()) continue;
				
				history.add(input);

				// Simple command processing
				if (new_input == "exit" || new_input == "quit") {
					break;
				} else if (new_input == "history") {
					// "    Display the history list with line numbers\n"
					// "    An argument of [n] lists only the last [n] entries.\n\n"
					history.print(20, false);
				} else if (new_input == "history -c") {
					history.clear();
				} else if (new_input == "clear") {
					std::cout << "\033[2J\033[H" << std::flush;; // Clear screen
				} else {
					std::cout << "Unknown command: " << new_input << std::endl;
					std::cout << "Available commands: exit, quit, history, clear" << std::endl;
				}
			}
			catch (const std::exception& e) {
				std::cerr << "Error: " << e.what() << std::endl;
				result = 1; break;
			}
		}

		return (result);
	}

#pragma endregion
