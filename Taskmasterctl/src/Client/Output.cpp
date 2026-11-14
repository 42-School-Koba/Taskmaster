#pragma region "Includes"

	#include "Client/Client.hpp"

	#include <iostream>															// std::cout, std::cerr
	#include <cstdlib>															// getenv()
	#include <unistd.h>															// isatty()

#pragma endregion

#pragma region "Colors"

	#pragma region "Enabled"

		// Only in a terminal, and not with NO_COLOR
		bool Output::colors() {
			static int enabled = -1;

			if (enabled == -1) {
				const char *no_color = getenv("NO_COLOR");
				enabled = (isatty(STDOUT_FILENO) && !(no_color && *no_color));
			}

			return (enabled);
		}

	#pragma endregion

	#pragma region "Color"

		std::string Output::color(const std::string& text, const char *code) {
			if (!colors()) return (text);
			return (std::string("\033[") + code + "m" + text + "\033[0m");
		}

	#pragma endregion

	#pragma region "State Color"

		std::string Output::state_color(const std::string& state) {
			if (state == "RUNNING")								return (color(state, "1;32"));
			if (state == "STARTING" || state == "STOPPING")		return (color(state, "1;33"));
			if (state == "BACKOFF")								return (color(state, "1;35"));
			if (state == "FATAL" || state == "UNKNOWN")			return (color(state, "1;31"));
			if (state == "EXITED")								return (color(state, "1;36"));
			return (color(state, "1;37"));
		}

	#pragma endregion

#pragma endregion

#pragma region "Messages"

	void Output::error(const std::string& message) {
		std::cout << color("error:", "1;31") << " " << message << std::endl;
	}

	void Output::print(const std::string& text) {
		std::cout << text << std::flush;
	}

#pragma endregion

#pragma region "Status"

	#pragma region "Display Name"

		// Like supervisorctl: group:process, or only the name when both are the same
		std::string Output::display_name(const Json& process) {
			std::string name = process["name"].as_string();
			std::string group = process["group"].as_string();

			if (group.empty() || group == name) return (name);
			return (group + ":" + name);
		}

	#pragma endregion

	#pragma region "Table"

		void Output::status_table(const Json& processes) {
			size_t width = 20;
			for (const auto& process : processes.items()) width = std::max(width, display_name(process).size() + 2);

			for (const auto& process : processes.items()) {
				std::string name = display_name(process);
				std::string state = process["state"].as_string();

				std::cout << name << std::string(width - name.size(), ' ');
				std::cout << state_color(state) << std::string((state.size() < 10) ? 10 - state.size() : 1, ' ');
				std::cout << process["description"].as_string() << "\n";
			}
			std::cout << std::flush;
		}

	#pragma endregion

#pragma endregion

#pragma region "Results"

	// {"results": [{"name", "ok", "message"}]}  Returns 0 if every result is ok
	int Output::results(const Json& result) {
		int failed = 0;

		for (const auto& item : result["results"].items()) {
			std::string name = item["name"].as_string();
			std::string message = item["message"].as_string();

			if (item["ok"].as_bool()) {
				std::cout << name << ": " << color(message, "32") << "\n";
			} else {
				std::cout << name << ": " << color("ERROR", "1;31") << " (" << message << ")\n";
				failed = 1;
			}
		}
		std::cout << std::flush;

		return (failed);
	}

#pragma endregion
