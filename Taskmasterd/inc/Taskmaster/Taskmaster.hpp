#pragma once

#pragma region "Includes"

	#include "Utils/Utils.hpp"
	#include "Config/Config.hpp"
	#include "Logging/TaskmasterLog.hpp"
	#include "Taskmaster/Pidlock.hpp"
	#include "Programs/Program.hpp"
	#include "Programs/Group.hpp"
	#include "Servers/UnixServer.hpp"
	#include "Servers/InetServer.hpp"
	#include "Servers/HttpServer.hpp"
	#include "Loop/Signal.hpp"
	#include "Loop/Epoll.hpp"
	#include "Loop/Event.hpp"
	
	#include <iostream>															// std::cout, std::cerr
	#include <cstdint>															// uint8_t, uint16_t
	#include <climits>															// LONG_MIN, LONG_MAX
	#include <map>																// std::unordered_map
	#include <vector>															// std::vector
	#include <list>																// std::list

#pragma endregion

#pragma region "Version"

	#define TASKMASTER_VERSION "1.0"

#pragma endregion

#pragma region "Command Result"

	struct CommandResult {
		std::string	name;
		bool		ok;
		std::string	message;
	};

#pragma endregion

#pragma region "Reload Result"

	struct ReloadResult {
		std::vector<std::string>	added;
		std::vector<std::string>	changed;
		std::vector<std::string>	removed;
	};

#pragma endregion

#pragma region "Taskmaster"

	class Taskmaster {

		public:

			// Constructors
			Taskmaster();
			Taskmaster(const Taskmaster&) = delete;
			Taskmaster(Taskmaster&&) = delete;
			~Taskmaster() = default;

			// Overloads
			Taskmaster& operator=(const Taskmaster&) = delete;
			Taskmaster& operator=(Taskmaster&&) = delete;

			// --- VARIABLES ---

			// Configuration
			bool								nodaemon;
			bool								silent;
			std::string							user;
			uid_t								run_uid = 0;					// User that taskmasterd runs as (after dropping privileges)
			uint16_t							umask;
			std::string							directory;
			std::string							directory_unexpanded;
			std::string							logfile;
			uint32_t							logfile_maxbytes;
			uint16_t							logfile_backups;
			bool								logfile_syslog;
			uint8_t								loglevel;
			std::string							pidfile;
			std::string							identifier;
			std::string							childlogdir;
			bool								strip_ansi;
			bool								nocleanup;
			uint16_t							minfds;
			uint16_t							minprocs;
			std::map<std::string, std::string>	environment;
			std::string							section;
			std::list<Program>					programs;						// list: the addresses of the programs never change
			std::vector<Group>					groups;
			std::list<Program>					reload_programs;
			std::unordered_map <int, Process *>	processes;
			bool								root_warning = true;
			ReloadResult						last_reload;

			// Servers
			UnixServer							unix_server;
			InetServer							inet_server;
			HttpServer							http;

			// Taskmaster
			bool								running;
			bool								shutting_down;
			pid_t								pid;
			Pidlock								pidlock;
			Epoll								epoll;
			Event								event;
			std::vector<std::string>			status_names;

			// --- METHODS ---

			// Configuration
			void		initialize();

			// Reload
			void		reload();
			void		process_reload();

			// Control
			void						autostart();
			int							state_machine();
			void						shutdown();
			bool						shutdown_done() const;
			std::vector<Process*>		all_processes();
			std::vector<Process*>		find_processes(const std::string& target, std::string& error);
			std::vector<CommandResult>	command(const std::string& action, const std::string& target);

			// Taskmaster
			int			drop_privileges();
			int			daemonize();
			void		cleanup(bool silent = false, bool is_child = false);

		private:
		
			// --- METHODS ---

			// Configuration
			std::string	validate_directory(const std::string& key, ConfigParser::ConfigEntry *entry);
			std::string	validate_boolean(const std::string& key, ConfigParser::ConfigEntry *entry);
			std::string	validate_number(const std::string& key, ConfigParser::ConfigEntry *entry, long min = 0, long max = LONG_MAX);
			std::string	validate_umask(const std::string& key, ConfigParser::ConfigEntry *entry);
			std::string	validate_user(const std::string& key, ConfigParser::ConfigEntry *entry);
			std::string	validate_logfile(const std::string& key, ConfigParser::ConfigEntry *entry, const std::string& dir);
			std::string	validate_size(const std::string& key, ConfigParser::ConfigEntry *entry);
			std::string	validate_loglevel(const std::string& key, ConfigParser::ConfigEntry *entry);
			std::string	validate_pidfile(const std::string& key, ConfigParser::ConfigEntry *entry, const std::string& dir);
			std::string	validate_childlogdir(const std::string& key, ConfigParser::ConfigEntry *entry, const std::string& dir);
			std::string	validate_minfds(const std::string& key, ConfigParser::ConfigEntry *entry);
			std::string	validate_minprocs(const std::string& key, ConfigParser::ConfigEntry *entry);
			std::string	validate(const std::string& key, ConfigParser::ConfigEntry *entry);
			std::string	expand_vars(std::map<std::string, std::string>& env, const std::string& key);

			// Reload
			void		reload_program(Program& existing, Program& updated, std::vector<Process*>& to_start);
			void		remove_program(Program& program);
			void		remove_process(Process& proc);
		public:
			void		cleanup_removed();
		private:

	};

#pragma endregion
	
#pragma region "Variables"

	extern Taskmaster tskm;

#pragma endregion
