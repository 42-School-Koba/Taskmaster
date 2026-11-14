#pragma region "Includes"

	#include "Taskmaster/Taskmaster.hpp"

	#include <unistd.h>															// close()
	#include <cstring>															// strerror()
	#include <sys/epoll.h>														// epoll_create1(), epoll_ctl(), epoll_wait()
	#include <algorithm>														// std::min()

#pragma endregion

#pragma region "Constructors"

	Epoll::Epoll() : _epoll_fd(-1) {}

	Epoll::~Epoll() {
		if (_epoll_fd != -1) ::close(_epoll_fd);
	}

#pragma endregion

#pragma region "Close"

	void Epoll::close() {
		if (_epoll_fd != -1) ::close(_epoll_fd);
		_epoll_fd = -1;
	}

#pragma endregion

#pragma region "Create"

	int Epoll::create() {
			if (_epoll_fd >= 0) close();

			_epoll_fd = epoll_create1(EPOLL_CLOEXEC);
			if (_epoll_fd == -1) {
				Log.critical("Epoll: failed to create epoll instance - " + std::string(strerror(errno)));
				return (1);
			}

			Log.debug("Epoll: epoll create: " + std::to_string(_epoll_fd));

			return (0);
	}

#pragma endregion

#pragma region "Remove"

	int Epoll::remove(int fd) {
		if (_epoll_fd < 0 || fd < 0) return (1);

		if (epoll_ctl(_epoll_fd, EPOLL_CTL_DEL, fd, NULL)) {
			if (errno != ENOENT && errno != EBADF) {
				Log.error("Epoll: failed to remove event for fd " +  std::to_string(fd) + " - " + std::string(strerror(errno)));
			}
			return (1);
		}

		return (0);
	}

#pragma endregion

#pragma region "Set"

	int Epoll::set(int fd, bool epollin, bool epollout) {
		if (_epoll_fd < 0 || fd < 0) return (1);

		struct epoll_event epoll_event;

		epoll_event.data.fd = fd;

		if		(epollin && epollout)	epoll_event.events = EPOLLIN | EPOLLOUT;
		else if	(epollin)				epoll_event.events = EPOLLIN;
		else if	(epollout)				epoll_event.events = EPOLLOUT;
		else							return (0);

		if (epoll_ctl(_epoll_fd, EPOLL_CTL_MOD, fd, &epoll_event)) {
			Log.error("Epoll: failed to set event for fd " +  std::to_string(fd) + " - " + std::string(strerror(errno)));
			return (1);
		}

		return (0);
	}

#pragma endregion

#pragma region "Add"

	int Epoll::add(int fd, bool epollin, bool epollout) {
		if (_epoll_fd < 0 || fd < 0) return (1);

		struct epoll_event epoll_event;

		epoll_event.data.fd = fd;

		if		(epollin && epollout)	epoll_event.events = EPOLLIN | EPOLLOUT;
		else if	(epollin)				epoll_event.events = EPOLLIN;
		else if	(epollout)				epoll_event.events = EPOLLOUT;
		else							return (1);

		if (epoll_ctl(_epoll_fd, EPOLL_CTL_ADD, fd, &epoll_event)) {
			Log.error("Epoll: failed to add event for fd " +  std::to_string(fd) + " - " + std::string(strerror(errno)));
			return (1);
		}

		return (0);
	}

#pragma endregion

#pragma region "Wait"

	#pragma region "Process Output"

		// Reads the output of a child. On EOF (or EIO in a pty) the fd is closed
		static void process_output(EventInfo *event, uint32_t events) {
			Process *proc = event->proc;
			int		fd = event->fd;
			if (!proc) { tskm.event.close_fd(fd); return; }

			ProcessOutput& output = (event->type == EventType::STD_ERR) ? proc->err : proc->out;

			bool closed = false;
			if (events & (EPOLLIN | EPOLLHUP | EPOLLERR)) closed = output.read_from(fd);
			if (!closed && (events & (EPOLLHUP | EPOLLERR)) && !(events & EPOLLIN)) closed = true;

			if (closed) {
				if (proc->out.fd == fd)		proc->out.fd = -1;
				if (proc->err.fd == fd)		proc->err.fd = -1;
				if (proc->std_master == fd)	proc->std_master = -1;
				tskm.event.close_fd(fd);
			}
		}

	#pragma endregion

	#pragma region "Wait"

		// Waits for events up to 'timeout' milliseconds (-1 to wait forever) and dispatches them
		int Epoll::wait(int timeout) {
			if (_epoll_fd < 0) return (1);

			struct epoll_event events[MAX_EVENTS];

			int eventCount = epoll_wait(_epoll_fd, events, MAX_EVENTS, timeout);
			if (eventCount == -1) {
				if (errno == EINTR) return (0);
				Log.critical("Epoll: failed during execution - " + std::string(strerror(errno)));
				return (1);
			}

			for (int i = 0; i < eventCount; ++i) {
				EventInfo *event = tskm.event.get(events[i].data.fd);
				if (!event) continue;

				uint32_t flags = events[i].events;

				switch (event->type) {
					case EventType::SIGNAL:			{ if (flags & EPOLLIN) Signal::process();			break; }
					case EventType::UNIX_SOCKET:	{ if (flags & EPOLLIN) tskm.unix_server.accept();	break; }
					case EventType::INET_SOCKET:	{ if (flags & EPOLLIN) tskm.inet_server.accept();	break; }
					case EventType::CLIENT:			{ if (flags & (EPOLLHUP | EPOLLERR)) event->dead = true;	break; }
					case EventType::STD_MASTER:
					case EventType::STD_OUT:
					case EventType::STD_ERR:		{ process_output(event, flags);	continue; }
					case EventType::STD_IN:			{ 									break; }
				}

				if (event->dead) tskm.event.close_fd(event->fd);
			}

			return (0);
		}

	#pragma endregion

#pragma endregion
