#pragma region "Includes"

	#include "Taskmaster/Taskmaster.hpp"

	#include <iostream>															// std::cerr()

#pragma endregion

#pragma region "Main"

	int main(int argc, char **argv) {
		int result = 0;

		Signal::set_for_load();

		if ((result = Config.load(argc, argv))) {
			Log.set_logfile(tskm.logfile);
			Log.set_logfile_ready(true);
			tskm.cleanup();
			return (result - 1);
		}

		// Before creating the log, the pidfile and the sockets: they belong to the new user
		if (tskm.drop_privileges()) {
			Log.set_logfile(tskm.logfile);
			Log.set_logfile_ready(true);
			tskm.cleanup();
			return (1);
		}

		if (tskm.pidlock.is_locked(tskm.pidfile)) {
			std::cerr << "Error: another taskmasterd instance is already running" << std::endl;
			return (1);
		}

		Log.set_logfile(tskm.logfile);
		Log.set_logfile_ready(true);

		result = tskm.daemonize();
		if (result == -1)	{ tskm.cleanup(true);	return (0);					   }
		if (result)			{ tskm.cleanup();		return (result);			   }
		if (Signal::signum)	{ tskm.cleanup();		return (128 + Signal::signum); }

		Log.info("Taskmasterd: started with pid " + std::to_string(tskm.pid));

		int sigfd = Signal::create();
		if (sigfd == -1) {
			tskm.cleanup();
			return (1);
		}

		tskm.event.add(sigfd, EventType::SIGNAL, nullptr);

		if (tskm.epoll.create() || tskm.epoll.add(sigfd, true, false)) {
			tskm.cleanup();
			return (1);
		}

		if (!tskm.unix_server.disabled) tskm.unix_server.start();
		if (!tskm.inet_server.disabled) tskm.inet_server.start();
		if (tskm.unix_server.disabled && tskm.inet_server.disabled) Log.warning("Taskmasterd: no [unix_http_server] or [inet_http_server] enabled, taskmasterctl will not be able to connect");

		tskm.autostart();

		while (tskm.running) {
			int timeout = tskm.state_machine();
			int http_timeout = tskm.http.tick();
			if (http_timeout >= 0 && (timeout < 0 || http_timeout < timeout)) timeout = http_timeout;
			if (tskm.shutting_down && tskm.shutdown_done()) break;
			if (tskm.epoll.wait(timeout)) break;
		}

		tskm.http.close_all();

		for (auto& program : tskm.programs)
			for (auto& proc : program.processes) proc.close_fds();

		tskm.cleanup();

		return ((Signal::signum) ? 128 + Signal::signum : result);
	}

#pragma endregion
