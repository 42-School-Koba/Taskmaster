#pragma region "Includes"

	#include "Readinput/terminal.hpp"

	#include <csignal>															// sigaction()
	#include <cstring>															// memset()

#pragma endregion

// Las señales solo marcan una variable, como en 42sh. El editor las atiende entre tecla y tecla
// (key_read espera con pselect, así que ninguna se pierde) y taskmasterctl mientras espera al daemon.

#pragma region "Handlers"

	static void sigint_handler(int sig)		{ (void) sig; terminal.pending_interrupt = 1; }
	static void sigwinch_handler(int sig)	{ (void) sig; terminal.pending_resize = 1; }
	static void sighup_handler(int sig)		{ (void) sig; terminal.pending_hangup = 1; }

#pragma endregion

#pragma region "Set"

	static void install(int sig, void (*handler)(int)) {
		struct sigaction action;

		memset(&action, 0, sizeof(action));
		action.sa_handler = handler;
		sigemptyset(&action.sa_mask);
		action.sa_flags = 0;													// Sin SA_RESTART: las esperas vuelven con EINTR
		sigaction(sig, &action, NULL);
	}

	void signals_set() {
		install(SIGINT, sigint_handler);
		install(SIGWINCH, sigwinch_handler);
		install(SIGHUP, sighup_handler);
		install(SIGTERM, sighup_handler);
		signal(SIGQUIT, SIG_IGN);
		signal(SIGPIPE, SIG_IGN);
		signal(SIGTSTP, SIG_IGN);
	}

	void signals_default() {
		signal(SIGINT, SIG_DFL);
		signal(SIGWINCH, SIG_DFL);
		signal(SIGHUP, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGQUIT, SIG_DFL);
		signal(SIGPIPE, SIG_DFL);
		signal(SIGTSTP, SIG_DFL);
	}

#pragma endregion
