#pragma region "Includes"

	#include "Client/Client.hpp"
	#include "Readinput/terminal.hpp"
	#include "WebSocket.hpp"

	#include <iostream>															// std::cout
	#include <cerrno>															// errno
	#include <cstring>															// strerror()
	#include <unistd.h>															// read(), write(), isatty()
	#include <poll.h>															// poll()
	#include <termios.h>														// tcgetattr(), tcsetattr()
	#include <sys/ioctl.h>														// ioctl(), TIOCGWINSZ
	#include <sys/socket.h>														// send(), recv()

#pragma endregion

// attach: the terminal goes to the process, like tmux or screen. The keyboard is sent in binary
// frames and the output of the process arrives the same way. Ctrl+] detaches and the process
// keeps running in taskmasterd. The size of the terminal is sent at the start and on SIGWINCH.

#pragma region "Variables"

	#define DETACH_KEY	0x1D													// Ctrl+]

#pragma endregion

#pragma region "Helpers"

	#pragma region "Send Frame"

		static bool send_frame(int fd, uint8_t opcode, const std::string& payload) {
			std::string frame = WebSocket::encode(opcode, payload, true);
			size_t done = 0;

			while (done < frame.size()) {
				ssize_t n = ::send(fd, frame.data() + done, frame.size() - done, MSG_NOSIGNAL);
				if (n > 0) { done += static_cast<size_t>(n); continue; }
				if (n < 0 && errno == EINTR) continue;
				return (false);
			}

			return (true);
		}

	#pragma endregion

	#pragma region "Resize"

		static void send_size(int fd) {
			struct winsize ws;
			if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) || !ws.ws_row || !ws.ws_col) return;

			Json message = Json::object();
			message["type"] = "resize";
			message["rows"] = ws.ws_row;
			message["cols"] = ws.ws_col;
			send_frame(fd, WebSocket::TEXT, message.dump());
		}

	#pragma endregion

	#pragma region "Write"

		static void write_all(int fd, const std::string& data) {
			size_t done = 0;

			while (done < data.size()) {
				ssize_t n = ::write(fd, data.data() + done, data.size() - done);
				if (n > 0) { done += static_cast<size_t>(n); continue; }
				if (n < 0 && errno == EINTR) continue;
				return;
			}
		}

	#pragma endregion

	#pragma region "Notice"

		// A line of taskmasterctl in the middle of the output of the process
		static void notice(const std::string& text) {
			write_all(STDOUT_FILENO, "\r\n" + Output::color("[taskmasterctl] " + text, "1;36") + "\r\n");
		}

	#pragma endregion

#pragma endregion

#pragma region "Attach"

	int attach_process(const std::string& name) {
		if (!isatty(STDIN_FILENO)) { Output::error("attach needs a terminal"); return (1); }

		Connection	link;
		std::string	pending, error;
		int status = link.upgrade("/api/attach?name=" + Http::url_encode(name), pending, error);
		if (status == Connection::INTERRUPTED) { terminal.pending_interrupt = 0; return (1); }
		if (status) { Output::error(error); return (1); }

		std::cout << Output::color("Attached to " + name + ". Press Ctrl+] to detach.", "1;36") << std::endl;

		// Raw terminal: every key goes to the process, also Ctrl+C and Ctrl+Z
		struct termios saved, raw;
		tcgetattr(STDIN_FILENO, &saved);
		raw = saved;
		raw.c_lflag &= ~(ECHO | ICANON | ISIG | IEXTEN);
		raw.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
		raw.c_cc[VMIN] = 1;
		raw.c_cc[VTIME] = 0;
		tcsetattr(STDIN_FILENO, TCSADRAIN, &raw);

		int fd = link.fd();
		terminal.pending_resize = 0;
		send_size(fd);

		std::string reason = "Detached from " + name;
		bool		running = true;
		std::string	last_state;

		while (running) {
			if (terminal.pending_resize) { terminal.pending_resize = 0; send_size(fd); }
			if (terminal.pending_hangup) { reason.clear(); break; }

			// Frames that already arrived
			while (running) {
				WebSocket::Frame frame;
				int result = WebSocket::decode(pending, frame, false);
				if (result == WebSocket::INCOMPLETE) break;
				if (result == WebSocket::FAILED) { reason = "Invalid data from taskmasterd"; running = false; break; }

				if (frame.opcode == WebSocket::BINARY) write_all(STDOUT_FILENO, frame.payload);
				else if (frame.opcode == WebSocket::PING) send_frame(fd, WebSocket::PONG, frame.payload);
				else if (frame.opcode == WebSocket::CLOSE) { running = false; }
				else if (frame.opcode == WebSocket::TEXT) {
					bool ok = true;
					Json message = Json::parse(frame.payload, &ok);
					if (!ok) continue;
					if (message["type"].as_string() == "removed") { reason = name + " was removed from the configuration"; running = false; }
					if (message["type"].as_string() == "state") {
						std::string state = message["state"].as_string();
						if (!last_state.empty() && state != last_state) notice(name + " is " + state);
						last_state = state;
					}
				}
			}
			if (!running) break;

			struct pollfd fds[2] = { { STDIN_FILENO, POLLIN, 0 }, { fd, POLLIN, 0 } };
			int ready = poll(fds, 2, 500);
			if (ready < 0 && errno == EINTR) continue;
			if (ready < 0) { reason = std::string("poll: ") + strerror(errno); break; }

			// Keyboard
			if (fds[0].revents & POLLIN) {
				char block[4096];
				ssize_t n = read(STDIN_FILENO, block, sizeof(block));
				if (n <= 0) break;

				std::string keys(block, static_cast<size_t>(n));
				size_t detach = keys.find(static_cast<char>(DETACH_KEY));
				if (detach != std::string::npos) keys.erase(detach);
				if (!keys.empty() && !send_frame(fd, WebSocket::BINARY, keys)) { reason = "Connection lost"; break; }
				if (detach != std::string::npos) { send_frame(fd, WebSocket::CLOSE, ""); break; }
			}

			// Process output
			if (fds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
				char block[16384];
				ssize_t n = recv(fd, block, sizeof(block), 0);
				if (n > 0) pending.append(block, static_cast<size_t>(n));
				else if (n == 0 || (errno != EINTR && errno != EAGAIN)) { reason = "Connection closed by taskmasterd"; break; }
			}
		}

		tcsetattr(STDIN_FILENO, TCSADRAIN, &saved);
		link.close();

		if (!reason.empty()) std::cout << "\r\n" << Output::color(reason, "1;36") << std::endl;
		return (0);
	}

#pragma endregion
