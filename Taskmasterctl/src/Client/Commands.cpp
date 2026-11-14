#pragma region "Includes"

	#include "Client/Client.hpp"
	#include "Readinput/terminal.hpp"
	#include "Readinput/readinput.hpp"
	#include "Readinput/history.hpp"

	#include <iostream>															// std::cout
	#include <iomanip>															// std::put_time()
	#include <ctime>															// localtime()
	#include <cstdlib>															// free()
	#include <cstring>															// strcmp()
	#include <unistd.h>															// isatty()

#pragma endregion

#pragma region "Variables"

	typedef int (*t_handler)(const std::vector<std::string>& args, bool interactive);

	struct t_command {
		const char	*name;
		const char	*usage;
		const char	*description;
		t_handler	handler;
	};

	// Exit codes
	enum e_exit { EXIT_OK = 0, EXIT_ERROR = 1, EXIT_CONNECTION = 2, EXIT_QUIT = 255 };

	static int cmd_help(const std::vector<std::string>& args, bool interactive);

#pragma endregion

#pragma region "Helpers"

	#pragma region "Report"

		// Shows a connection error. Ctrl+C while waiting is not an error
		static int report(int status, const std::string& error) {
			if (status == Connection::INTERRUPTED) {
				terminal.pending_interrupt = 0;
				std::cout << "\n" << Output::color("interrupted", "33") << std::endl;
				return (EXIT_ERROR);
			}
			Output::error(error);
			return ((error.find("connection") != std::string::npos || error.find("No such file") != std::string::npos || error.find("refused") != std::string::npos) ? EXIT_CONNECTION : EXIT_ERROR);
		}

	#pragma endregion

	#pragma region "Usage"

		static int usage(const char *name) {
			std::cout << "Usage: ";
			command_help(name);
			return (EXIT_ERROR);
		}

	#pragma endregion

	#pragma region "Targets"

		static Json targets_body(const std::vector<std::string>& targets) {
			Json body = Json::object();
			Json list = Json::array();
			for (const auto& target : targets) list.push(target);
			body["targets"] = list;
			return (body);
		}

	#pragma endregion

#pragma endregion

#pragma region "Commands"

	#pragma region "Status"

		static int cmd_status(const std::vector<std::string>& args, bool interactive) {
			(void) interactive;
			std::string path = "/api/status";
			for (size_t i = 0; i < args.size(); ++i) path += ((i) ? "&target=" : "?target=") + Http::url_encode(args[i]);

			Json result; std::string error;
			int status = connection.call("GET", path, Json(), result, error);
			if (status) return (report(status, error));

			Output::status_table(result["processes"]);

			int code = EXIT_OK;
			for (const auto& item : result["errors"].items()) {
				std::cout << item["name"].as_string() << ": " << Output::color("ERROR", "1;31") << " (" << item["error"].as_string() << ")" << std::endl;
				code = EXIT_ERROR;
			}
			if (result["shutting_down"].as_bool()) std::cout << Output::color("taskmasterd is shutting down", "1;33") << std::endl;

			return (code);
		}

	#pragma endregion

	#pragma region "Start / Stop / Restart"

		static int action(const char *name, const std::vector<std::string>& args) {
			if (args.empty()) { Output::error(std::string(name) + " requires a process name (or 'all')"); return (usage(name)); }

			Json result; std::string error;
			int status = connection.call("POST", std::string("/api/") + name, targets_body(args), result, error);
			if (status) return (report(status, error));

			return (Output::results(result));
		}

		static int cmd_start(const std::vector<std::string>& args, bool)	{ return (action("start", args)); }
		static int cmd_stop(const std::vector<std::string>& args, bool)		{ return (action("stop", args)); }
		static int cmd_restart(const std::vector<std::string>& args, bool)	{ return (action("restart", args)); }

	#pragma endregion

	#pragma region "Signal"

		static int cmd_signal(const std::vector<std::string>& args, bool) {
			if (args.size() < 2) return (usage("signal"));

			Json body = targets_body(std::vector<std::string>(args.begin() + 1, args.end()));
			body["signal"] = args[0];

			Json result; std::string error;
			int status = connection.call("POST", "/api/signal", body, result, error);
			if (status) return (report(status, error));

			return (Output::results(result));
		}

	#pragma endregion

	#pragma region "Clear"

		static int cmd_clear(const std::vector<std::string>& args, bool) {
			if (args.empty()) return (usage("clear"));

			Json result; std::string error;
			int status = connection.call("POST", "/api/clear", targets_body(args), result, error);
			if (status) return (report(status, error));

			return (Output::results(result));
		}

	#pragma endregion

	#pragma region "Tail"

		// tail [-f] [-BYTES] name [stdout|stderr]
		static int cmd_tail(const std::vector<std::string>& args, bool) {
			bool						follow = false;
			std::string					bytes = "1600";
			std::vector<std::string>	rest;

			for (const auto& arg : args) {
				if		(arg == "-f")											follow = true;
				else if	(arg.size() > 1 && arg[0] == '-' && arg.find_first_not_of("0123456789", 1) == std::string::npos) bytes = arg.substr(1);
				else															rest.push_back(arg);
			}
			if (rest.empty() || rest.size() > 2) return (usage("tail"));
			std::string stream = (rest.size() == 2) ? rest[1] : "stdout";
			if (stream != "stdout" && stream != "stderr") return (usage("tail"));

			std::string path = "/api/tail?name=" + Http::url_encode(rest[0]) + "&stream=" + stream + "&bytes=" + bytes;
			std::string error;

			if (!follow) {
				Http::Response response;
				int status = connection.request("GET", path, "", response, error);
				if (status) return (report(status, error));
				if (response.status != 200) {
					bool ok = true; Json body = Json::parse(response.body, &ok);
					Output::error((ok) ? body["error"].as_string() : "HTTP " + std::to_string(response.status));
					return (EXIT_ERROR);
				}
				Output::print(response.body);
				if (!response.body.empty() && response.body.back() != '\n') std::cout << std::endl;
				return (EXIT_OK);
			}

			std::cout << Output::color("==> Press Ctrl+C to exit <==", "1;36") << std::endl;
			int status = connection.stream(path + "&follow=1", [](const std::string& data) { Output::print(data); }, error);
			if (status == Connection::INTERRUPTED) { terminal.pending_interrupt = 0; std::cout << std::endl; return (EXIT_OK); }
			if (status) return (report(status, error));

			return (EXIT_OK);
		}

	#pragma endregion

	#pragma region "Maintail"

		static int cmd_maintail(const std::vector<std::string>& args, bool) {
			bool		follow = false;
			std::string	bytes = "1600";

			for (const auto& arg : args) {
				if		(arg == "-f")	follow = true;
				else if	(arg.size() > 1 && arg[0] == '-' && arg.find_first_not_of("0123456789", 1) == std::string::npos) bytes = arg.substr(1);
				else					return (usage("maintail"));
			}

			std::string path = "/api/maintail?bytes=" + bytes;
			std::string error;

			if (!follow) {
				Http::Response response;
				int status = connection.request("GET", path, "", response, error);
				if (status) return (report(status, error));
				if (response.status == 401) { Output::error("authentication failed"); return (EXIT_ERROR); }
				Output::print(response.body);
				return (EXIT_OK);
			}

			std::cout << Output::color("==> Press Ctrl+C to exit <==", "1;36") << std::endl;
			int status = connection.stream(path + "&follow=1", [](const std::string& data) { Output::print(data); }, error);
			if (status == Connection::INTERRUPTED) { terminal.pending_interrupt = 0; std::cout << std::endl; return (EXIT_OK); }
			if (status) return (report(status, error));

			return (EXIT_OK);
		}

	#pragma endregion

	#pragma region "Attach"

		static int cmd_attach(const std::vector<std::string>& args, bool) {
			if (args.size() != 1) return (usage("attach"));
			return (attach_process(args[0]));
		}

	#pragma endregion

	#pragma region "Events"

		static int cmd_events(const std::vector<std::string>& args, bool) {
			if (args.empty() || args.size() > 2) return (usage("events"));

			std::string path = "/api/history?name=" + Http::url_encode(args[0]);
			if (args.size() == 2) path += "&lines=" + Http::url_encode(args[1]);

			Json result; std::string error;
			int status = connection.call("GET", path, Json(), result, error);
			if (status) return (report(status, error));

			for (const auto& event : result["events"].items()) {
				std::time_t time = static_cast<std::time_t>(event["time"].as_int());
				struct tm *tm_info = localtime(&time);
				std::string state = event["state"].as_string();

				if (tm_info) std::cout << std::put_time(tm_info, "%Y-%m-%d %H:%M:%S") << "  ";
				std::cout << Output::state_color(state);
				if (state == "EXITED" || state == "BACKOFF" || state == "FATAL" || state == "STOPPED") {
					int code = static_cast<int>(event["exit_code"].as_int());
					std::cout << std::string((state.size() < 10) ? 10 - state.size() : 1, ' ') << ((code > 128 && code < 160) ? "signal " + std::to_string(code - 128) : "exit code " + std::to_string(code));
				}
				std::cout << "\n";
			}
			std::cout << std::flush;

			return (EXIT_OK);
		}

	#pragma endregion

	#pragma region "Avail"

		static int cmd_avail(const std::vector<std::string>& args, bool) {
			if (!args.empty()) return (usage("avail"));

			Json result; std::string error;
			int status = connection.call("GET", "/api/programs", Json(), result, error);
			if (status) return (report(status, error));

			size_t width = 20;
			for (const auto& program : result["programs"].items()) width = std::max(width, program["name"].as_string().size() + 2);

			for (const auto& program : result["programs"].items()) {
				std::string name = program["name"].as_string();
				std::string flags = (program["disabled"].as_bool()) ? Output::color("disabled", "1;31") : (program["autostart"].as_bool()) ? Output::color("auto    ", "32") : "manual  ";
				std::string groups;
				for (const auto& group : program["groups"].items()) groups += ((groups.empty()) ? "" : ",") + group.as_string();

				std::cout << name << std::string(width - name.size(), ' ') << flags << "  "
						  << std::setw(3) << program["priority"].as_int() << "  x" << std::left << std::setw(4) << program["numprocs"].as_int() << std::right
						  << "  " << program["command"].as_string();
				if (!groups.empty()) std::cout << "  " << Output::color("[" + groups + "]", "36");
				std::cout << "\n";
			}
			std::cout << std::flush;

			return (EXIT_OK);
		}

	#pragma endregion

	#pragma region "Reload"

		static int cmd_reload(const std::vector<std::string>& args, bool) {
			if (!args.empty()) return (usage("reload"));

			Json result; std::string error;
			int status = connection.call("POST", "/api/reload", Json(), result, error);
			if (status) return (report(status, error));

			if (!result["ok"].as_bool()) { Output::error(result["error"].as_string()); return (EXIT_ERROR); }

			auto show = [](const Json& names, const char *label, const char *code) {
				for (const auto& name : names.items()) std::cout << name.as_string() << ": " << Output::color(label, code) << "\n";
			};
			show(result["added"], "added", "32");
			show(result["changed"], "changed", "33");
			show(result["removed"], "removed", "31");
			if (!result["added"].size() && !result["changed"].size() && !result["removed"].size()) std::cout << "No config changes" << "\n";

			int code = EXIT_OK;
			for (const auto& item : result["errors"].items()) {
				std::string level = item["level"].as_string();
				const char *color = (level == "warning") ? "1;33" : (level == "debug" || level == "info") ? "36" : "1;31";
				std::cout << Output::color(level, color) << ": " << item["message"].as_string();
				if (item["line"].as_int()) std::cout << " (line " << item["line"].as_int() << ")";
				std::cout << "\n";
				if (level == "error" || level == "critical") code = EXIT_ERROR;
			}
			std::cout << std::flush;

			return (code);
		}

	#pragma endregion

	#pragma region "Shutdown"

		static int cmd_shutdown(const std::vector<std::string>& args, bool interactive) {
			if (!args.empty()) return (usage("shutdown"));

			if (interactive && isatty(STDIN_FILENO)) {
				char *answer = readinput_line("Really shut the remote taskmasterd process down y/N? ", nullptr);
				bool yes = (answer && (!strcmp(answer, "y") || !strcmp(answer, "Y") || !strcmp(answer, "yes")));
				free(answer);
				if (!yes) return (EXIT_OK);
			}

			Json result; std::string error;
			int status = connection.call("POST", "/api/shutdown", Json(), result, error);
			if (status) return (report(status, error));

			connection.close();
			std::cout << "Shut down" << std::endl;
			return (EXIT_OK);
		}

	#pragma endregion

	#pragma region "Pid"

		// Without arguments the pid of taskmasterd, with names the pid of each process (0 if it is not running)
		static int cmd_pid(const std::vector<std::string>& args, bool) {
			Json result; std::string error;

			if (args.empty()) {
				int status = connection.call("GET", "/api/pid", Json(), result, error);
				if (status) return (report(status, error));

				std::cout << result["pid"].as_int() << std::endl;
				return (EXIT_OK);
			}

			std::string path = "/api/status";
			for (size_t i = 0; i < args.size(); ++i) path += ((i) ? "&target=" : "?target=") + Http::url_encode(args[i]);

			int status = connection.call("GET", path, Json(), result, error);
			if (status) return (report(status, error));

			bool several = (result["processes"].items().size() > 1);
			for (const auto& proc : result["processes"].items()) {
				if (several) std::cout << proc["program"].as_string() << ":" << proc["name"].as_string() << " ";
				std::cout << proc["pid"].as_int() << std::endl;
			}

			int code = EXIT_OK;
			for (const auto& item : result["errors"].items()) {
				std::cout << item["name"].as_string() << ": " << Output::color("ERROR", "1;31") << " (" << item["error"].as_string() << ")" << std::endl;
				code = EXIT_ERROR;
			}

			return (code);
		}

	#pragma endregion

	#pragma region "Version"

		static int cmd_version(const std::vector<std::string>& args, bool) {
			if (!args.empty()) return (usage("version"));

			std::cout << "taskmasterctl " TASKMASTERCTL_VERSION << std::endl;

			Json result; std::string error;
			int status = connection.call("GET", "/api/version", Json(), result, error);
			if (status) return (report(status, error));

			std::cout << "taskmasterd   " << result["version"].as_string() << " (" << result["identifier"].as_string() << ")" << std::endl;
			return (EXIT_OK);
		}

	#pragma endregion

	#pragma region "Open"

		static int cmd_open(const std::vector<std::string>& args, bool interactive) {
			if (args.size() != 1) return (usage("open"));
			if (args[0].compare(0, 7, "unix://") != 0 && args[0].compare(0, 7, "http://") != 0) {
				Output::error("the URL must start with unix:// or http://");
				return (EXIT_ERROR);
			}

			connection.close();
			options.serverurl = args[0];
			return (cmd_status({}, interactive));
		}

	#pragma endregion

	#pragma region "Editor"

		static int cmd_editor(const std::vector<std::string>& args, bool) {
			if (args.empty()) {
				std::cout << ((editor.vi) ? "vi" : (editor.emacs) ? "emacs" : "dumb") << std::endl;
				return (EXIT_OK);
			}
			if (args.size() != 1 || (args[0] != "emacs" && args[0] != "vi" && args[0] != "dumb")) return (usage("editor"));

			shell_set_editor(args[0]);
			return (EXIT_OK);
		}

	#pragma endregion

	#pragma region "History"

		static int cmd_history(const std::vector<std::string>& args, bool) {
			if (args.size() == 1 && args[0] == "-c") { history_clear(); return (EXIT_OK); }
			if (args.size() > 1 || (args.size() == 1 && args[0].find_first_not_of("0123456789") != std::string::npos)) return (usage("history"));

			std::cout << std::flush;
			history_print((args.empty()) ? 0 : std::stoul(args[0]));
			return (EXIT_OK);
		}

	#pragma endregion

	#pragma region "Quit"

		static int cmd_quit(const std::vector<std::string>& args, bool) {
			(void) args;
			return (EXIT_QUIT);
		}

	#pragma endregion

#pragma endregion

#pragma region "Table"

	static const t_command commands[] = {
		{ "status",		"status [name...]",						"Show the state of all the processes, or only of the given ones",		cmd_status		},
		{ "start",		"start <name...|all>",					"Start processes and wait until they are running",						cmd_start		},
		{ "stop",		"stop <name...|all>",					"Stop processes and wait until they have stopped",						cmd_stop		},
		{ "restart",	"restart <name...|all>",				"Stop and start processes",												cmd_restart		},
		{ "signal",		"signal <signal> <name...|all>",		"Send a signal to processes (HUP, USR1, TERM, 9...)",					cmd_signal		},
		{ "clear",		"clear <name...|all>",					"Empty the log files of processes",										cmd_clear		},
		{ "tail",		"tail [-f] [-BYTES] <name> [stdout|stderr]",	"Show the last output of a process (-f: keep following it)",	cmd_tail		},
		{ "maintail",	"maintail [-f] [-BYTES]",				"Show the last lines of the log of taskmasterd",						cmd_maintail	},
		{ "attach",		"attach <name>",						"Attach the terminal to a process (Ctrl+] to detach)",					cmd_attach		},
		{ "fg",			"fg <name>",							"Same as attach",														cmd_attach		},
		{ "events",		"events <name> [count]",				"Show the state changes of a process",									cmd_events		},
		{ "avail",		"avail",								"Show the configured programs",											cmd_avail		},
		{ "reload",		"reload",								"Reload the configuration (only what changed is restarted)",			cmd_reload		},
		{ "update",		"update",								"Same as reload",														cmd_reload		},
		{ "shutdown",	"shutdown",								"Stop all the processes and taskmasterd",								cmd_shutdown	},
		{ "pid",		"pid [name...|all]",					"Show the pid of taskmasterd, or of the given processes",				cmd_pid			},
		{ "version",	"version",								"Show the versions of taskmasterctl and taskmasterd",					cmd_version		},
		{ "open",		"open <unix:///path|http://host:port>",	"Connect to another taskmasterd",										cmd_open		},
		{ "editor",		"editor [emacs|vi|dumb]",				"Show or change the line editor mode",									cmd_editor		},
		{ "history",	"history [count|-c]",					"Show (or clear) the history of commands",								cmd_history		},
		{ "help",		"help [command]",						"Show the list of commands, or the help of one",						cmd_help		},
		{ "exit",		"exit",									"Exit taskmasterctl",													cmd_quit		},
		{ "quit",		"quit",									"Exit taskmasterctl",													cmd_quit		},
	};

#pragma endregion

#pragma region "Help"

	void command_help(const std::string& name) {
		for (const auto& command : commands) {
			if (name != command.name) continue;
			std::cout << Output::color(command.usage, "1") << "\n  " << command.description << std::endl;
			return;
		}
		Output::error("no help for '" + name + "'");
	}

	static int cmd_help(const std::vector<std::string>& args, bool) {
		if (args.size() == 1) { command_help(args[0]); return (EXIT_OK); }

		std::cout << "Commands (names can be program, group, group:*, program:process or all):\n\n";
		for (const auto& command : commands) {
			std::string usage_text = command.usage;
			std::cout << "  " << Output::color(usage_text, "1") << std::string((usage_text.size() < 44) ? 44 - usage_text.size() : 2, ' ') << command.description << "\n";
		}
		std::cout << "\nEditing: emacs keys by default (Tab completes, Ctrl+R searches the history). 'editor vi' changes the mode." << std::endl;

		return (EXIT_OK);
	}

#pragma endregion

#pragma region "Execute"

	std::vector<std::string> command_names() {
		std::vector<std::string> names;
		for (const auto& command : commands) names.push_back(command.name);
		return (names);
	}

	// Returns the exit code (255 for exit and quit)
	int command_execute(const std::vector<std::string>& words, bool interactive) {
		if (words.empty()) return (EXIT_OK);

		for (const auto& command : commands) {
			if (words[0] != command.name) continue;
			return (command.handler(std::vector<std::string>(words.begin() + 1, words.end()), interactive));
		}

		Output::error("unknown command '" + words[0] + "' (type 'help' for the list)");
		return (EXIT_ERROR);
	}

#pragma endregion
