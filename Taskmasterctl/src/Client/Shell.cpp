#pragma region "Includes"

	#include "Client/Client.hpp"
	#include "Readinput/terminal.hpp"
	#include "Readinput/readinput.hpp"
	#include "Readinput/history.hpp"
	#include "Readinput/completion.hpp"

	#include <iostream>															// std::cout
	#include <chrono>															// std::chrono::steady_clock
	#include <algorithm>														// std::find()
	#include <cstdlib>															// free()
	#include <cstring>															// strdup()
	#include <unistd.h>															// isatty()

#pragma endregion

#pragma region "Editor"

	void shell_set_editor(const std::string& mode) {
		editor.emacs = (mode == "emacs");
		editor.vi = (mode == "vi");
	}

#pragma endregion

#pragma region "Completion"

	#pragma region "Targets"

		// Names that taskmasterd understands, for Tab: processes, programs, groups and group:*.
		// They are asked again only after 2 seconds, so a burst of Tabs does one request
		std::vector<std::string> shell_targets(bool with_all) {
			static std::vector<std::string>					cache;
			static std::chrono::steady_clock::time_point	when;

			auto now = std::chrono::steady_clock::now();
			if (cache.empty() || now - when > std::chrono::seconds(2)) {
				cache.clear();
				when = now;

				Json status, programs; std::string error;
				if (!connection.call("GET", "/api/status", Json(), status, error)) {
					for (const auto& process : status["processes"].items()) {
						std::string name = process["name"].as_string();
						std::string display = Output::display_name(process);
						std::string program = process["program"].as_string() + ":" + name;
						cache.push_back(name);
						if (display != name)	cache.push_back(display);
						if (program != display)	cache.push_back(program);
					}
				}
				if (!connection.call("GET", "/api/programs", Json(), programs, error)) {
					for (const auto& program : programs["programs"].items()) {
						cache.push_back(program["name"].as_string());
						cache.push_back(program["name"].as_string() + ":*");
					}
					for (const auto& group : programs["groups"].items()) {
						cache.push_back(group["name"].as_string());
						cache.push_back(group["name"].as_string() + ":*");
					}
				}
				terminal.pending_interrupt = 0;
			}

			std::vector<std::string> result = cache;
			if (with_all) result.push_back("all");
			return (result);
		}

	#pragma endregion

	#pragma region "Provider"

		// What can go in the word that is being completed, depending on the command
		std::vector<std::string> shell_complete(const std::vector<std::string>& words) {
			if (words.size() <= 1) return (command_names());

			const std::string&	command = words[0];
			size_t				argument = words.size() - 1;					// 1: the first argument

			static const std::vector<std::string> with_targets = { "status", "start", "stop", "restart", "clear", "pid" };
			static const std::vector<std::string> one_process = { "attach", "fg", "events" };
			static const std::vector<std::string> signals = { "HUP", "INT", "QUIT", "KILL", "USR1", "USR2", "TERM", "CONT", "STOP", "TSTP", "WINCH", "ALRM" };

			if (std::find(with_targets.begin(), with_targets.end(), command) != with_targets.end()) return (shell_targets(command != "status"));
			if (std::find(one_process.begin(), one_process.end(), command) != one_process.end()) return ((argument == 1) ? shell_targets(false) : std::vector<std::string>());

			if (command == "signal")	return ((argument == 1) ? signals : shell_targets(true));
			if (command == "help")		return ((argument == 1) ? command_names() : std::vector<std::string>());
			if (command == "editor")	return ((argument == 1) ? std::vector<std::string>{ "emacs", "vi", "dumb" } : std::vector<std::string>());
			if (command == "history")	return ((argument == 1) ? std::vector<std::string>{ "-c" } : std::vector<std::string>());
			if (command == "maintail")	return (std::vector<std::string>{ "-f" });

			if (command == "tail") {
				// After the name, the stream
				size_t names = 0;
				for (size_t i = 1; i < argument; ++i) if (words[i].empty() || words[i][0] != '-') names++;
				if (names == 0) { std::vector<std::string> result = shell_targets(false); result.push_back("-f"); return (result); }
				if (names == 1) return (std::vector<std::string>{ "stdout", "stderr" });
			}

			return {};
		}

	#pragma endregion

#pragma endregion

#pragma region "Prompt"

	// The prompt with colors. \001 and \002 mark what does not take columns
	static std::string make_prompt() {
		if (!Output::colors()) return (options.prompt + "> ");
		return ("\001\033[1;36m\002" + options.prompt + "\001\033[0m\002> ");
	}

#pragma endregion

#pragma region "Run"

	int shell_run() {
		shell_set_editor(options.editor_mode);
		history_initialize(options.history_file.c_str(), 1000);
		autocomplete_set_provider(shell_complete);

		// Like supervisorctl, the shell starts showing the status
		if (isatty(STDIN_FILENO)) command_execute({ "status" }, true);

		std::string prompt_text = make_prompt();
		int code = 0;

		while (true) {
			terminal.pending_interrupt = 0;
			terminal.signal = 0;

			char *prompt = strdup(prompt_text.c_str());
			char *line = readinput(prompt);
			free(prompt);

			if (!line) {
				if (!isatty(STDIN_FILENO) || terminal.pending_hangup) break;
				std::cout << std::endl;
				break;
			}
			if (terminal.signal == 2) { free(line); continue; }					// Ctrl+C cut the line

			history_add(line, 0);

			bool open_quote = false;
			std::vector<std::string> words = completion_split(line, &open_quote);
			free(line);

			if (open_quote) { Output::error("unclosed quote"); continue; }
			if (words.empty()) continue;

			code = command_execute(words, true);
			if (code == 255) { code = 0; break; }
			if (terminal.pending_hangup) break;
		}

		history_save();
		history_free();
		readinput_free();

		return (code);
	}

#pragma endregion
