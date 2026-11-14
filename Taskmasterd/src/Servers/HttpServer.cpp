#pragma region "Includes"

	#include "Taskmaster/Taskmaster.hpp"
	#include "Crypto.hpp"
	#include "WebSocket.hpp"

	#include <cstring>															// strerror()
	#include <unistd.h>															// read(), write()
	#include <sys/socket.h>														// send(), recv()
	#include <sys/epoll.h>														// EPOLLIN, EPOLLOUT, EPOLLHUP, EPOLLERR

#pragma endregion

#pragma region "Connection"

	#pragma region "Add Client"

		void HttpServer::add_client(int fd, bool is_unix, const std::string& peer) {
			if (clients.size() >= MAX_CLIENTS) {
				Log.warning("Http: too many clients, closing connection from " + peer);
				tskm.event.close_fd(fd);
				return;
			}

			Client client;
			client.fd = fd;
			client.is_unix = is_unix;
			client.peer = peer;
			client.last_activity = Utils::monotonic_ms();
			clients[fd] = std::move(client);
		}

	#pragma endregion

	#pragma region "Close Client"

		void HttpServer::close_client(int fd) {
			auto it = clients.find(fd);
			if (it == clients.end()) { tskm.event.close_fd(fd); return; }

			Log.debug("Http: client " + it->second.peer + " disconnected (fd: " + std::to_string(fd) + ")");
			clients.erase(it);
			tskm.event.close_fd(fd);
		}

	#pragma endregion

	#pragma region "Close All"

		// Sends what is pending (one attempt) and closes every client
		void HttpServer::close_all() {
			std::vector<int> fds;
			for (auto& [fd, client] : clients) {
				if (client.mode == Mode::TAIL || client.mode == Mode::MAINTAIL) client.out += "0\r\n\r\n";
				if (client.mode == Mode::ATTACH) client.out += WebSocket::encode(WebSocket::CLOSE, "", false);
				if (!client.out.empty()) ::send(fd, client.out.data(), client.out.size(), MSG_NOSIGNAL | MSG_DONTWAIT);
				fds.push_back(fd);
			}
			for (int fd : fds) close_client(fd);
		}

	#pragma endregion

	#pragma region "Handle"

		void HttpServer::handle(int fd, uint32_t events) {
			auto it = clients.find(fd);
			if (it == clients.end()) { tskm.event.close_fd(fd); return; }
			Client& client = it->second;

			if (events & (EPOLLIN | EPOLLHUP | EPOLLERR)) {
				read_client(client);
				if (clients.find(fd) == clients.end()) return;
			}

			if (events & EPOLLOUT) flush(client);
		}

	#pragma endregion

	#pragma region "Read"

		void HttpServer::read_client(Client& client) {
			char buffer[16384];
			int fd = client.fd;

			while (true) {
				ssize_t n = recv(fd, buffer, sizeof(buffer), 0);
				if (n > 0) {
					client.in.append(buffer, static_cast<size_t>(n));
					client.last_activity = Utils::monotonic_ms();
					if (client.in.size() > Http::MAX_HEAD + Http::MAX_BODY + 4096) { close_client(fd); return; }
					continue;
				}
				if (n == 0) { close_client(fd); return; }
				if (errno == EINTR) continue;
				if (errno == EAGAIN || errno == EWOULDBLOCK) break;
				close_client(fd);
				return;
			}

			process_input(client);
		}

	#pragma endregion

	#pragma region "Process Input"

		void HttpServer::process_input(Client& client) {
			int fd = client.fd;

			while (clients.find(fd) != clients.end() && !client.close_after_write) {
				if (client.mode == Mode::ATTACH)						{ handle_websocket(client); return; }
				if (client.mode == Mode::TAIL || client.mode == Mode::MAINTAIL) { client.in.clear(); return; }
				if (client.pending || client.in.empty())				return;

				Http::Request	request;
				int				error_status;
				int				result = Http::parse_request(client.in, request, error_status);

				if (result == Http::INCOMPLETE) return;
				if (result == Http::FAILED) {
					respond_error(client, error_status, "bad request", false);
					return;
				}

				handle_request(client, request);
			}
		}

	#pragma endregion

	#pragma region "Send"

		void HttpServer::send(Client& client, const std::string& data) {
			if (data.empty()) return;

			client.out += data;
			if (client.out.size() > MAX_OUTPUT) {
				Log.warning("Http: client " + client.peer + " is not reading, closing connection");
				close_client(client.fd);
				return;
			}

			flush(client);
		}

	#pragma endregion

	#pragma region "Flush"

		void HttpServer::flush(Client& client) {
			int fd = client.fd;

			while (!client.out.empty()) {
				ssize_t n = ::send(fd, client.out.data(), client.out.size(), MSG_NOSIGNAL);
				if (n > 0) { client.out.erase(0, static_cast<size_t>(n)); continue; }
				if (n < 0 && errno == EINTR) continue;
				if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
				close_client(fd);
				return;
			}

			bool want_write = !client.out.empty();
			if (want_write != client.want_write) {
				client.want_write = want_write;
				tskm.epoll.set(fd, true, want_write);
			}

			if (!want_write && client.close_after_write) close_client(fd);
		}

	#pragma endregion

#pragma endregion

#pragma region "Responses"

	#pragma region "Respond"

		void HttpServer::respond(Client& client, int status, const std::string& body, const std::string& type, bool keep_alive, Http::Headers extra) {
			Http::Headers headers = {
				{ "Server", "taskmasterd" },
				{ "Content-Type", type },
				{ "Cache-Control", "no-store" },
				{ "X-Content-Type-Options", "nosniff" },
				{ "Connection", (keep_alive) ? "keep-alive" : "close" }
			};
			for (auto& header : extra) headers.push_back(header);

			if (!keep_alive) client.close_after_write = true;
			send(client, Http::build_response(status, headers, body));
		}

	#pragma endregion

	#pragma region "Respond JSON"

		void HttpServer::respond_json(Client& client, int status, const Json& body, bool keep_alive, Http::Headers extra) {
			respond(client, status, body.dump() + "\n", "application/json", keep_alive, extra);
		}

	#pragma endregion

	#pragma region "Respond Error"

		void HttpServer::respond_error(Client& client, int status, const std::string& message, bool keep_alive) {
			Json body = Json::object();
			body["error"] = message;
			respond_json(client, status, body, keep_alive);
		}

	#pragma endregion

#pragma endregion

#pragma region "Authentication"

	#pragma region "Required"

		bool HttpServer::auth_required(const Client& client) const {
			if (client.is_unix)	return (!tskm.unix_server.username.empty());
			else				return (!tskm.inet_server.username.empty());
		}

	#pragma endregion

	#pragma region "Check Credentials"

		// The password can be in plain text or as {SHA} followed by the SHA-1 in hexadecimal
		bool HttpServer::check_credentials(const Client& client, const std::string& username, const std::string& password) const {
			const std::string& expected_user = (client.is_unix) ? tskm.unix_server.username : tskm.inet_server.username;
			const std::string& expected_pass = (client.is_unix) ? tskm.unix_server.password : tskm.inet_server.password;

			bool user_ok = Crypto::safe_equal(username, expected_user);
			bool pass_ok;
			if (expected_pass.size() == 45 && Utils::toLower(expected_pass.substr(0, 5)) == "{sha}")
				pass_ok = Crypto::safe_equal(Crypto::sha1_hex(password), Utils::toLower(expected_pass.substr(5)));
			else
				pass_ok = Crypto::safe_equal(password, expected_pass);

			return (user_ok && pass_ok);
		}

	#pragma endregion

	#pragma region "Session Token"

		std::string HttpServer::session_token(const Http::Request& request) const {
			std::string cookies = request.header("cookie");
			size_t start = 0;

			while (start < cookies.size()) {
				size_t end = cookies.find(';', start);
				std::string cookie = Http::trim(cookies.substr(start, (end == std::string::npos) ? std::string::npos : end - start));
				if (cookie.compare(0, 11, "tm_session=") == 0) return (cookie.substr(11));
				if (end == std::string::npos) break;
				start = end + 1;
			}

			return {};
		}

	#pragma endregion

	#pragma region "Blocked"

		// Too many failed logins from the same peer
		bool HttpServer::blocked(const Client& client) {
			std::string key = (client.is_unix) ? "unix" : client.peer.substr(0, client.peer.rfind(':'));
			auto it = failures.find(key);
			if (it == failures.end()) return (false);

			uint64_t now = Utils::monotonic_ms();
			if (it->second.blocked_until > now) return (true);
			if (it->second.blocked_until || now - it->second.first_ms > FAILURE_WINDOW_MS) failures.erase(it);

			return (false);
		}

	#pragma endregion

	#pragma region "Add Failure"

		void HttpServer::add_failure(const Client& client) {
			std::string key = (client.is_unix) ? "unix" : client.peer.substr(0, client.peer.rfind(':'));
			uint64_t now = Utils::monotonic_ms();
			Failures& entry = failures[key];

			if (now - entry.first_ms > FAILURE_WINDOW_MS) { entry.count = 0; entry.first_ms = now; }
			entry.count++;

			Log.warning("Http: authentication failed for " + client.peer);
			if (entry.count >= MAX_FAILURES) {
				entry.blocked_until = now + BLOCK_MS;
				Log.warning("Http: too many failed logins from " + key + ", blocked for " + std::to_string(BLOCK_MS / 1000) + " seconds");
			}
		}

	#pragma endregion

	#pragma region "Authenticated"

		// Basic authentication (taskmasterctl) or a session cookie (web)
		bool HttpServer::authenticated(const Client& client, const Http::Request& request) {
			if (!auth_required(client)) return (true);

			std::string token = session_token(request);
			if (!token.empty()) {
				auto it = sessions.find(token);
				uint64_t now = Utils::monotonic_ms();
				if (it != sessions.end() && it->second > now) { it->second = now + SESSION_MS; return (true); }
				if (it != sessions.end()) sessions.erase(it);
			}

			std::string authorization = request.header("authorization");
			if (authorization.compare(0, 6, "Basic ") != 0) return (false);

			std::string decoded;
			if (!Crypto::base64_decode(Http::trim(authorization.substr(6)), decoded)) { add_failure(client); return (false); }

			size_t colon = decoded.find(':');
			if (colon == std::string::npos || !check_credentials(client, decoded.substr(0, colon), decoded.substr(colon + 1))) {
				add_failure(client);
				return (false);
			}

			return (true);
		}

	#pragma endregion

#pragma endregion

#pragma region "Routing"

	void HttpServer::handle_request(Client& client, const Http::Request& request) {
		bool				keep_alive = request.keep_alive();
		const std::string&	path = request.path;
		const std::string&	method = request.method;

		Log.debug("Http: " + client.peer + " " + method + " " + request.target);

		// Public
		if (path == "/" || path == "/index.html") {
			if (method != "GET") { respond_error(client, 405, "method not allowed", keep_alive); return; }
			web_index(client, keep_alive);
			return;
		}
		if (path == "/favicon.ico") { respond(client, 204, "", "image/x-icon", keep_alive); return; }
		if (path.compare(0, 5, "/api/") != 0) { respond_error(client, 404, "not found", keep_alive); return; }

		if (blocked(client)) { respond_error(client, 429, "too many failed logins, try again later", keep_alive); return; }

		if (path == "/api/auth")	{ api_auth(client, request, keep_alive);	return; }
		if (path == "/api/login")	{
			if (method != "POST") { respond_error(client, 405, "method not allowed", keep_alive); return; }
			api_login(client, request, keep_alive);
			return;
		}

		// Authenticated
		if (!authenticated(client, request)) {
			if (blocked(client))	respond_error(client, 429, "too many failed logins, try again later", keep_alive);
			else					respond_error(client, 401, "authentication required", keep_alive);
			return;
		}

		// Requests with a body must be JSON: a web page from another origin cannot send it without CORS
		if (method == "POST" && !request.body.empty() && Http::lower(request.header("content-type")).find("application/json") == std::string::npos) {
			respond_error(client, 400, "the body must be application/json", keep_alive);
			return;
		}

		auto is = [&](const char *route_method, const char *route_path) { return (method == route_method && path == route_path); };

		if		(is("GET",  "/api/version"))	api_version(client, keep_alive);
		else if	(is("POST", "/api/logout"))		api_logout(client, request, keep_alive);
		else if	(is("GET",  "/api/status"))		api_status(client, request, keep_alive);
		else if	(is("GET",  "/api/programs"))	api_programs(client, keep_alive);
		else if	(is("POST", "/api/start"))		api_command(client, request, "start", keep_alive);
		else if	(is("POST", "/api/stop"))		api_command(client, request, "stop", keep_alive);
		else if	(is("POST", "/api/restart"))	api_command(client, request, "restart", keep_alive);
		else if	(is("POST", "/api/signal"))		api_signal(client, request, keep_alive);
		else if	(is("POST", "/api/clear"))		api_clear(client, request, keep_alive);
		else if	(is("POST", "/api/reload"))		api_reload(client, keep_alive);
		else if	(is("POST", "/api/shutdown"))	api_shutdown(client, keep_alive);
		else if	(is("GET",  "/api/pid"))		api_pid(client, keep_alive);
		else if	(is("GET",  "/api/history"))	api_history(client, request, keep_alive);
		else if	(is("GET",  "/api/tail"))		api_tail(client, request, keep_alive);
		else if	(is("GET",  "/api/maintail"))	api_maintail(client, request, keep_alive);
		else if	(is("GET",  "/api/attach"))		api_attach(client, request);
		else {
			static const char *known[] = { "/api/version", "/api/logout", "/api/status", "/api/programs", "/api/start", "/api/stop", "/api/restart", "/api/signal", "/api/clear", "/api/reload", "/api/shutdown", "/api/pid", "/api/history", "/api/tail", "/api/maintail", "/api/attach" };
			for (const char *route : known) if (path == route) { respond_error(client, 405, "method not allowed", keep_alive); return; }
			respond_error(client, 404, "not found", keep_alive);
		}
	}

#pragma endregion

#pragma region "Tick"

	// Advances the streams and the commands that wait for processes. Returns the milliseconds until the next check, or -1
	int HttpServer::tick() {
		uint64_t			now = Utils::monotonic_ms();
		int					next_check = -1;
		std::vector<int>	idle;

		std::vector<int> fds;
		for (auto& [fd, client] : clients) fds.push_back(fd);

		for (int fd : fds) {
			auto it = clients.find(fd);
			if (it == clients.end()) continue;
			Client& client = it->second;

			if (client.pending) {
				check_pending(client);
				if (clients.find(fd) == clients.end()) continue;
				if (client.pending) next_check = (next_check < 0 || next_check > 1000) ? 1000 : next_check;
			}

			if (client.mode != Mode::HTTP) {
				push_streams(client);
				continue;
			}

			if (!client.pending && client.out.empty() && now - client.last_activity > IDLE_TIMEOUT_MS) idle.push_back(fd);
		}

		for (int fd : idle) close_client(fd);

		// Expired sessions
		for (auto it = sessions.begin(); it != sessions.end(); ) {
			if (it->second <= now)	it = sessions.erase(it);
			else					++it;
		}

		if (!clients.empty() && next_check < 0) next_check = 60 * 1000;

		return (next_check);
	}

#pragma endregion

#pragma region "Forget Process"

	// A process is going to be deleted: nothing can keep a pointer to it
	void HttpServer::forget_process(const Process *proc) {
		std::vector<int> to_flush;

		for (auto& [fd, client] : clients) {
			for (auto& pending : client.pending_procs) {
				if (pending.proc != proc) continue;
				pending.proc = nullptr;
				if (!pending.done) { pending.done = true; pending.ok = false; pending.message = "removed"; }
			}

			if (client.proc != proc) continue;
			client.proc = nullptr;
			if (client.mode == Mode::TAIL) {
				client.out += "0\r\n\r\n";
			} else if (client.mode == Mode::ATTACH) {
				Json message = Json::object();
				message["type"] = "removed";
				client.out += WebSocket::encode(WebSocket::TEXT, message.dump(), false);
				client.out += WebSocket::encode(WebSocket::CLOSE, "", false);
			} else continue;

			client.close_after_write = true;
			to_flush.push_back(fd);
		}

		// flush() can close (and erase) the client, so it is not called while iterating
		for (int fd : to_flush) {
			auto it = clients.find(fd);
			if (it != clients.end()) flush(it->second);
		}
	}

#pragma endregion
