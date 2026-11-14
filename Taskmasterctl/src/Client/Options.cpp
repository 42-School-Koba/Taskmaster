#pragma region "Includes"

	#include "Client/Client.hpp"

	#include <iostream>															// std::cout, std::cerr
	#include <fstream>															// std::ifstream
	#include <map>																// std::map
	#include <cstdlib>															// getenv()
	#include <getopt.h>															// getopt_long()
	#include <unistd.h>															// access()

#pragma endregion

#pragma region "Variables"

	Options options;

#pragma endregion

#pragma region "Help"

	int Options::help() const {
		std::cout << "Usage: taskmasterctl [ OPTION... ] [ ACTION [ ARGUMENTS... ] ]\n"
			"\n"
			" Options:\n"
			"\n"
			"  -c,  --configuration=FILENAME   Configuration file (reads [taskmasterctl], or the server sections)\n"
			"  -s,  --serverurl=URL            URL of taskmasterd: unix:///path/to/socket or http://host:port\n"
			"  -u,  --username=USER            Username for the server\n"
			"  -p,  --password=PASSWORD        Password for the server\n"
			"  -i,  --interactive              Start the shell after running the action\n"
			"  -e,  --editor=MODE              Line editor: emacs, vi or dumb (default: emacs)\n"
			"\n"
			"  -h,  --help                     Display this help message\n"
			"  -v,  --version                  Show program version\n"
			"\n"
			" Without an action, taskmasterctl starts an interactive shell. Type 'help' in it for the list of actions.\n"
			"\n"
			"Report bugs to <kobayashi82@outlook.com>" << std::endl;

		return (1);
	}

	int Options::version() const {
		std::cout << "taskmasterctl: " TASKMASTERCTL_VERSION " part of Taskmaster\n"
			"Copyright (C) 2025 Kobayashi Corp ⓒ.\n"
			"\n"
			"License WTFPL: DO WHAT THE FUCK YOU WANT TO PUBLIC LICENSE.\n"
			"This is free software: you are free to change and redistribute it.\n"
			"There is NO WARRANTY, to the extent permitted by law.\n"
			"\n"
			"Written by Kobayashi82 (vzurera-)." << std::endl;

		return (1);
	}

#pragma endregion

#pragma region "Configuration"

	#pragma region "Helpers"

		namespace {

			std::string trim(const std::string& value) {
				size_t start = value.find_first_not_of(" \t\r\n");
				if (start == std::string::npos) return {};
				size_t end = value.find_last_not_of(" \t\r\n");
				return (value.substr(start, end - start + 1));
			}

			// Quita un comentario (; o # tras un espacio, o al principio) y las comillas que envuelven el valor
			std::string clean_value(const std::string& value) {
				std::string result;
				char quote = 0;

				for (size_t i = 0; i < value.size(); ++i) {
					char c = value[i];
					if (quote) { if (c == quote) quote = 0; else result += c; continue; }
					if ((c == ';' || c == '#') && (i == 0 || value[i - 1] == ' ' || value[i - 1] == '\t')) break;
					if (c == '"' || c == '\'') { quote = c; continue; }
					result += c;
				}

				return (trim(result));
			}

			// ~ al principio, y las rutas relativas desde el directorio del fichero de configuración
			std::string expand_path(const std::string& path, const std::string& base) {
				if (path.empty()) return (path);
				if (path[0] == '~') {
					const char *home = getenv("HOME");
					return (std::string((home) ? home : "") + path.substr(1));
				}
				if (path[0] == '/' || base.empty()) return (path);
				return (base + "/" + path);
			}

		}

	#pragma endregion

	#pragma region "Find"

		// Los mismos sitios que taskmasterd
		std::string Options::find_configuration() const {
			static const char *candidates[] = {
				"../etc/taskmasterd.conf", "../taskmasterd.conf", "taskmasterd.conf", "etc/taskmasterd.conf",
				"/etc/taskmasterd.conf", "/etc/taskmaster/taskmasterd.conf"
			};

			for (const char *path : candidates) if (!access(path, R_OK)) return (path);
			return {};
		}

	#pragma endregion

	#pragma region "Load"

		// [taskmasterctl]: serverurl, username, password, prompt, history_file, editor. Sin serverurl,
		// se usa [unix_http_server] (file) o [inet_http_server] (port), con su usuario y contraseña
		void Options::load_file() {
			std::string path = (configuration.empty()) ? find_configuration() : configuration;
			if (path.empty()) return;

			std::ifstream file(path);
			if (!file.is_open()) {
				if (!configuration.empty()) std::cerr << "taskmasterctl: cannot open " << configuration << std::endl;
				return;
			}

			std::string base;
			char resolved[4096];
			if (realpath(path.c_str(), resolved)) {
				base = resolved;
				base = base.substr(0, base.rfind('/'));
			}

			std::map<std::string, std::map<std::string, std::string>> sections;
			std::string section, line;
			while (std::getline(file, line)) {
				std::string trimmed = trim(line);
				if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#') continue;
				if (trimmed[0] == '[') {
					size_t end = trimmed.find(']');
					section = (end == std::string::npos) ? "" : trim(trimmed.substr(1, end - 1));
					continue;
				}
				size_t equal = trimmed.find('=');
				if (equal == std::string::npos || section.empty()) continue;
				sections[section][trim(trimmed.substr(0, equal))] = clean_value(trimmed.substr(equal + 1));
			}

			auto& ctl = sections["taskmasterctl"];
			if (!ctl["serverurl"].empty())		serverurl = ctl["serverurl"];
			if (!ctl["username"].empty())		username = ctl["username"];
			if (!ctl["password"].empty())		password = ctl["password"];
			if (!ctl["prompt"].empty())			prompt = ctl["prompt"];
			if (!ctl["history_file"].empty())	history_file = expand_path(ctl["history_file"], base);
			if (!ctl["editor"].empty())			editor_mode = ctl["editor"];

			if (serverurl.empty() && sections.count("unix_http_server")) {
				auto& unix_server = sections["unix_http_server"];
				std::string socket_file = (unix_server["file"].empty()) ? "" : expand_path(unix_server["file"], base);
				if (!socket_file.empty()) serverurl = "unix://" + socket_file;
				if (username.empty()) { username = unix_server["username"]; password = unix_server["password"]; }
			}
			if (serverurl.empty() && sections.count("inet_http_server")) {
				auto& inet_server = sections["inet_http_server"];
				std::string port = inet_server["port"];
				if (!port.empty()) {
					if (port[0] == ':' || port.compare(0, 2, "*:") == 0) port = "localhost" + port.substr(port.find(':'));
					serverurl = "http://" + port;
				}
				if (username.empty()) { username = inet_server["username"]; password = inet_server["password"]; }
			}

			// A password stored as {SHA} cannot be used to log in
			if (password.size() == 45 && (password.compare(0, 5, "{SHA}") == 0 || password.compare(0, 5, "{sha}") == 0)) password.clear();
		}

	#pragma endregion

#pragma endregion

#pragma region "Parse"

	// Returns 0 to continue, 1 to exit with success (help, version) and 2 on error
	int Options::parse(int argc, char **argv) {
		static struct option long_options[] = {
			{ "configuration",	required_argument,	0, 'c' },
			{ "serverurl",		required_argument,	0, 's' },
			{ "username",		required_argument,	0, 'u' },
			{ "password",		required_argument,	0, 'p' },
			{ "interactive",	no_argument,		0, 'i' },
			{ "editor",			required_argument,	0, 'e' },
			{ "help",			no_argument,		0, 'h' },
			{ "version",		no_argument,		0, 'v' },
			{ 0, 0, 0, 0 }
		};

		int opt;
		opterr = 1;
		while ((opt = getopt_long(argc, argv, "+c:s:u:p:ie:hv", long_options, nullptr)) != -1) {
			switch (opt) {
				case 'c': configuration = optarg;	break;
				case 's': opt_serverurl = optarg;	break;
				case 'u': opt_username = optarg;	break;
				case 'p': opt_password = optarg;	break;
				case 'i': interactive = true;		break;
				case 'e': opt_editor = optarg;		break;
				case 'h': help();					return (1);
				case 'v': version();				return (1);
				default:
					std::cerr << "Try 'taskmasterctl --help' for more information." << std::endl;
					return (2);
			}
		}

		for (int i = optind; i < argc; ++i) action.push_back(argv[i]);

		load_file();
		if (!opt_serverurl.empty())	serverurl = opt_serverurl;
		if (!opt_username.empty())	username = opt_username;
		if (!opt_password.empty())	password = opt_password;
		if (!opt_editor.empty())	editor_mode = opt_editor;

		if (serverurl.empty()) {
			const char *tmp = getenv("TMPDIR");
			serverurl = std::string("unix://") + ((tmp && *tmp) ? tmp : "/tmp") + "/taskmaster.sock";
		}
		if (history_file.empty()) {
			const char *home = getenv("HOME");
			if (home && *home) history_file = std::string(home) + "/.taskmasterctl_history";
		}
		if (editor_mode != "emacs" && editor_mode != "vi" && editor_mode != "dumb") {
			std::cerr << "taskmasterctl: invalid editor mode '" << editor_mode << "' (emacs, vi or dumb)" << std::endl;
			return (2);
		}

		return (0);
	}

#pragma endregion
