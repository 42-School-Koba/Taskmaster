#pragma region "Includes"

	#include "Taskmaster/Taskmaster.hpp"

	#include <iomanip>															// std::put_time()
	#include <sstream>															// std::ostringstream
	#include <algorithm>														// std::find()
	#include <cstring>															// strerror()
	#include <csignal>															// kill(), killpg()
	#include <sys/wait.h>														// WIFEXITED(), WEXITSTATUS(), WIFSIGNALED(), WTERMSIG()

#pragma endregion

#pragma region "Status Event"

	std::string StatusEvent::to_string() const {
		std::ostringstream oss;
		struct tm *tm_info = localtime(&event_time);
		if (tm_info) oss << std::put_time(tm_info, "%Y-%m-%d %H:%M:%S") << " ";
		oss << tskm.status_names[static_cast<int>(status)];
		if (status == ProcessState::STOPPED || status == ProcessState::BACKOFF || status == ProcessState::EXITED || status == ProcessState::FATAL) {
			if (exit_code > 128 && exit_code < 160)	oss << " with signal: " << Signal::signals[exit_code - 128] << " (" << (exit_code - 128) << ")";
			else									oss << " with exit code: " << exit_code;
		}

		return (oss.str());
	}

#pragma endregion

#pragma region "Constructors"

	Process::Process() :
		priority(999),
		umask(022),
		autostart(false),
		startsecs(1),
		autorestart(2),
		startretries(3),
		stopsignal(SIGTERM),
		stopwaitsecs(10),
		stopasgroup(false),
		killasgroup(false),
		tty_mode(false),
		redirect_stderr(false),
		stdout_logfile_maxbytes(0),
		stdout_logfile_backups(0),
		stdout_logfile_syslog(false),
		stderr_logfile_maxbytes(0),
		stderr_logfile_backups(0),
		stderr_logfile_syslog(false),
		program_name(""),
		process_num(0),

		pid(0),
		status(ProcessState::STOPPED),
		start_time(0),
		stop_time(0),
		state_ms(0),
		spawn_ms(0),
		kill_ms(0),
		killed(false),
		restart_pending(false),
		removing(false),
		exit_code(0),
		exit_reason(""),
		restart_count(0),
		run_count(0),

		std_master(-1),
		std_rows(25),
		std_cols(80),
		std_in(-1)
	{}

#pragma endregion

#pragma region "State"

	#pragma region "Set State"

		void Process::set_state(ProcessState new_state, uint64_t now) {
			status = new_state;
			state_ms = now;
			if (new_state == ProcessState::RUNNING) run_count++;
			history_add();
		}

	#pragma endregion

	#pragma region "Is Alive"

		// There is a child process (it may be stopping)
		bool Process::is_alive() const {
			return (pid > 0);
		}

	#pragma endregion

	#pragma region "Is Running"

		// The process is (or is going to be) running: start is not possible
		bool Process::is_running() const {
			return (status == ProcessState::STARTING || status == ProcessState::RUNNING || status == ProcessState::STOPPING || status == ProcessState::UNKNOWN);
		}

	#pragma endregion

	#pragma region "Exit Expected"

		bool Process::exit_expected() const {
			if (exit_code < 0 || exit_code > 255) return (false);

			return (std::find(exitcodes.begin(), exitcodes.end(), static_cast<uint8_t>(exit_code)) != exitcodes.end());
		}

	#pragma endregion

	#pragma region "State Name"

		std::string Process::state_name() const {
			return (tskm.status_names[static_cast<int>(status)]);
		}

	#pragma endregion

	#pragma region "Description"

		std::string Process::description() const {
			std::ostringstream oss;

			auto format_time = [](std::time_t t) {
				std::ostringstream ss;
				struct tm *tm_info = localtime(&t);
				if (tm_info) ss << std::put_time(tm_info, "%b %d %I:%M %p");
				return (ss.str());
			};

			switch (status) {
				case ProcessState::RUNNING: {
					std::time_t uptime = time(nullptr) - start_time;
					if (uptime < 0) uptime = 0;
					long days = uptime / 86400, hours = (uptime % 86400) / 3600, minutes = (uptime % 3600) / 60, seconds = uptime % 60;
					oss << "pid " << pid << ", uptime ";
					if (days) oss << days << ((days == 1) ? " day, " : " days, ");
					oss << hours << ":" << std::setw(2) << std::setfill('0') << minutes << ":" << std::setw(2) << std::setfill('0') << seconds;
					break;
				}
				case ProcessState::STARTING:
				case ProcessState::STOPPING:
					if (pid > 0) oss << "pid " << pid;
					break;
				case ProcessState::UNKNOWN:
					oss << "pid " << pid << ", still alive after SIGKILL";
					break;
				case ProcessState::STOPPED:
				case ProcessState::EXITED:
					if (!start_time)	oss << "Not started";
					else				oss << format_time(stop_time);
					break;
				case ProcessState::BACKOFF:
				case ProcessState::FATAL:
					if (!spawn_error.empty())	oss << spawn_error;
					else						oss << "Exited too quickly (process log may have details)";
					break;
			}

			return (oss.str());
		}

	#pragma endregion

#pragma endregion

#pragma region "Configuration"

	#pragma region "Same Config"

		bool Process::same_config(const Process& other) const {
			return (!needs_restart(other)
				&& name == other.name
				&& priority == other.priority
				&& autostart == other.autostart
				&& startsecs == other.startsecs
				&& autorestart == other.autorestart
				&& startretries == other.startretries
				&& exitcodes == other.exitcodes
				&& stopsignal == other.stopsignal
				&& stopwaitsecs == other.stopwaitsecs
				&& stopasgroup == other.stopasgroup
				&& killasgroup == other.killasgroup
				&& stdout_logfile == other.stdout_logfile
				&& stdout_logfile_maxbytes == other.stdout_logfile_maxbytes
				&& stdout_logfile_backups == other.stdout_logfile_backups
				&& stdout_logfile_syslog == other.stdout_logfile_syslog
				&& stderr_logfile == other.stderr_logfile
				&& stderr_logfile_maxbytes == other.stderr_logfile_maxbytes
				&& stderr_logfile_backups == other.stderr_logfile_backups
				&& stderr_logfile_syslog == other.stderr_logfile_syslog);
		}

	#pragma endregion

	#pragma region "Needs Restart"

		// Changes that only take effect in a new process. The rest are applied to the running one
		bool Process::needs_restart(const Process& other) const {
			return (command != other.command
				|| arguments != other.arguments
				|| directory != other.directory
				|| user != other.user
				|| umask != other.umask
				|| environment != other.environment
				|| tty_mode != other.tty_mode
				|| redirect_stderr != other.redirect_stderr);
		}

	#pragma endregion

	#pragma region "Apply Config"

		// Copies the configuration of 'other' and keeps the runtime state (pid, status, history, descriptors)
		void Process::apply_config(const Process& other, bool strip_ansi) {
			name						= other.name;
			directory					= other.directory;
			directory_unexpanded		= other.directory_unexpanded;
			command						= other.command;
			arguments					= other.arguments;
			priority					= other.priority;
			user						= other.user;
			umask						= other.umask;
			autostart					= other.autostart;
			startsecs					= other.startsecs;
			autorestart					= other.autorestart;
			startretries				= other.startretries;
			exitcodes					= other.exitcodes;
			stopsignal					= other.stopsignal;
			stopwaitsecs				= other.stopwaitsecs;
			stopasgroup					= other.stopasgroup;
			killasgroup					= other.killasgroup;
			tty_mode					= other.tty_mode;
			redirect_stderr				= other.redirect_stderr;
			stdout_logfile				= other.stdout_logfile;
			stdout_logfile_maxbytes		= other.stdout_logfile_maxbytes;
			stdout_logfile_backups		= other.stdout_logfile_backups;
			stdout_logfile_syslog		= other.stdout_logfile_syslog;
			stderr_logfile				= other.stderr_logfile;
			stderr_logfile_maxbytes		= other.stderr_logfile_maxbytes;
			stderr_logfile_backups		= other.stderr_logfile_backups;
			stderr_logfile_syslog		= other.stderr_logfile_syslog;
			serverurl					= other.serverurl;
			environment					= other.environment;
			program_name				= other.program_name;
			process_num					= other.process_num;

			configure_output(strip_ansi);
		}

	#pragma endregion

#pragma endregion

#pragma region "Spawn"

	#pragma region "Spawn"

		void Process::spawn(uint64_t now) {
			std::string error;

			killed = false;
			spawn_error.clear();
			set_state(ProcessState::STARTING, now);

			if (spawn_child(error)) {
				spawn_error = error;
				Log.info("spawnerr: " + name + " - " + error);
				spawn_failed(now);
				return;
			}

			spawn_ms = now;
			start_time = time(nullptr);
			tskm.processes[pid] = this;
			Log.info("spawned: '" + name + "' with pid " + std::to_string(pid));

			if (!startsecs) {
				set_state(ProcessState::RUNNING, now);
				Log.info("success: " + name + " entered RUNNING state");
			}
		}

	#pragma endregion

	#pragma region "Spawn Failed"

		// The process could not be started or died before 'startsecs'
		void Process::spawn_failed(uint64_t now) {
			restart_count++;

			if (restart_count > startretries) {
				set_state(ProcessState::FATAL, now);
				Log.info("gave up: " + name + " entered FATAL state, too many start retries too quickly");
			} else {
				set_state(ProcessState::BACKOFF, now);
				Log.debug("Process: " + name + " will retry in " + std::to_string(restart_count) + " seconds (attempt " + std::to_string(restart_count) + " of " + std::to_string(startretries) + ")");
			}
		}

	#pragma endregion

	#pragma region "Kill"

		void Process::kill_process(int signum, bool as_group) {
			if (pid <= 0) return;

			if (!as_group || killpg(pid, signum) == -1) kill(pid, signum);
		}

	#pragma endregion

#pragma endregion

#pragma region "Commands"

	#pragma region "Start"

		int Process::start(std::string& message) {
			if (tskm.shutting_down)						{ message = "taskmasterd is shutting down";	return (1); }
			if (status == ProcessState::STOPPING)		{ message = "process is stopping";			return (1); }
			if (is_running())							{ message = "already started";				return (1); }

			restart_count = 0;
			restart_pending = false;
			spawn(Utils::monotonic_ms());

			if (status == ProcessState::FATAL || status == ProcessState::BACKOFF) {
				message = (spawn_error.empty()) ? "spawn error" : spawn_error;
				return (1);
			}

			message = "started";
			return (0);
		}

	#pragma endregion

	#pragma region "Stop"

		int Process::stop(std::string& message) {
			uint64_t now = Utils::monotonic_ms();

			restart_pending = false;

			switch (status) {
				case ProcessState::STARTING:
				case ProcessState::RUNNING:
					kill_process(stopsignal, stopasgroup);
					set_state(ProcessState::STOPPING, now);
					Log.debug("Process: waiting for " + name + " to stop");
					message = "stopping";
					return (0);
				case ProcessState::BACKOFF:
					set_state(ProcessState::STOPPED, now);
					stop_time = time(nullptr);
					Log.info("stopped: " + name + " (while waiting to restart)");
					message = "stopped";
					return (0);
				case ProcessState::STOPPING:
					message = "already stopping";
					return (0);
				case ProcessState::UNKNOWN:
					message = "process did not stop after SIGKILL";
					return (1);
				default:
					message = "not running";
					return (1);
			}
		}

	#pragma endregion

	#pragma region "Restart"

		int Process::restart(std::string& message) {
			if (tskm.shutting_down) { message = "taskmasterd is shutting down"; return (1); }

			if (status == ProcessState::STARTING || status == ProcessState::RUNNING) {
				stop(message);
				restart_pending = true;
				message = "restarting";
				return (0);
			}
			if (status == ProcessState::STOPPING) {
				restart_pending = true;
				message = "restarting";
				return (0);
			}

			return (start(message));
		}

	#pragma endregion

	#pragma region "Signal"

		int Process::send_signal(int signum, std::string& message) {
			if (pid <= 0) { message = "not running"; return (1); }

			if (kill(pid, signum) == -1) { message = std::string(strerror(errno)); return (1); }

			message = "signalled";
			return (0);
		}

	#pragma endregion

#pragma endregion

#pragma region "State Machine"

	#pragma region "Update"

		// Advances the timed transitions. Returns the milliseconds until the next check, or -1 if there is nothing to wait for
		int Process::update(uint64_t now) {
			auto elapsed = [now](uint64_t since) -> uint64_t { return ((now > since) ? now - since : 0); };
			auto remaining = [](uint64_t wait, uint64_t passed) -> int { return (static_cast<int>(wait - passed)); };

			switch (status) {
				case ProcessState::STARTING: {
					uint64_t wait = static_cast<uint64_t>(startsecs) * 1000;
					if (elapsed(spawn_ms) >= wait) {
						restart_count = 0;
						set_state(ProcessState::RUNNING, now);
						Log.info("success: " + name + " entered RUNNING state, process has stayed up for > than " + std::to_string(startsecs) + " seconds (startsecs)");
						return (-1);
					}
					return (remaining(wait, elapsed(spawn_ms)));
				}

				case ProcessState::BACKOFF: {
					if (tskm.shutting_down) { set_state(ProcessState::STOPPED, now); return (-1); }

					uint64_t wait = static_cast<uint64_t>(restart_count) * 1000;
					if (elapsed(state_ms) >= wait) { spawn(now); return (0); }
					return (remaining(wait, elapsed(state_ms)));
				}

				case ProcessState::STOPPING: {
					if (!killed) {
						uint64_t wait = static_cast<uint64_t>(stopwaitsecs) * 1000;
						if (elapsed(state_ms) >= wait) {
							Log.warning("killing '" + name + "' (" + std::to_string(pid) + ") with SIGKILL");
							kill_process(SIGKILL, killasgroup || stopasgroup);
							killed = true;
							kill_ms = now;
							return (KILL_WAIT_SECS * 1000);
						}
						return (remaining(wait, elapsed(state_ms)));
					}

					uint64_t wait = static_cast<uint64_t>(KILL_WAIT_SECS) * 1000;
					if (elapsed(kill_ms) >= wait) {
						set_state(ProcessState::UNKNOWN, now);
						Log.error("Process: " + name + " (" + std::to_string(pid) + ") is still alive after SIGKILL");
						return (-1);
					}
					return (remaining(wait, elapsed(kill_ms)));
				}

				default: return (-1);
			}
		}

	#pragma endregion

	#pragma region "On Exit"

		// Called when the child has been reaped
		void Process::on_exit(int wait_status) {
			uint64_t now = Utils::monotonic_ms();
			uint64_t uptime = (now > spawn_ms) ? now - spawn_ms : 0;

			if (WIFEXITED(wait_status)) {
				exit_code = WEXITSTATUS(wait_status);
				exit_reason = "exit status " + std::to_string(exit_code);
			} else if (WIFSIGNALED(wait_status)) {
				int sig = WTERMSIG(wait_status);
				exit_code = 128 + sig;
				exit_reason = "terminated by " + ((sig > 0 && sig < static_cast<int>(Signal::signals.size())) ? Signal::signals[sig] : "signal " + std::to_string(sig));
			}

			tskm.processes.erase(pid);
			pid = 0;
			killed = false;
			stop_time = time(nullptr);

			if (std_in != -1) { tskm.event.close_fd(std_in); std_in = -1; }

			bool expected = exit_expected();

			switch (status) {
				case ProcessState::STARTING:
					Log.info("exited: " + name + " (" + exit_reason + "; not expected)");
					spawn_failed(now);
					break;

				case ProcessState::RUNNING: {
					Log.info("exited: " + name + " (" + exit_reason + "; " + ((expected) ? "expected" : "not expected") + ")");
					set_state(ProcessState::EXITED, now);

					bool restart = (autorestart == 1 || (autorestart == 2 && !expected));
					if (restart && !tskm.shutting_down && !removing) {
						if (uptime < MIN_UPTIME_MS)	spawn_failed(now);					// Dies too quickly: retry with backoff, and give up after 'startretries'
						else					{ restart_count = 0; spawn(now); }
					}
					break;
				}

				case ProcessState::STOPPING:
				case ProcessState::UNKNOWN:
					Log.info("stopped: " + name + " (" + exit_reason + ")");
					set_state(ProcessState::STOPPED, now);

					if (restart_pending && !tskm.shutting_down && !removing) {
						restart_pending = false;
						restart_count = 0;
						spawn(now);
					}
					break;

				default:
					Log.info("exited: " + name + " (" + exit_reason + ")");
					break;
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "Output"

	#pragma region "Configure"

		void Process::configure_output(bool strip_ansi) {
			out.configure(name, "stdout", stdout_logfile, stdout_logfile_maxbytes, stdout_logfile_backups, stdout_logfile_syslog, strip_ansi);
			err.configure(name, "stderr", stderr_logfile, stderr_logfile_maxbytes, stderr_logfile_backups, stderr_logfile_syslog, strip_ansi);
		}

	#pragma endregion

	#pragma region "Close FDs"

		void Process::close_fds() {
			if (std_in != -1)		{ tskm.event.close_fd(std_in);		std_in = -1;		}
			if (out.fd != -1)		{ tskm.event.close_fd(out.fd);		out.fd = -1;		}
			if (err.fd != -1)		{ tskm.event.close_fd(err.fd);		err.fd = -1;		}
			if (std_master != -1)	{ tskm.event.close_fd(std_master);	std_master = -1;	}
			out.close_log();
			err.close_log();
		}

	#pragma endregion

#pragma endregion

#pragma region "History"

	#pragma region "Add"

		void Process::history_add() {
			if (history.size() >= MAX_HISTORY_SIZE) history.pop_front();

			history.emplace_back(name, program_name, status, exit_code);
			Log.debug("Process: " + name + " changed state to " + state_name());
		}

	#pragma endregion

	#pragma region "Get"

		std::string Process::history_get(uint16_t tail) {
		    std::ostringstream oss;
			size_t n = history.size();

			if (tail > n) tail = n;

			for (size_t i = n - tail; i < n; ++i)
				oss << history[i].to_string() << "\n";

			return (oss.str());
		}

	#pragma endregion

	#pragma region "Clear"

		void Process::history_clear() {
			history.clear();
		}

	#pragma endregion

#pragma endregion
