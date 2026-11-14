#pragma once

#pragma region "Includes"

	#include "Http.hpp"
	#include "Json.hpp"

	#include <string>															// std::string
	#include <vector>															// std::vector
	#include <functional>														// std::function

#pragma endregion

#pragma region "Version"

	#define TASKMASTERCTL_VERSION "1.0"

#pragma endregion

#pragma region "Options"

	class Options {

		public:

			// Variables
			std::string					configuration;
			std::string					serverurl;
			std::string					username;
			std::string					password;
			std::string					prompt = "taskmaster";
			std::string					history_file;
			std::string					editor_mode = "emacs";
			bool						interactive = false;
			std::vector<std::string>	action;									// The command given in the arguments

			// Methods
			int		parse(int argc, char **argv);

		private:

			std::string	opt_serverurl, opt_username, opt_password, opt_editor;	// From the arguments: they win over the file

			int		help() const;
			int		version() const;
			void	load_file();
			std::string	find_configuration() const;

	};

	extern Options options;

#pragma endregion

#pragma region "Connection"

	class Connection {

		public:

			// Constructors
			Connection() = default;
			Connection(const Connection&) = delete;
			Connection& operator=(const Connection&) = delete;
			~Connection();

			// Results
			enum e_result { OK = 0, FAILED = 1, INTERRUPTED = 2 };

			// Methods
			int			open(std::string& error);
			void		close();
			bool		is_open() const;
			int			request(const std::string& method, const std::string& path, const std::string& body, Http::Response& response, std::string& error);
			int			call(const std::string& method, const std::string& path, const Json& body, Json& result, std::string& error);
			int			stream(const std::string& path, const std::function<void(const std::string&)>& on_data, std::string& error);
			int			upgrade(const std::string& path, std::string& rest, std::string& error);
			int			fd() const;
			std::string	target() const;
			Http::Headers auth_headers() const;

		private:

			int			_fd = -1;

			int			connect_socket(std::string& error);
			int			send_all(const std::string& data, std::string& error);
			int			receive(std::string& buffer, std::string& error);
			int			read_response(std::string& buffer, Http::Response& response, std::string& error);

	};

	extern Connection connection;

#pragma endregion

#pragma region "Output"

	namespace Output {

		bool		colors();
		std::string	color(const std::string& text, const char *code);
		std::string	state_color(const std::string& state);
		void		error(const std::string& message);
		void		print(const std::string& text);
		void		status_table(const Json& processes);
		int			results(const Json& result);
		std::string	display_name(const Json& process);

	}

#pragma endregion

#pragma region "Commands"

	int							command_execute(const std::vector<std::string>& words, bool interactive);
	std::vector<std::string>	command_names();
	void						command_help(const std::string& name);

#pragma endregion

#pragma region "Attach"

	int		attach_process(const std::string& name);

#pragma endregion

#pragma region "Shell"

	int							shell_run();
	std::vector<std::string>	shell_complete(const std::vector<std::string>& words);
	std::vector<std::string>	shell_targets(bool with_all);
	void						shell_set_editor(const std::string& mode);

#pragma endregion
