#pragma region "Includes"

	#include "Client/Client.hpp"
	#include "Readinput/terminal.hpp"
	#include "Crypto.hpp"
	#include "WebSocket.hpp"

	#include <cstring>															// strerror(), memset(), memcpy()
	#include <cerrno>															// errno
	#include <unistd.h>															// close(), read(), write()
	#include <poll.h>															// poll()
	#include <netdb.h>															// getaddrinfo()
	#include <sys/socket.h>														// socket(), connect(), send()
	#include <sys/un.h>															// struct sockaddr_un

#pragma endregion

#pragma region "Variables"

	Connection connection;

	// How long to wait between checks of Ctrl+C
	static constexpr int POLL_MS = 200;

#pragma endregion

#pragma region "Constructors"

	Connection::~Connection() {
		close();
	}

#pragma endregion

#pragma region "Socket"

	#pragma region "Connect"

		// serverurl: unix:///path/to/socket or http://host:port
		int Connection::connect_socket(std::string& error) {
			const std::string& url = options.serverurl;

			if (url.compare(0, 7, "unix://") == 0) {
				std::string path = url.substr(7);
				sockaddr_un addr;
				if (path.empty() || path.size() >= sizeof(addr.sun_path)) { error = "invalid socket path: " + path; return (FAILED); }

				int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
				if (fd == -1) { error = std::string("socket: ") + strerror(errno); return (FAILED); }

				memset(&addr, 0, sizeof(addr));
				addr.sun_family = AF_UNIX;
				memcpy(addr.sun_path, path.c_str(), path.size() + 1);

				if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == -1) {
					error = url + " " + strerror(errno);
					::close(fd);
					return (FAILED);
				}
				_fd = fd;
				return (OK);
			}

			if (url.compare(0, 7, "http://") == 0) {
				std::string hostport = url.substr(7);
				if (!hostport.empty() && hostport.back() == '/') hostport.pop_back();
				size_t colon = hostport.rfind(':');
				std::string host = (colon == std::string::npos) ? hostport : hostport.substr(0, colon);
				std::string port = (colon == std::string::npos) ? "80" : hostport.substr(colon + 1);
				if (host.empty() || host == "*") host = "localhost";

				struct addrinfo hints, *result = nullptr;
				memset(&hints, 0, sizeof(hints));
				hints.ai_family = AF_UNSPEC;
				hints.ai_socktype = SOCK_STREAM;
				int status = getaddrinfo(host.c_str(), port.c_str(), &hints, &result);
				if (status) { error = url + " " + gai_strerror(status); return (FAILED); }

				int fd = -1;
				int last_errno = 0;
				for (struct addrinfo *ai = result; ai; ai = ai->ai_next) {
					fd = socket(ai->ai_family, ai->ai_socktype | SOCK_CLOEXEC, ai->ai_protocol);
					if (fd == -1) { last_errno = errno; continue; }
					if (::connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) break;
					last_errno = errno;
					::close(fd);
					fd = -1;
				}
				freeaddrinfo(result);

				if (fd == -1) { error = url + " " + strerror(last_errno); return (FAILED); }
				_fd = fd;
				return (OK);
			}

			error = "invalid serverurl '" + url + "' (unix:///path or http://host:port)";
			return (FAILED);
		}

	#pragma endregion

	#pragma region "Open / Close"

		int Connection::open(std::string& error) {
			if (_fd != -1) return (OK);
			return (connect_socket(error));
		}

		void Connection::close() {
			if (_fd != -1) ::close(_fd);
			_fd = -1;
		}

		bool Connection::is_open() const {
			return (_fd != -1);
		}

		int Connection::fd() const {
			return (_fd);
		}

	#pragma endregion

	#pragma region "Send"

		int Connection::send_all(const std::string& data, std::string& error) {
			size_t done = 0;

			while (done < data.size()) {
				ssize_t n = ::send(_fd, data.data() + done, data.size() - done, MSG_NOSIGNAL);
				if (n > 0) { done += static_cast<size_t>(n); continue; }
				if (n < 0 && errno == EINTR) continue;
				error = std::string("send: ") + strerror(errno);
				return (FAILED);
			}

			return (OK);
		}

	#pragma endregion

	#pragma region "Receive"

		// Reads what arrives into 'buffer'. Ctrl+C cuts the wait
		int Connection::receive(std::string& buffer, std::string& error) {
			char block[16384];

			while (true) {
				if (terminal.pending_interrupt) return (INTERRUPTED);

				struct pollfd pfd = { _fd, POLLIN, 0 };
				int ready = poll(&pfd, 1, POLL_MS);
				if (ready < 0 && errno == EINTR) continue;
				if (ready < 0) { error = std::string("poll: ") + strerror(errno); return (FAILED); }
				if (ready == 0) continue;

				ssize_t n = ::recv(_fd, block, sizeof(block), 0);
				if (n > 0) { buffer.append(block, static_cast<size_t>(n)); return (OK); }
				if (n < 0 && errno == EINTR) continue;
				error = (n == 0) ? "connection closed by taskmasterd" : std::string("recv: ") + strerror(errno);
				return (FAILED);
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "HTTP"

	#pragma region "Target"

		std::string Connection::target() const {
			return (options.serverurl);
		}

	#pragma endregion

	#pragma region "Auth Headers"

		Http::Headers Connection::auth_headers() const {
			Http::Headers headers = { { "Host", "taskmasterd" }, { "User-Agent", "taskmasterctl/" TASKMASTERCTL_VERSION } };
			if (!options.username.empty()) headers.push_back({ "Authorization", "Basic " + Crypto::base64_encode(options.username + ":" + options.password) });
			return (headers);
		}

	#pragma endregion

	#pragma region "Read Response"

		int Connection::read_response(std::string& buffer, Http::Response& response, std::string& error) {
			while (true) {
				int result = Http::parse_response_head(buffer, response);
				if (result == Http::COMPLETE) break;
				if (result == Http::FAILED) { error = "invalid response from taskmasterd"; return (FAILED); }
				int status = receive(buffer, error);
				if (status != OK) return (status);
			}

			if (response.chunked()) {
				bool finished = false;
				while (!finished) {
					if (Http::read_chunks(buffer, response.body, finished) == Http::FAILED) { error = "invalid response from taskmasterd"; return (FAILED); }
					if (finished) break;
					int status = receive(buffer, error);
					if (status != OK) return (status);
				}
				return (OK);
			}

			if (response.header("content-length").empty()) {
				// Until the connection closes
				while (true) {
					std::string ignored;
					int status = receive(buffer, ignored);
					if (status == INTERRUPTED) return (status);
					if (status != OK) break;
				}
				response.body = buffer;
				buffer.clear();
				close();
				return (OK);
			}

			while (Http::read_body(buffer, response) == Http::INCOMPLETE) {
				int status = receive(buffer, error);
				if (status != OK) return (status);
			}

			if (Http::lower(response.header("connection")) == "close") close();
			return (OK);
		}

	#pragma endregion

	#pragma region "Request"

		// One request. If the kept connection was closed by taskmasterd (idle), it reconnects once
		int Connection::request(const std::string& method, const std::string& path, const std::string& body, Http::Response& response, std::string& error) {
			Http::Headers headers = auth_headers();
			if (!body.empty()) headers.push_back({ "Content-Type", "application/json" });
			std::string data = Http::build_request(method, path, headers, body);

			for (int attempt = 0; attempt < 2; ++attempt) {
				bool reused = is_open();
				if (open(error) != OK) return (FAILED);

				std::string buffer;
				int status = send_all(data, error);
				if (status == OK) status = read_response(buffer, response, error);

				if (status == INTERRUPTED) { close(); return (INTERRUPTED); }
				if (status == OK) return (OK);

				close();
				if (!reused) return (FAILED);
			}

			return (FAILED);
		}

	#pragma endregion

	#pragma region "Call"

		// A request with a JSON answer. HTTP errors are returned with the message of taskmasterd
		int Connection::call(const std::string& method, const std::string& path, const Json& body, Json& result, std::string& error) {
			Http::Response response;
			std::string payload = (body.is_null()) ? "" : body.dump();

			int status = request(method, path, payload, response, error);
			if (status != OK) return (status);

			bool ok = true;
			result = Json::parse(response.body, &ok);

			if (response.status == 401) { error = "authentication failed (use -u and -p, or username and password in [taskmasterctl])"; return (FAILED); }
			if (response.status >= 400) {
				error = (ok && result["error"].is_string()) ? result["error"].as_string() : "HTTP " + std::to_string(response.status) + " " + response.reason;
				return (FAILED);
			}
			if (!ok) { error = "invalid JSON from taskmasterd"; return (FAILED); }

			return (OK);
		}

	#pragma endregion

	#pragma region "Stream"

		// A response that stays open (tail -f): on_data receives each piece until Ctrl+C or the end
		int Connection::stream(const std::string& path, const std::function<void(const std::string&)>& on_data, std::string& error) {
			close();
			if (open(error) != OK) return (FAILED);

			Http::Headers headers = auth_headers();
			headers.push_back({ "Connection", "close" });
			if (send_all(Http::build_request("GET", path, headers, ""), error) != OK) { close(); return (FAILED); }

			std::string		buffer;
			Http::Response	response;
			while (true) {
				int result = Http::parse_response_head(buffer, response);
				if (result == Http::COMPLETE) break;
				if (result == Http::FAILED) { error = "invalid response from taskmasterd"; close(); return (FAILED); }
				int status = receive(buffer, error);
				if (status != OK) { close(); return (status); }
			}

			if (response.status != 200) {
				Http::read_body(buffer, response);
				bool ok = true;
				Json body = Json::parse((response.body.empty()) ? buffer : response.body, &ok);
				if (response.status == 401)	error = "authentication failed";
				else						error = (ok && body["error"].is_string()) ? body["error"].as_string() : "HTTP " + std::to_string(response.status);
				close();
				return (FAILED);
			}

			while (true) {
				std::string	data;
				bool		finished = false;
				if (Http::read_chunks(buffer, data, finished) == Http::FAILED) { error = "invalid response from taskmasterd"; close(); return (FAILED); }
				if (!data.empty()) on_data(data);
				if (finished) break;

				int status = receive(buffer, error);
				if (status != OK) { close(); return ((status == INTERRUPTED) ? INTERRUPTED : FAILED); }
			}

			close();
			return (OK);
		}

	#pragma endregion

	#pragma region "Upgrade"

		// WebSocket handshake on a new connection. 'rest' receives what arrived after the answer
		int Connection::upgrade(const std::string& path, std::string& rest, std::string& error) {
			close();
			if (open(error) != OK) return (FAILED);

			std::string key = Crypto::base64_encode(Crypto::random_bytes(16));
			Http::Headers headers = auth_headers();
			headers.push_back({ "Upgrade", "websocket" });
			headers.push_back({ "Connection", "Upgrade" });
			headers.push_back({ "Sec-WebSocket-Key", key });
			headers.push_back({ "Sec-WebSocket-Version", "13" });
			if (send_all(Http::build_request("GET", path, headers, ""), error) != OK) { close(); return (FAILED); }

			Http::Response response;
			while (true) {
				int result = Http::parse_response_head(rest, response);
				if (result == Http::COMPLETE) break;
				if (result == Http::FAILED) { error = "invalid response from taskmasterd"; close(); return (FAILED); }
				int status = receive(rest, error);
				if (status != OK) { close(); return (status); }
			}

			if (response.status != 101) {
				Http::read_body(rest, response);
				bool ok = true;
				Json body = Json::parse(response.body, &ok);
				if (response.status == 401)	error = "authentication failed";
				else						error = (ok && body["error"].is_string()) ? body["error"].as_string() : "HTTP " + std::to_string(response.status);
				close();
				return (FAILED);
			}

			if (response.header("sec-websocket-accept") != WebSocket::accept_key(key)) {
				error = "invalid WebSocket handshake";
				close();
				return (FAILED);
			}

			return (OK);
		}

	#pragma endregion

#pragma endregion
