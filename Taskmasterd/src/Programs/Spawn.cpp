#pragma region "Includes"

	#include "Taskmaster/Taskmaster.hpp"

	#include <cstring>															// strerror()
	#include <climits>															// INT_MAX
	#include <csignal>															// sigprocmask()
	#include <unistd.h>															// fork(), execve(), dup2(), setsid(), chdir(), close()
	#include <fcntl.h>															// pipe2(), fcntl(), open()
	#include <pwd.h>															// struct passwd, getpwnam(), getpwuid()
	#include <grp.h>															// initgroups()
	#include <sys/ioctl.h>														// ioctl(), TIOCSCTTY, TIOCSWINSZ
	#include <sys/stat.h>														// umask()
	#include <sys/wait.h>														// waitpid()
	#include <sys/syscall.h>													// SYS_close_range

#pragma endregion

#pragma region "Helpers"

	namespace {

		enum e_stage { STAGE_SETSID = 1, STAGE_TTY_OPEN, STAGE_TTY_CONTROL, STAGE_DUP, STAGE_USER, STAGE_CHDIR, STAGE_EXEC };

		struct t_user {
			bool		do_switch	= false;
			uid_t		uid			= 0;
			gid_t		gid			= 0;
			std::string	name;
		};

		void close_pair(int *fds) {
			if (fds[0] != -1) close(fds[0]);
			if (fds[1] != -1) close(fds[1]);
			fds[0] = fds[1] = -1;
		}

		void set_nonblock(int fd) {
			int flags = fcntl(fd, F_GETFL);
			if (flags != -1) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
		}

		// Closes every descriptor from 'first' (the child only keeps 0, 1, 2 and the status pipe)
		void close_from(int first) {
			#ifdef SYS_close_range
				if (!syscall(SYS_close_range, first, ~0U, 0)) return;
			#endif

			long max_fd = sysconf(_SC_OPEN_MAX);
			if (max_fd < 0 || max_fd > 65536) max_fd = 65536;
			for (int fd = first; fd < max_fd; ++fd) close(fd);
		}

		std::string stage_error(int stage, int error, const Process& proc) {
			std::string reason = strerror(error);

			switch (stage) {
				case STAGE_SETSID:		return ("couldn't create a new session: " + reason);
				case STAGE_TTY_OPEN:	return ("couldn't open the pseudo-terminal: " + reason);
				case STAGE_TTY_CONTROL:	return ("couldn't set the controlling terminal: " + reason);
				case STAGE_DUP:			return ("couldn't redirect the standard descriptors: " + reason);
				case STAGE_USER:		return ("couldn't switch to user " + proc.user + ": " + reason);
				case STAGE_CHDIR:		return ("couldn't chdir to " + proc.directory + ": " + reason);
				case STAGE_EXEC:		return ("couldn't exec " + proc.command + ": " + reason);
				default:				return ("unknown error: " + reason);
			}
		}

	}

#pragma endregion

#pragma region "Spawn Child"

	// Creates the child process. Returns 0 on success, or 1 with 'error' set if it could not be started
	int Process::spawn_child(std::string& error) {

		#pragma region "User"

			t_user target;
			std::map<std::string, std::string> env = environment;

			std::string user_value = user;
			if (Utils::toLower(user_value) == "do not switch") user_value = tskm.user;
			if (!user_value.empty() && Utils::toLower(user_value) != "do not switch") {
				struct passwd *pw = nullptr; char *endptr = nullptr; errno = 0;
				long uid = std::strtol(user_value.c_str(), &endptr, 10);
				if (!*endptr && errno == 0 && uid >= 0 && uid <= INT_MAX)	pw = getpwuid(static_cast<uid_t>(uid));
				else														pw = getpwnam(user_value.c_str());

				if (!pw) { error = "user not found: " + user_value; return (1); }

				if (pw->pw_uid != geteuid()) {
					if (geteuid() != 0) { error = "couldn't switch to user " + user_value + ": taskmasterd is not running as root"; return (1); }
					target.do_switch = true;
				}

				target.uid = pw->pw_uid;
				target.gid = pw->pw_gid;
				target.name = pw->pw_name;
				Utils::environment_add(env, "HOME", pw->pw_dir);
				Utils::environment_add(env, "USER", pw->pw_name);
				Utils::environment_add(env, "LOGNAME", pw->pw_name);
			}
			if (tty_mode && Utils::environment_get(env, "TERM").empty()) Utils::environment_add(env, "TERM", "xterm-256color");

		#pragma endregion

		#pragma region "Descriptors"

			int		pipe_in[2] = { -1, -1 }, pipe_out[2] = { -1, -1 }, pipe_err[2] = { -1, -1 }, pipe_status[2] = { -1, -1 };
			int		master = -1;
			char	slave_name[256] = {};

			auto cleanup = [&]() { close_pair(pipe_in); close_pair(pipe_out); close_pair(pipe_err); close_pair(pipe_status); if (master != -1) close(master); master = -1; };

			if (tty_mode) {
				master = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
				if (master == -1)															{ error = "couldn't create a pseudo-terminal: " + std::string(strerror(errno));	cleanup(); return (1); }
				if (grantpt(master) || unlockpt(master) || ptsname_r(master, slave_name, sizeof(slave_name)))	{ error = "couldn't create a pseudo-terminal: " + std::string(strerror(errno));	cleanup(); return (1); }

				struct winsize ws = {};
				ws.ws_row = std_rows;
				ws.ws_col = std_cols;
				ioctl(master, TIOCSWINSZ, &ws);
			} else {
				if (pipe2(pipe_in, O_CLOEXEC) || pipe2(pipe_out, O_CLOEXEC) || (!redirect_stderr && pipe2(pipe_err, O_CLOEXEC))) {
					error = "couldn't create pipes: " + std::string(strerror(errno));
					cleanup(); return (1);
				}
			}

			if (pipe2(pipe_status, O_CLOEXEC)) { error = "couldn't create pipes: " + std::string(strerror(errno)); cleanup(); return (1); }

			char **envp = Utils::toArray(env);
			char **argv = Utils::toArray(arguments);

		#pragma endregion

		#pragma region "Fork"

			pid_t child = fork();
			if (child < 0) {
				error = "couldn't fork: " + std::string(strerror(errno));
				Utils::array_free(envp);
				Utils::array_free(argv);
				cleanup(); return (1);
			}

		#pragma endregion

		#pragma region "Child"

			if (child == 0) {
				int status_fd = pipe_status[1];
				auto fail = [&status_fd](int stage) {
					int data[2] = { stage, errno };
					ssize_t ignored = write(status_fd, data, sizeof(data)); (void) ignored;
					_exit(127);
				};

				// Signals: default actions and nothing blocked
				Signal::set_default();
				sigset_t empty;
				sigemptyset(&empty);
				sigprocmask(SIG_SETMASK, &empty, nullptr);

				if (setsid() == -1) fail(STAGE_SETSID);

				if (tty_mode) {
					int slave = open(slave_name, O_RDWR);
					if (slave == -1)							fail(STAGE_TTY_OPEN);
					if (ioctl(slave, TIOCSCTTY, 0) == -1)		fail(STAGE_TTY_CONTROL);
					if (dup2(slave, STDIN_FILENO) == -1 || dup2(slave, STDOUT_FILENO) == -1 || dup2(slave, STDERR_FILENO) == -1) fail(STAGE_DUP);
				} else {
					if (dup2(pipe_in[0], STDIN_FILENO) == -1)	fail(STAGE_DUP);
					if (dup2(pipe_out[1], STDOUT_FILENO) == -1)	fail(STAGE_DUP);
					if (dup2((redirect_stderr) ? pipe_out[1] : pipe_err[1], STDERR_FILENO) == -1) fail(STAGE_DUP);
				}

				// Status pipe in fd 3, and everything else closed
				if (status_fd != 3) {
					if (dup3(status_fd, 3, O_CLOEXEC) == -1)	fail(STAGE_DUP);
					status_fd = 3;
				}
				close_from(4);

				if (target.do_switch) {
					if (initgroups(target.name.c_str(), target.gid) || setgid(target.gid) || setuid(target.uid)) fail(STAGE_USER);
				}

				if (!directory.empty() && Utils::toLower(directory) != "do not change") {
					if (chdir(directory.c_str()) == -1)			fail(STAGE_CHDIR);
				}

				::umask(umask);

				execve(command.c_str(), argv, envp);
				fail(STAGE_EXEC);
			}

		#pragma endregion

		#pragma region "Parent"

			Utils::array_free(envp);
			Utils::array_free(argv);

			close(pipe_status[1]); pipe_status[1] = -1;
			if (pipe_in[0]	!= -1) { close(pipe_in[0]);		pipe_in[0]	= -1; }
			if (pipe_out[1]	!= -1) { close(pipe_out[1]);	pipe_out[1]	= -1; }
			if (pipe_err[1]	!= -1) { close(pipe_err[1]);	pipe_err[1]	= -1; }

			// Wait until the child execs (the pipe closes) or reports an error
			int		data[2] = { 0, 0 };
			ssize_t	n;
			do { n = read(pipe_status[0], data, sizeof(data)); } while (n == -1 && errno == EINTR);

			if (n > 0) {
				error = stage_error(data[0], data[1], *this);
				int ignored; waitpid(child, &ignored, 0);
				cleanup(); return (1);
			}
			close(pipe_status[0]); pipe_status[0] = -1;

			pid = child;

			if (tty_mode) {
				set_nonblock(master);
				std_master = master; master = -1;
				tskm.event.add(std_master, EventType::STD_MASTER, this);
				tskm.epoll.add(std_master, true, false);
			} else {
				std_in = pipe_in[1];	pipe_in[1]	= -1;
				out.fd = pipe_out[0];	pipe_out[0]	= -1;
				set_nonblock(std_in);
				set_nonblock(out.fd);
				tskm.event.add(std_in, EventType::STD_IN, this);
				tskm.event.add(out.fd, EventType::STD_OUT, this);
				tskm.epoll.add(out.fd, true, false);

				if (!redirect_stderr) {
					err.fd = pipe_err[0]; pipe_err[0] = -1;
					set_nonblock(err.fd);
					tskm.event.add(err.fd, EventType::STD_ERR, this);
					tskm.epoll.add(err.fd, true, false);
				}
			}

			return (0);

		#pragma endregion
	}

#pragma endregion
