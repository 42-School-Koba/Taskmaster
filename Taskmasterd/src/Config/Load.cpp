#pragma region "Includes"

	#include "Taskmaster/Taskmaster.hpp"

	#include <cstring>															// strerror()
	#include <fstream>															// std::ifstream
	#include <sstream>															// std::istringstream
	#include <iterator>															// std::istreambuf_iterator
	#include <iostream>															// std::cerr()

#pragma endregion

#pragma region "Merged Options"

	void ConfigParser::merge_options(const ConfigOptions& Options) {
		if (Options.options.find_first_of('n') != std::string::npos) sections["taskmasterd"]["nodaemon"].value			= Options.nodaemon;
		if (Options.options.find_first_of('s') != std::string::npos) sections["taskmasterd"]["silent"].value			= Options.silent;
		if (Options.options.find_first_of('u') != std::string::npos) sections["taskmasterd"]["user"].value				= Options.user;
		if (Options.options.find_first_of('m') != std::string::npos) sections["taskmasterd"]["umask"].value				= Options.umask;
		if (Options.options.find_first_of('d') != std::string::npos) sections["taskmasterd"]["directory"].value			= Options.directory;
		if (Options.options.find_first_of('l') != std::string::npos) sections["taskmasterd"]["logfile"].value			= Options.logfile;
		if (Options.options.find_first_of('y') != std::string::npos) sections["taskmasterd"]["logfile_maxbytes"].value	= Options.logfile_maxbytes;
		if (Options.options.find_first_of('z') != std::string::npos) sections["taskmasterd"]["logfile_backups"].value	= Options.logfile_backups;
		if (Options.options.find_first_of('e') != std::string::npos) sections["taskmasterd"]["loglevel"].value			= Options.loglevel;
		if (Options.options.find_first_of('j') != std::string::npos) sections["taskmasterd"]["pidfile"].value			= Options.pidfile;
		if (Options.options.find_first_of('i') != std::string::npos) sections["taskmasterd"]["identifier"].value		= Options.identifier;
		if (Options.options.find_first_of('q') != std::string::npos) sections["taskmasterd"]["childlogdir"].value		= Options.childlogdir;
		if (Options.options.find_first_of('t') != std::string::npos) sections["taskmasterd"]["strip_ansi"].value		= Options.strip_ansi;
		if (Options.options.find_first_of('k') != std::string::npos) sections["taskmasterd"]["nocleanup"].value			= Options.nocleanup;
		if (Options.options.find_first_of('a') != std::string::npos) sections["taskmasterd"]["minfds"].value			= Options.minfds;
		if (Options.options.find_first_of('p') != std::string::npos) sections["taskmasterd"]["minprocs"].value			= Options.minprocs;
	}

#pragma endregion

#pragma region "Load File"

	void ConfigParser::load_file(const std::string& filePath) {
		std::string configFile = filePath;

		if (configFile.empty()) {
			const std::string candidates[] = {
				"../etc/taskmasterd.conf",
				"../taskmasterd.conf",
				"taskmasterd.conf",
				"etc/taskmasterd.conf",
				"/etc/taskmasterd.conf",
				"/etc/taskmaster/taskmasterd.conf"
			};

			for (const auto& path : candidates) {
				configFile = Utils::expand_path(path, "", true, false);
				if (!configFile.empty()) break;
			}
		} else configFile = Utils::expand_path(configFile, "", true, false);

		mainConfigFile = configFile;
		file_loaded = false;

		sections.clear();
		currentSection.clear();
		Utils::errors.clear();
		Utils::errors_maxLevel = order = 0;
		in_environment = false;

		if (configFile.empty()) {
			if (!in_reloading)	Log.warning("Tasksmasterd: no configuration file found, running without a configuration file");
			else				Log.warning("Tasksmasterd: no configuration file found, skipping program reload");
			return;
		}

		std::ifstream file(configFile);
		if (!file.is_open()) {
			Log.error("Taskmasterd: cannot open config file: " + configFile + " - " + strerror(errno));
			if (!in_reloading) Log.warning("Tasksmasterd: running without a configuration file");
			return;
		}

		// A binary file (it has NUL bytes) is not a configuration
		std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		if (content.find('\0') != std::string::npos) {
			Utils::error_add(configFile, "not a text file", CRITICAL, 0, order);
			Log.error("Taskmasterd: " + configFile + " is not a text file");
			return;
		}
		std::istringstream stream(content);

		file_loaded = true;

		std::string	line;
		int			lineNumber = 0;
		bool		invalidSection = false;

		while (std::getline(stream, line)) { lineNumber++; order += 7;
			bool start_space = (!line.empty() && isspace(line[0]));
			if ((line = Utils::trim(Utils::remove_comments(line))).empty()) continue;

			if		(is_section(line) && currentSection == "include")	invalidSection = include_process(configFile);
			if		(is_section(line))									invalidSection = section_parse(line, lineNumber, configFile);
			else if	(!invalidSection)									invalidSection = key_parse(line, lineNumber, configFile, start_space) == 2;
		}

		if (currentSection == "include")								include_process(configFile);

		return;
	}

#pragma endregion

#pragma region "Load"

	int ConfigParser::load(int argc, char **argv) {
		int result = 0;

		originalWorkingDir = Utils::expand_path(".", "", true, false);

		ConfigOptions Options;
		if ((result = Options.parse(argc, argv))) return (result);

		if (Options.configuration.empty() && is_root) {
			Log.warning("Taskmasterd: running as root and searching for a configuration file in default locations (including the current directory). You probably want to specify a \"-c\" argument with an absolute path to a configuration file for improved security");
			Utils::errors_maxLevel = WARNING;
		}

		load_file(Options.configuration);

		// Without [taskmasterd] (a file with only programs, or not a configuration at all) its default values are used
		auto& daemon_section = sections["taskmasterd"];
		for (const auto& [key, value] : defaultValues["taskmasterd"]) {
			if (daemon_section.count(key)) continue;
			ConfigEntry entry;
			entry.value = value;
			entry.filename = mainConfigFile;
			entry.line = 0;
			entry.order = order++;
			daemon_section[key] = entry;
		}

		merge_options(Options);

		tskm.initialize();

		Utils::error_print();
		if (Utils::errors.size() || Utils::errors_maxLevel > DEBUG)	{
			if (Utils::errors_maxLevel == WARNING)				Log.warning ("Taskmasterd: configuration loaded with warnings");
			if (Utils::errors_maxLevel == ERROR)				Log.error ("Taskmasterd: configuration loaded with errors");
			if (Utils::errors_maxLevel == CRITICAL) { result = 2;
				if (!tskm.nodaemon || tskm.silent)	std::cerr << "Error: critical errors in the configuration file" << std::endl;
				else											Log.critical ("Taskmasterd: configuration loaded with critical errors");
			}
		} else													Log.info("Taskmasterd: configuration loaded");

		Log.set_logfile_maxbytes(tskm.logfile_maxbytes);
		Log.set_logfile_backups(tskm.logfile_backups);
		Log.set_logfile_level(tskm.loglevel);
		Log.set_logfile_syslog(tskm.logfile_syslog);
		Log.set_logfile_stdout(tskm.nodaemon && !tskm.silent);

		return(result);
	}

#pragma endregion

#pragma region "Reload"

	int ConfigParser::reload() {
		int result = 0;

		chdir(originalWorkingDir.c_str());
		in_reloading = true;
		load_file(mainConfigFile);

		if (!file_loaded) return (1);											// A valid file without programs removes them all

		tskm.reload();

		Utils::error_print();
		if (Utils::errors.size() || Utils::errors_maxLevel > DEBUG)	{
			if (Utils::errors_maxLevel == WARNING)		  Log.warning	("configuration reloaded with warnings. Review recommended");
			if (Utils::errors_maxLevel == ERROR)		  Log.error		("configuration reloaded with errors");
			if (Utils::errors_maxLevel == CRITICAL) 	{ Log.critical	("configuration reloaded with critical errors"); result = 2; }
		} else											  Log.info("configuration reloaded successfully");

		if (chdir((tskm.directory.empty()) ? "/" : tskm.directory.c_str())) Log.warning("Taskmasterd: failed to change directory to " + tskm.directory);

		tskm.process_reload();

		return(result);
	}

#pragma endregion
