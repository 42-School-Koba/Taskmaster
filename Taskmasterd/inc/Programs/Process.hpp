#pragma once

#pragma region "Includes"

	#include "Logging/ProcessOutput.hpp"

	#include <string>															// std::string
	#include <cstdint>															// uint16_t, uint32_t, uint64_t
	#include <map>																// std::map
	#include <deque>															// std::deque
	#include <vector>															// std::vector
	#include <chrono>															// std::time_t
	#include <sys/types.h>														// pid_t

#pragma endregion

#pragma region "Enumerators"

	enum class ProcessState { STOPPED, STARTING, RUNNING, BACKOFF, STOPPING, EXITED, FATAL, UNKNOWN };

#pragma endregion

#pragma region "Status Event"

	struct StatusEvent {
		// Variables
		std::string						name;
		std::string						program_name;
		ProcessState					status;
		int								exit_code;
		std::time_t						event_time;

		// Constructors
		StatusEvent() = delete;
		StatusEvent(const std::string& _name, const std::string& _program_name, ProcessState _status, int _exit_code) : name(_name), program_name(_program_name), status(_status), exit_code(_exit_code), event_time(std::chrono::system_clock::to_time_t(std::chrono::system_clock::now())) {}
		StatusEvent(const StatusEvent&) = default;
		StatusEvent(StatusEvent&&) = default;
		~StatusEvent() = default;

		// Overloads
		StatusEvent& operator=(const StatusEvent&) = default;
		StatusEvent& operator=(StatusEvent&&) = default;

		// Methods
		std::string	to_string() const;
	};

#pragma endregion

#pragma region "Process"

	class Process {

		public:

			// Constructors
			Process();
			Process(const Process&) = default;
			Process(Process&&) = default;
			~Process() = default;

			// Overloads
			Process& operator=(const Process&) = default;
			Process& operator=(Process&&) = default;

			// --- CONFIGURATION ---
			std::string							name;
			std::string							directory;
			std::string							directory_unexpanded;
			std::string							command;
			std::vector<std::string>			arguments;
			uint16_t							priority;
			std::string							user;
			uint16_t 							umask;
			bool								autostart;
			uint16_t							startsecs;
			uint8_t								autorestart;
			uint8_t								startretries;
			std::vector<uint8_t>				exitcodes;
			uint8_t								stopsignal;
			uint16_t							stopwaitsecs;
			bool								stopasgroup;
			bool								killasgroup;
			bool								tty_mode;
			bool								redirect_stderr;
			std::string							stdout_logfile;
			uint32_t							stdout_logfile_maxbytes;
			uint16_t							stdout_logfile_backups;
			bool								stdout_logfile_syslog;
			std::string							stderr_logfile;
			uint32_t							stderr_logfile_maxbytes;
			uint16_t							stderr_logfile_backups;
			bool								stderr_logfile_syslog;
			std::string							serverurl;
			std::map<std::string, std::string>	environment;

			std::string							program_name;
			uint16_t							process_num;

			// --- RUNTIME ---
			pid_t								pid;
			ProcessState						status;
			std::time_t							start_time;						// Wall clock, for status
			std::time_t							stop_time;						// Wall clock, for status
			uint64_t							state_ms;						// Monotonic, when the current state started
			uint64_t							spawn_ms;						// Monotonic, when the process was spawned
			uint64_t							kill_ms;						// Monotonic, when SIGKILL was sent
			bool								killed;
			bool								restart_pending;
			bool								removing;						// Removed by a reload: it is deleted when it is not alive
			int									exit_code;
			std::string							exit_reason;
			std::string							spawn_error;
			uint32_t							restart_count;
			uint32_t							run_count;						// Times it has entered RUNNING (to know if a start succeeded)

			int									std_master;
			uint16_t							std_rows;
			uint16_t							std_cols;
			int									std_in;
			ProcessOutput						out;
			ProcessOutput						err;
			std::deque<StatusEvent>				history;

			// --- METHODS ---

			// Configuration
			bool			same_config(const Process& other) const;
			bool			needs_restart(const Process& other) const;
			void			apply_config(const Process& other, bool strip_ansi);

			// Commands
			int				start(std::string& message);
			int				stop(std::string& message);
			int				restart(std::string& message);
			int				send_signal(int signum, std::string& message);

			// State Machine
			int				update(uint64_t now);
			void			on_exit(int wait_status);
			bool			is_alive() const;
			bool			is_running() const;
			bool			exit_expected() const;
			std::string		state_name() const;
			std::string		description() const;

			// Output
			void			configure_output(bool strip_ansi);
			void			close_fds();

			// History
			void			history_add();
			std::string		history_get(uint16_t tail);
			void			history_clear();

		private:

			// Constants
			static constexpr uint16_t	MAX_HISTORY_SIZE = 500;
			static constexpr uint16_t	KILL_WAIT_SECS = 10;
			static constexpr uint16_t	MIN_UPTIME_MS = 1000;

			// Methods
			void			set_state(ProcessState new_state, uint64_t now);
			void			spawn(uint64_t now);
			void			spawn_failed(uint64_t now);
			int				spawn_child(std::string& error);
			void			kill_process(int signum, bool as_group);

	};

#pragma endregion
