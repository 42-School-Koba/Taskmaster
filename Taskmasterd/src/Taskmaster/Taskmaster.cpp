#pragma region "Includes"

	#include "Taskmaster/Taskmaster.hpp"

	#include <cstring>															// strerror()
	#include <algorithm>														// std::find_if()
	#include <sstream>															// std::ostringstream
	#include <iomanip>															// std::setw(), std::setfill()
	#include <filesystem>														// std::filesistem::path()
	#include <pwd.h>															// struct passwd, getpwuid()
	#include <grp.h>															// initgroups()
	#include <unistd.h>															// gethostname(), fork(), setsid(), chdir(), close(), getpid(), setuid(), setgid()
	#include <sys/stat.h>														// umask()

#pragma endregion

#pragma region "Variables"

	Taskmaster tskm;

#pragma endregion

#pragma region "Constructors"

	Taskmaster::Taskmaster() :
		section("taskmasterd"),
		root_warning(false),
		running(true),
		shutting_down(false),
		pid(0)
	{
		status_names = {
			"STOPPED",		// 0
			"STARTING",		// 1
			"RUNNING",		// 2
			"BACKOFF",		// 3
			"STOPPING",		// 4
			"EXITED",		// 5
			"FATAL",		// 6
			"UNKNOWN",		// 7
		};
	}

#pragma endregion

#pragma region "Configuration"

	#pragma region "Validate Helpers"

		#pragma region "Directory"

			std::string Taskmaster::validate_directory(const std::string& key, ConfigParser::ConfigEntry *entry) {
				if (key.empty() || !entry) return {};

				std::string default_dir = Utils::expand_path(".", "", true, false);
				if (!entry->value.empty() && entry->value != "do not change") {
					if (!Utils::valid_path(Utils::expand_path(entry->value, "", true, false), "", true)) {
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": invalid path - " + std::string(strerror(errno)), ERROR, entry->line, entry->order + 2);
						if (!Utils::valid_path(default_dir, "", true)) {
							Utils::error_add(entry->filename, "[" + section + "] " + key + ": failed to use default value - " + std::string(strerror(errno)), CRITICAL, entry->line, entry->order + 3);
							entry->value = "";
						}else {
							entry->value = default_dir;
							Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + ((entry->value.empty()) ? "current directory" : entry->value), WARNING, 0, entry->order + 4);
						}
					}
				} else {
					if (entry->value.empty()) {
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": empty value", ERROR, entry->line, entry->order + 2);
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + ((entry->value.empty()) ? "current directory" : entry->value), WARNING, 0, entry->order + 3);
						entry->value = default_dir;
					}
					if (!Utils::valid_path(default_dir, "", true)) {
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": failed to use default value - " + std::string(strerror(errno)), CRITICAL, entry->line, entry->order + 4);
						entry->value = "";
					}
					else entry->value = default_dir;
				}

				return (entry->value);
			}

		#pragma endregion

		#pragma region "Boolean"

			std::string Taskmaster::validate_boolean(const std::string& key, ConfigParser::ConfigEntry *entry) {
				if (key.empty() || !entry) return {};

				if (!Utils::valid_boolean(entry->value)) {
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": must be true or false", ERROR, entry->line, entry->order + 2);
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 3);
					entry->value = Config.defaultValues[section][key];
				}

				return (entry->value);
			}

		#pragma endregion

		#pragma region "Number"

			std::string Taskmaster::validate_number(const std::string& key, ConfigParser::ConfigEntry *entry, long min, long max) {
				if (key.empty() || !entry) return {};

				if (!Utils::valid_number(entry->value, min, max)) {
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": must be a value between " + std::to_string(min) + " and " + std::to_string(max), ERROR, entry->line, entry->order + 2);
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 3);
					entry->value = Config.defaultValues[section][key];
				}

				return (entry->value);
			}

		#pragma endregion

		#pragma region "Umask"

			std::string Taskmaster::validate_umask(const std::string& key, ConfigParser::ConfigEntry *entry) {
				if (key.empty() || !entry) return {};

				if (!Utils::valid_umask(entry->value)) {
				Utils::error_add(entry->filename, "[" + section + "] " + key + ": must be in octal format", ERROR, entry->line, entry->order + 2);
				Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 3);
				entry->value = Config.defaultValues[section][key];
			}

				return (entry->value);
			}

		#pragma endregion
		
		#pragma region "User"

			std::string Taskmaster::validate_user(const std::string& key, ConfigParser::ConfigEntry *entry) {
				if (key.empty() || !entry) return {};

				if (!Utils::valid_user(entry->value)) {
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": invalid user", ERROR, entry->line, entry->order + 2);
					entry->value = "";
				}

				return (entry->value);
			}

		#pragma endregion

		#pragma region "Logfile"

			std::string Taskmaster::validate_logfile(const std::string& key, ConfigParser::ConfigEntry *entry, const std::string& dir) {
				if (key.empty() || !entry) return {};

				if (Utils::toUpper(entry->value) != "NONE") {
					entry->value = Utils::expand_path(entry->value, dir);
					std::string default_val = Utils::expand_path(Config.defaultValues[section][key], dir);
					if (!Utils::valid_path(entry->value, dir, false, false, false, true)) {
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": invalid path - " + std::string(strerror(errno)), ERROR, entry->line, entry->order + 2);
						if (entry->value != default_val) {
							Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 3);
							entry->value = default_val;
							if (!Utils::valid_path(entry->value, dir, false, false, false, true)) {
								Utils::error_add(entry->filename, "[" + section + "] " + key + ": failed to use default value - " + std::string(strerror(errno)), ERROR, entry->line, entry->order + 4);
								entry->value = "NONE";
							}
						} else entry->value = "NONE";
					}
				}

				return (entry->value);
			}

		#pragma endregion

		#pragma region "Size"

			std::string Taskmaster::validate_size(const std::string& key, ConfigParser::ConfigEntry *entry) {
				if (key.empty() || !entry) return {};

				long bytes = Utils::parse_size(entry->value);
				if (bytes == -1 || !Utils::valid_number(std::to_string(bytes), 0, 1024 * 1024 * 1024)) {
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": must be a value between 0 bytes and 1024 MB", ERROR, entry->line, entry->order + 2);
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 3);
					entry->value = Config.defaultValues[section][key];
				}

				return (entry->value);
			}

		#pragma endregion

		#pragma region "Log Level"

			std::string Taskmaster::validate_loglevel(const std::string& key, ConfigParser::ConfigEntry *entry) {
				if (key.empty() || !entry) return {};

				if (!Utils::valid_loglevel(entry->value)) {
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": must be one of: DEBUG, INFO, WARNING, ERROR, CRITICAL", ERROR, entry->line, entry->order + 2);
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 3);
					entry->value = Config.defaultValues[section][key];
				}

				return (entry->value);
			}

		#pragma endregion

		#pragma region "Pidfile"

			std::string Taskmaster::validate_pidfile(const std::string& key, ConfigParser::ConfigEntry *entry, const std::string& dir) {
				if (key.empty() || !entry) return {};

				entry->value = Utils::expand_path(entry->value, dir);
				std::string default_val = Utils::expand_path(Config.defaultValues[section][key], dir);
				if (!Utils::valid_path(entry->value, dir)) {
					if (entry->value != default_val) {
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": invalid path - " + std::string(strerror(errno)), ERROR, entry->line, entry->order + 2);
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 3);
						entry->value = default_val;
						if (!Utils::valid_path(entry->value, dir)) {
							Utils::error_add(entry->filename, "[" + section + "] " + key + ": failed to use default value - " + std::string(strerror(errno)), CRITICAL, entry->line, entry->order + 4);
						}
					} else Utils::error_add(entry->filename, "[" + section + "] " + key + ": invalid path - " + std::string(strerror(errno)), CRITICAL, entry->line, entry->order + 2);
				}

				return (entry->value);
			}

		#pragma endregion

		#pragma region "Childlogdir"

			std::string Taskmaster::validate_childlogdir(const std::string& key, ConfigParser::ConfigEntry *entry, const std::string& dir) {
				if (key.empty() || !entry) return {};

				entry->value = Utils::expand_path(entry->value, dir, true, false);
				std::string default_val = Utils::expand_path(Config.defaultValues[section][key], dir);
				if (!Utils::valid_path(entry->value, dir, true)) {
					if (entry->value != default_val) {
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": invalid path - " + std::string(strerror(errno)), ERROR, entry->line, entry->order + 2);
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 3);
						entry->value = default_val;
						if (!Utils::valid_path(entry->value, dir, true)) {
							Utils::error_add(entry->filename, "[" + section + "] " + key + ": failed to use default value - " + std::string(strerror(errno)), ERROR, entry->line, entry->order + 4);
							entry->value = "NONE";
						}
					} else {
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": invalid path - " + std::string(strerror(errno)), ERROR, entry->line, entry->order + 2);
						entry->value = "NONE";
					}
				}
				if (entry->value != "NONE") entry->value = Utils::expand_path(entry->value, dir, true, false);

				return (entry->value);
			}

		#pragma endregion

		#pragma region "Minfds"

			std::string Taskmaster::validate_minfds(const std::string& key, ConfigParser::ConfigEntry *entry) {
				if (key.empty() || !entry) return {};

				if (!Utils::valid_number(entry->value, 1, 65535)) {
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": must be a value between 1 and 65535", ERROR, entry->line, entry->order + 2);
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 3);
					entry->value = Config.defaultValues[section][key];
				}
				if (Utils::parse_fd_limit(static_cast<uint16_t>(std::stoul(entry->value)))) {
					if (std::stoul(entry->value) > std::stoul(Config.defaultValues[section][key])) {
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": limit could not be applied - system limit too low or insufficient permissions", ERROR, entry->line, entry->order + 4);
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 5);
						entry->value = Config.defaultValues[section][key];
						if (Utils::parse_fd_limit(static_cast<uint16_t>(std::stoul(entry->value)))) {
							Utils::error_add(entry->filename, "[" + section + "] " + key + ": limit could not be applied - system limit too low or insufficient permissions", CRITICAL, entry->line, entry->order + 6);
						}
					} else Utils::error_add(entry->filename, "[" + section + "] " + key + ": limit could not be applied - system limit too low or insufficient permissions", CRITICAL, entry->line, entry->order + 5);
				}

				return (entry->value);
			}

		#pragma endregion

		#pragma region "Minprocs"

			std::string Taskmaster::validate_minprocs(const std::string& key, ConfigParser::ConfigEntry *entry) {
				if (key.empty() || !entry) return {};

				if (!Utils::valid_number(entry->value, 1, 65535)) {
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": must be a value between 1 and 65535", ERROR, entry->line, entry->order + 2);
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 3);
					entry->value = Config.defaultValues[section][key];
				}
				if (Utils::parse_process_limit(static_cast<uint16_t>(std::stoul(entry->value)))) {
					if (std::stoul(entry->value) > std::stoul(Config.defaultValues[section][key])) {
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": limit could not be applied - system limit too low or insufficient permissions", ERROR, entry->line, entry->order + 4);
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 5);
						entry->value = Config.defaultValues[section][key];
						if (Utils::parse_process_limit(static_cast<uint16_t>(std::stoul(entry->value)))) {
							Utils::error_add(entry->filename, "[" + section + "] " + key + ": limit could not be applied - system limit too low or insufficient permissions", CRITICAL, entry->line, entry->order + 6);
						}
					} else Utils::error_add(entry->filename, "[" + section + "] " + key + ": limit could not be applied - system limit too low or insufficient permissions", CRITICAL, entry->line, entry->order + 5);
				}

				return (entry->value);
			}

		#pragma endregion

	#pragma endregion

	#pragma region "Validate"

		std::string Taskmaster::validate(const std::string& key, ConfigParser::ConfigEntry *entry) {
			if (key.empty() || !entry) return {};

			static std::string dir = "";

			if (key == "directory")			dir = validate_directory(key, entry);

			if (key == "nodaemon")			validate_boolean(key, entry);
			if (key == "silent")			validate_boolean(key, entry);
			if (key == "strip_ansi")		validate_boolean(key, entry);
			if (key == "nocleanup")			validate_boolean(key, entry);

			if (key == "umask")				validate_umask(key, entry);
			if (key == "user")				validate_user(key, entry);

			if (key == "logfile")			validate_logfile(key, entry, dir);
			if (key == "logfile_maxbytes")	validate_size(key, entry);
			if (key == "logfile_backups")	validate_number(key, entry, 0, 1000);
			if (key == "logfile_syslog")	validate_boolean(key, entry);
			if (key == "loglevel")			validate_loglevel(key, entry);

			if (key == "pidfile")			validate_pidfile(key, entry, dir);
			if (key == "childlogdir")		validate_childlogdir(key, entry, dir);

			if (key == "minfds")			validate_minfds(key, entry);
			if (key == "minprocs")			validate_minprocs(key, entry);

			return (entry->value);
		}

	#pragma endregion

	#pragma region "Expand Vars"

		std::string Taskmaster::expand_vars(std::map<std::string, std::string>& env, const std::string& key) {
			if (key.empty()) return {};

			ConfigParser::ConfigEntry *entry = Config.get_value_entry(section, key);
			if (!entry) return {};

			try {
				entry->value = Utils::environment_expand(env, entry->value);
				if (key == "environment") {
					if (!Utils::environment_validate(entry->value)) {
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": invalid variable format", ERROR, entry->line, entry->order + 1);
						entry->value = "";
					} else Utils::environment_add_batch(env, entry->value);
				} else {
					entry->value = Utils::remove_quotes(entry->value);
					if (entry->value.empty() && key != "directory") {
						std::string default_value = Config.defaultValues[section][key];
						if (key == "user" && default_value == "do not switch") default_value = "current user";
						if (key == "logfile" && default_value == "taskmasterd.log") default_value = Utils::expand_path(default_value);
						if (key == "pidfile" && default_value == "taskmasterd.pid") default_value = Utils::expand_path(default_value);
						if (default_value.empty()) default_value = Config.defaultValues[section][key];
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": empty value", ERROR, entry->line, entry->order);
						Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + default_value, WARNING, entry->line, entry->order + 1);
						entry->value = Config.defaultValues[section][key];
					}
				}
			}
			catch(const std::exception& e) {
				Utils::error_add(entry->filename, "[" + section + "] " + key + ": unclosed quote or unfinished escape sequence", ERROR, entry->line, entry->order);
				if (key != "environment" && key != "user") {
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 1);
					entry->value = Config.defaultValues[section][key];
				} else if (key == "environment") entry->value = "";
			}

			return (validate(key, entry));
		}

	#pragma endregion

	#pragma region "Initialize"

		void Taskmaster::initialize() {
			std::string configFile;

			ConfigParser::ConfigEntry *entry = Config.get_value_entry(section, "directory");
			if (!entry)	configFile = Utils::expand_path(".", "", true, false);
			else		configFile = entry->filename;

			Utils::environment_initialize(environment);

			std::string HERE		= Utils::environment_get(environment, "HERE");
			std::string HOST_NAME	= Utils::environment_get(environment, "HOST_NAME");

			char hostname[255];
			Utils::environment_add(environment, "HOST_NAME", (!gethostname(hostname, sizeof(hostname))) ? std::string(hostname) : "unknown");
			if (!configFile.empty()) Utils::environment_add(environment, "HERE", std::filesystem::path(configFile).parent_path());

			directory_unexpanded	= expand_vars(environment, "directory");
			directory				= Utils::expand_path(directory_unexpanded, "", true, false);
			nodaemon				= Utils::parse_boolean(expand_vars(environment, "nodaemon"));
			silent					= Utils::parse_boolean(expand_vars(environment, "silent"));
			user					= expand_vars(environment, "user");
			umask					= static_cast<uint16_t>(std::stoi(expand_vars(environment, "umask"), nullptr, 8));
			logfile					= expand_vars(environment, "logfile");
			logfile_maxbytes		= Utils::parse_size(expand_vars(environment, "logfile_maxbytes"));
			logfile_backups			= Utils::parse_number(expand_vars(environment, "logfile_backups"), 0, 1000, 10);
			logfile_syslog			= Utils::parse_boolean(expand_vars(environment, "logfile_syslog"));
			loglevel				= Utils::parse_loglevel(expand_vars(environment, "loglevel"));
			pidfile					= expand_vars(environment, "pidfile");
			childlogdir				= expand_vars(environment, "childlogdir");
			strip_ansi				= Utils::parse_boolean(expand_vars(environment, "strip_ansi"));
			nocleanup				= Utils::parse_boolean(expand_vars(environment, "nocleanup"));
			minfds					= Utils::parse_number(expand_vars(environment, "minfds"), 1, 65535, 1024);
			minprocs				= Utils::parse_number(expand_vars(environment, "minprocs"), 1, 10000, 200);
			identifier				= expand_vars(environment, "identifier");

			if (HERE.empty())		Utils::environment_del(environment, "HERE");
			else					Utils::environment_add(environment, "HERE", HERE);
			if (HOST_NAME.empty())	Utils::environment_del(environment, "HOST_NAME");
			else					Utils::environment_add(environment, "HOST_NAME", HOST_NAME);

			expand_vars(environment, "environment");

			// User: as root, taskmasterd switches to it after loading the configuration (like supervisor)
			run_uid = geteuid();
			if (Utils::toLower(user) != "do not switch") {
				uid_t uid;
				if (Utils::find_user(user, uid)) {
					if (run_uid == 0) run_uid = uid;
					else if (uid != run_uid) {
						ConfigParser::ConfigEntry *user_entry = Config.get_value_entry(section, "user");
						std::string file = (user_entry) ? user_entry->filename : configFile;
						Utils::error_add(file, "[" + section + "] user: cannot drop privileges to '" + user + "', not running as root", ERROR, (user_entry) ? user_entry->line : 0, (user_entry) ? user_entry->order + 2 : 0);
						user = "do not switch";
					}
				}
			} else if (run_uid == 0) {
				Log.warning("Taskmasterd: running as root, privileges were not dropped because no user is specified in the configuration file. Add 'user=root' to silence this warning");
			}

			// Initialize Servers
			unix_server.initialize();
			inet_server.initialize();

			// Add Programs
			for (auto& [program, keys] : Config.sections) {
				if (program.substr(0, 8) == "program:") {
					programs.emplace_back(program);
				}
			}

			// Add Groups
			for (auto& [group, keys] : Config.sections) {
				if (group.substr(0, 6) == "group:") {
					bool add_group = false;
					ConfigParser::ConfigEntry *g_entry = Config.get_value_entry(group, "programs");
					if (g_entry->value.empty()) continue;

					std::vector<std::string> program_names = Utils::toVector(g_entry->value, ",");

					for (const auto& program_name : program_names) {
						auto it = std::find_if(programs.begin(), programs.end(), [&program_name](const auto& program) { return (program.name == program_name); });

						if		(it == programs.end())	Utils::error_add(g_entry->filename, "[" + group + "] programs: program '" + program_name + "' not found", ERROR, g_entry->line, g_entry->order);
						else if	(!it->disabled)			add_group = true;
					}

					if (add_group) groups.emplace_back(group);
				}
			}

			if (root_warning) Log.warning("Taskmasterd: some programs have no 'user' set in the configuration file and will run as root. Add 'user=root' to silence this warning");
		}

	#pragma endregion

	#pragma region "Reload"

		void Taskmaster::reload() {
			if (Config.sections.empty()) return;

			root_warning = false;
			reload_programs.clear();
			groups.clear();

			size_t program_count = 0;
			for (auto& [program, keys] : Config.sections) {
				if (program.substr(0, 8) == "program:" && program.length() > 8) {
					reload_programs.emplace_back(program);
					program_count++;
				}
			}

			Log.debug("found " + std::to_string(program_count) + " programs in configuration");

			for (auto& [group, keys] : Config.sections) {
				if (group.substr(0, 6) == "group:") {
					bool add_group = false;
					ConfigParser::ConfigEntry *g_entry = Config.get_value_entry(group, "programs");
					if (g_entry->value.empty()) continue;

					std::vector<std::string> program_names = Utils::toVector(g_entry->value, ",");

					for (const auto& program_name : program_names) {
						auto it = std::find_if(reload_programs.begin(), reload_programs.end(), [&program_name](const auto& program) { return (program.name == program_name); });

						if		(it == reload_programs.end())	Utils::error_add(g_entry->filename, "[" + group + "] programs: program '" + program_name + "' not found", ERROR, g_entry->line, g_entry->order);
						else if	(!it->disabled)					add_group = true;
					}

					if (add_group) groups.emplace_back(group);
				}
			}

			if (root_warning) Log.warning("Taskmasterd: some programs have no 'user' set in the configuration file and will run as root. Add 'user=root' to silence this warning");
		}

	#pragma endregion

#pragma endregion

#pragma region "Reload"

	#pragma region "Remove Process"

		// Stops a process that is no longer in the configuration. cleanup_removed() deletes it when it is not alive
		void Taskmaster::remove_process(Process& proc) {
			std::string message;

			proc.removing = true;
			proc.autostart = false;
			if (proc.is_running() || proc.status == ProcessState::BACKOFF) proc.stop(message);
		}

	#pragma endregion

	#pragma region "Remove Program"

		void Taskmaster::remove_program(Program& program) {
			program.removing = true;
			for (auto& proc : program.processes) remove_process(proc);
		}

	#pragma endregion

	#pragma region "Reload Program"

		// Applies the new configuration of a program that already exists. Unchanged processes are not touched
		void Taskmaster::reload_program(Program& existing, Program& updated, std::vector<Process*>& to_start) {
			bool		changed = false;
			uint16_t	old_count = static_cast<uint16_t>(existing.processes.size());
			uint16_t	new_count = static_cast<uint16_t>(updated.processes.size());

			existing.section = updated.section;
			existing.groups = updated.groups;
			existing.numprocs = updated.numprocs;
			existing.numprocs_start = updated.numprocs_start;

			// Processes in both configurations
			for (uint16_t i = 0; i < old_count && i < new_count; ++i) {
				Process& proc = existing.processes[i];
				Process& next = updated.processes[i];

				if (proc.removing) {
					// It was being removed by a previous reload and comes back
					proc.removing = false;
					proc.apply_config(next, strip_ansi);
					changed = true;
					if (proc.is_alive())		{ std::string message; proc.restart(message); }
					else if (proc.autostart)	to_start.push_back(&proc);
					continue;
				}

				if (proc.same_config(next)) continue;

				changed = true;
				bool restart = proc.needs_restart(next);
				proc.apply_config(next, strip_ansi);

				if (restart) {
					Log.info("Taskmasterd: process '" + proc.name + "' changed, restarting");
					if (proc.is_alive())		{ std::string message; proc.restart(message); }
					else if (proc.autostart)	to_start.push_back(&proc);
				} else Log.info("Taskmasterd: process '" + proc.name + "' updated without restart");
			}

			// More processes: the new ones are added at the end
			for (uint16_t i = old_count; i < new_count; ++i) {
				existing.processes.push_back(std::move(updated.processes[i]));
				Process& proc = existing.processes.back();
				Log.info("Taskmasterd: process '" + proc.name + "' added");
				if (proc.autostart) to_start.push_back(&proc);
				changed = true;
			}

			// Fewer processes: the extra ones are stopped and deleted when they finish
			for (uint16_t i = new_count; i < old_count; ++i) {
				Process& proc = existing.processes[i];
				if (proc.removing) continue;
				Log.info("Taskmasterd: process '" + proc.name + "' removed");
				remove_process(proc);
				changed = true;
			}

			if (changed) last_reload.changed.push_back(existing.name);
		}

	#pragma endregion

	#pragma region "Process Reload"

		// Applies the configuration loaded by reload() to the running programs
		void Taskmaster::process_reload() {
			last_reload = ReloadResult();

			if (reload_programs.empty() && Config.sections.empty()) {
				Log.info("Taskmasterd: no configuration loaded, keeping existing programs unchanged");
				return;
			}

			std::vector<Process*> to_start;

			// Programs that are no longer in the configuration
			for (auto& program : programs) {
				if (program.removing) continue;

				auto it = std::find_if(reload_programs.begin(), reload_programs.end(), [&program](const Program& updated) { return (updated.name == program.name); });
				if (it != reload_programs.end()) continue;

				Log.info("Taskmasterd: program '" + program.name + "' removed");
				last_reload.removed.push_back(program.name);
				remove_program(program);
			}

			// Programs that exist and new programs
			for (auto it = reload_programs.begin(); it != reload_programs.end(); ) {
				Program& updated = *it;

				auto existing = std::find_if(programs.begin(), programs.end(), [&updated](const Program& program) { return (program.name == updated.name && !program.removing); });

				if (existing != programs.end() && !existing->disabled) {
					if (updated.disabled) {
						Log.warning("Taskmasterd: program '" + updated.name + "' has configuration errors, keeping the previous configuration");
						++it; continue;
					}

					reload_program(*existing, updated, to_start);
					++it; continue;
				}

				if (existing != programs.end()) remove_program(*existing);		// The old one had errors: it is replaced

				if (!updated.disabled) {
					Log.info("Taskmasterd: program '" + updated.name + "' added");
					last_reload.added.push_back(updated.name);
					for (auto& proc : updated.processes) if (proc.autostart) to_start.push_back(&proc);
				}

				auto next = std::next(it);
				programs.splice(programs.end(), reload_programs, it);			// The node is moved: the addresses of its processes do not change
				it = next;
			}

			reload_programs.clear();
			cleanup_removed();

			// Start in priority order
			std::stable_sort(to_start.begin(), to_start.end(), [](const Process *a, const Process *b) { return (a->priority < b->priority); });
			for (Process *proc : to_start) {
				std::string message;
				if (!proc->is_running()) proc->start(message);
			}

			if (last_reload.added.empty() && last_reload.changed.empty() && last_reload.removed.empty())
				Log.info("Taskmasterd: reload finished, no changes");
		}

	#pragma endregion

	#pragma region "Cleanup Removed"

		// Deletes the removed processes and programs that are no longer alive
		void Taskmaster::cleanup_removed() {
			for (auto it = programs.begin(); it != programs.end(); ) {
				Program& program = *it;

				// Removed processes are always at the end
				while (!program.processes.empty() && program.processes.back().removing && !program.processes.back().is_alive()) {
					Process& proc = program.processes.back();
					proc.close_fds();
					event.close_process(&proc);
					http.forget_process(&proc);
					program.processes.pop_back();
				}

				bool alive = false;
				for (auto& proc : program.processes) if (proc.is_alive()) { alive = true; break; }

				if (program.removing && !alive) {
					for (auto& proc : program.processes) { proc.close_fds(); event.close_process(&proc); http.forget_process(&proc); }
					it = programs.erase(it);
					continue;
				}

				++it;
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "Clean Up"

	void Taskmaster::cleanup(bool silent, bool is_child) {
		unix_server.close();
		inet_server.close();
		if (!is_child) pidlock.unlock();
		epoll.close();
		Signal::close();
		tskm.event.remove(Signal::signal_fd);
		if (!silent) Log.info("Taskmasterd: closed\n");
		Log.close();
		close(STDIN_FILENO);
		close(STDOUT_FILENO);
		close(STDERR_FILENO);
		event.remove_clients();
		Signal::set_default();
	}

#pragma endregion

#pragma region "Daemonize"

	// Switches to the user of [taskmasterd] when running as root. After this it cannot become root again
	int Taskmaster::drop_privileges() {
		if (geteuid() != 0 || run_uid == 0) return (0);

		struct passwd *pw = getpwuid(run_uid);
		if (!pw) { Log.critical("Taskmasterd: cannot drop privileges, there is no user with uid " + std::to_string(run_uid)); return (1); }

		std::string	name = pw->pw_name;
		std::string	home = pw->pw_dir;
		gid_t		gid = pw->pw_gid;

		if (initgroups(name.c_str(), gid))	{ Log.critical("Taskmasterd: cannot drop privileges, initgroups() failed - " + std::string(strerror(errno)));	return (1); }
		if (setgid(gid))					{ Log.critical("Taskmasterd: cannot drop privileges, setgid() failed - " + std::string(strerror(errno)));		return (1); }
		if (setuid(run_uid))				{ Log.critical("Taskmasterd: cannot drop privileges, setuid() failed - " + std::string(strerror(errno)));		return (1); }
		if (setuid(0) == 0 || geteuid() == 0) { Log.critical("Taskmasterd: privileges could be regained after dropping them"); return (1); }

		// The variables of the new user, for taskmasterd (paths with ~ in a reload) and for the processes
		setenv("HOME", home.c_str(), 1);
		setenv("USER", name.c_str(), 1);
		setenv("LOGNAME", name.c_str(), 1);
		Utils::environment_add(environment, "HOME", home);
		Utils::environment_add(environment, "USER", name);
		Utils::environment_add(environment, "LOGNAME", name);

		Log.info("Taskmasterd: privileges dropped to user " + name + " (uid: " + std::to_string(run_uid) + ", gid: " + std::to_string(gid) + ")");
		return (0);
	}

	int Taskmaster::daemonize() {

		if (!nodaemon) {
			// 1. fork()
			int pid = fork();
			if (pid < 0) {
				Log.critical("Daemon: first fork failed - " + std::string(strerror(errno)));
				return (1);
			}
			if (pid > 0) return (-1);
			Log.debug("Daemon: first fork completed");

			// 2. setsid()
			if (setsid() < 0) {
				Log.critical("Daemon: setsid() failed - " + std::string(strerror(errno)));
				return (1);
			}
			Log.debug("Daemon: setsid completed");

			// 3. fork()
			pid = fork();
			if (pid < 0) {
				Log.critical("Daemon: second fork failed - " + std::string(strerror(errno)));
				return (1);
			}
			if (pid > 0) return (-1);
			Log.debug("Daemon: second fork completed");

			// 4. close()
			close(STDIN_FILENO);
			close(STDOUT_FILENO);
			close(STDERR_FILENO);
			Log.debug("Daemon: standard file descriptors closed");

			Log.debug("Daemon: completed successfully");
		}

		// 5. umask()
		::umask(umask);
		std::ostringstream oss;
		oss << "Taskmasterd: umask set to " << std::oct << std::setw(3) << std::setfill('0') << umask;
		Log.debug(oss.str());

		// 6. chdir()
		std::string work_dir = (directory.empty()) ? "/" : directory;
		if (chdir(work_dir.c_str()))	Log.warning("Taskmasterd: failed to change directory to " + work_dir + " - " + std::string(strerror(errno)));
		else							Log.debug("Taskmasterd: working directory set to " + work_dir);

		// 7. flock()
		if (pidlock.lock(pidfile)) return (1);

		pid = getpid();

		return (0);
	}

#pragma endregion
