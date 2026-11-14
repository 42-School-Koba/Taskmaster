#pragma once

#pragma region "Includes"

	#include "Http.hpp"
	#include "Json.hpp"

	#include <string>															// std::string
	#include <cstdint>															// uint64_t
	#include <map>																// std::map
	#include <unordered_map>													// std::unordered_map
	#include <vector>															// std::vector

#pragma endregion

#pragma region "HttpServer"

	class Process;
	class HttpServer {

		public:

			// Constructors
			HttpServer() = default;
			HttpServer(const HttpServer&) = delete;
			HttpServer(HttpServer&&) = delete;
			~HttpServer() = default;

			// Overloads
			HttpServer& operator=(const HttpServer&) = delete;
			HttpServer& operator=(HttpServer&&) = delete;

			// Methods
			void	add_client(int fd, bool is_unix, const std::string& peer);
			void	handle(int fd, uint32_t events);
			int		tick();
			void	forget_process(const Process *proc);
			void	close_all();

		private:

			// Constants
			static constexpr size_t		MAX_CLIENTS = 256;
			static constexpr size_t		MAX_OUTPUT = 8 * 1024 * 1024;				// A client that does not read is closed
			static constexpr uint64_t	IDLE_TIMEOUT_MS = 10 * 60 * 1000;
			static constexpr uint64_t	SESSION_MS = 12 * 60 * 60 * 1000;
			static constexpr int		MAX_FAILURES = 5;
			static constexpr uint64_t	FAILURE_WINDOW_MS = 60 * 1000;
			static constexpr uint64_t	BLOCK_MS = 60 * 1000;

			// Structures
			enum class Mode { HTTP, TAIL, MAINTAIL, ATTACH };

			struct PendingProcess {
				Process		*proc;
				std::string	name;
				bool		done;
				bool		ok;
				std::string	message;
				uint32_t	run_count;
			};

			struct Client {
				int							fd = -1;
				bool						is_unix = false;
				std::string					peer;
				std::string					in;
				std::string					out;
				Mode						mode = Mode::HTTP;
				bool						close_after_write = false;
				bool						want_write = false;
				uint64_t					last_activity = 0;

				// Streams (tail, maintail, attach)
				Process						*proc = nullptr;
				bool						stream_stderr = false;
				uint64_t					offset = 0;
				uint64_t					offset_err = 0;
				std::string					last_state;
				std::string					attach_input;
				std::string					ws_message;						// Fragmented message
				uint8_t						ws_opcode = 0;

				// Command waiting for the processes
				bool						pending = false;
				bool						pending_keep_alive = true;
				std::string					pending_action;
				std::vector<PendingProcess>	pending_procs;
				uint64_t					pending_deadline = 0;
			};

			struct Failures {
				int			count = 0;
				uint64_t	first_ms = 0;
				uint64_t	blocked_until = 0;
			};

			// Variables
			std::unordered_map<int, Client>	clients;
			std::map<std::string, uint64_t>	sessions;							// Token, expiration
			std::map<std::string, Failures>	failures;							// Peer, failed logins

			// Connection
			void		read_client(Client& client);
			void		flush(Client& client);
			void		send(Client& client, const std::string& data);
			void		close_client(int fd);
			void		process_input(Client& client);

			// Responses
			void		respond(Client& client, int status, const std::string& body, const std::string& type, bool keep_alive, Http::Headers extra = {});
			void		respond_json(Client& client, int status, const Json& body, bool keep_alive, Http::Headers extra = {});
			void		respond_error(Client& client, int status, const std::string& message, bool keep_alive);

			// Authentication
			bool		auth_required(const Client& client) const;
			bool		check_credentials(const Client& client, const std::string& username, const std::string& password) const;
			bool		authenticated(const Client& client, const Http::Request& request);
			bool		blocked(const Client& client);
			void		add_failure(const Client& client);
			std::string	session_token(const Http::Request& request) const;

			// Routing
			void		handle_request(Client& client, const Http::Request& request);

			// API
			void		api_version(Client& client, bool keep_alive);
			void		api_auth(Client& client, const Http::Request& request, bool keep_alive);
			void		api_login(Client& client, const Http::Request& request, bool keep_alive);
			void		api_logout(Client& client, const Http::Request& request, bool keep_alive);
			void		api_status(Client& client, const Http::Request& request, bool keep_alive);
			void		api_programs(Client& client, bool keep_alive);
			void		api_command(Client& client, const Http::Request& request, const std::string& action, bool keep_alive);
			void		api_signal(Client& client, const Http::Request& request, bool keep_alive);
			void		api_clear(Client& client, const Http::Request& request, bool keep_alive);
			void		api_reload(Client& client, bool keep_alive);
			void		api_shutdown(Client& client, bool keep_alive);
			void		api_pid(Client& client, bool keep_alive);
			void		api_history(Client& client, const Http::Request& request, bool keep_alive);
			void		api_tail(Client& client, const Http::Request& request, bool keep_alive);
			void		api_maintail(Client& client, const Http::Request& request, bool keep_alive);
			void		api_attach(Client& client, const Http::Request& request);
			void		web_index(Client& client, bool keep_alive);

			// Helpers
			Process*	find_one(const std::string& target, std::string& error);
			bool		parse_targets(const Http::Request& request, Json& body, std::vector<std::string>& targets, std::string& error);
			Json		process_json(const Process& proc);

			// Streams
			void		push_streams(Client& client);
			void		check_pending(Client& client);
			void		handle_websocket(Client& client);

	};

#pragma endregion
