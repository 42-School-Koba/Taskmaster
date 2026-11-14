#pragma region "Includes"

	#include "Client/Client.hpp"
	#include "Readinput/terminal.hpp"

#pragma endregion

#pragma region "Main"

	// taskmasterctl [options] [action [arguments]]
	//   With an action: it is run and taskmasterctl exits with its result (0 ok, 1 error, 2 cannot connect)
	//   Without one (or with -i after it): the interactive shell
	int main(int argc, char **argv) {
		int result = options.parse(argc, argv);
		if (result == 1) return (0);
		if (result) return (result);

		signals_set();

		if (!options.action.empty()) {
			result = command_execute(options.action, false);
			if (result == 255) return (0);
			if (!options.interactive) { connection.close(); return (result); }
		}

		result = shell_run();
		connection.close();

		return (result);
	}

#pragma endregion
