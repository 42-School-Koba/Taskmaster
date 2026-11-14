#pragma region "Includes"

	#include "Taskmaster/Taskmaster.hpp"
	#include "Servers/Web.hpp"
	#include "Crypto.hpp"
	#include "WebSocket.hpp"

	#include <algorithm>														// std::find(), std::reverse()
	#include <csignal>															// SIGHUP...
	#include <unistd.h>															// write()
	#include <sys/ioctl.h>														// ioctl(), TIOCSWINSZ

#pragma endregion

#pragma region "Helpers"

	#pragma region "Find One"

		// A target that must resolve to a single process (tail, history, attach)
		Process* HttpServer::find_one(const std::string& target, std::string& error) {
			std::vector<Process*> procs = tskm.find_processes(target, error);
			if (!error.empty()) return (nullptr);

			if (procs.size() != 1) {
				error = "'" + target + "' matches " + std::to_string(procs.size()) + " processes, use program:process";
				return (nullptr);
			}

			return (procs[0]);
		}

	#pragma endregion

	#pragma region "Parse Targets"

		// Body: {"targets": ["a", "b:*"]} or {"target": "a"}
		bool HttpServer::parse_targets(const Http::Request& request, Json& body, std::vector<std::string>& targets, std::string& error) {
			bool ok = true;
			body = (request.body.empty()) ? Json::object() : Json::parse(request.body, &ok);
			if (!ok || !body.is_object()) { error = "invalid JSON body"; return (false); }

			if (body["targets"].is_array()) {
				for (const auto& item : body["targets"].items())
					if (item.is_string() && !item.as_string().empty()) targets.push_back(item.as_string());
			}
			if (body["target"].is_string() && !body["target"].as_string().empty()) targets.push_back(body["target"].as_string());

			if (targets.empty()) { error = "no targets"; return (false); }
			return (true);
		}

	#pragma endregion

	#pragma region "Process JSON"

		Json HttpServer::process_json(const Process& proc) {
			Json json = Json::object();
			std::string group = proc.program_name;

			for (const auto& program : tskm.programs) {
				if (program.name != proc.program_name || program.removing) continue;
				if (!program.groups.empty()) group = program.groups[0];
				break;
			}

			json["name"]			= proc.name;
			json["program"]			= proc.program_name;
			json["group"]			= group;
			json["state"]			= proc.state_name();
			json["description"]		= proc.description();
			json["pid"]				= static_cast<int>(proc.pid);
			json["start"]			= static_cast<long long>(proc.start_time);
			json["stop"]			= static_cast<long long>(proc.stop_time);
			json["now"]				= static_cast<long long>(time(nullptr));
			json["exit_code"]		= proc.exit_code;
			json["exit_reason"]		= proc.exit_reason;
			json["spawn_error"]		= proc.spawn_error;
			json["restart_count"]	= proc.restart_count;
			json["priority"]		= proc.priority;
			json["autostart"]		= proc.autostart;
			json["tty"]				= proc.tty_mode;
			json["stdout_logfile"]	= proc.stdout_logfile;
			json["stderr_logfile"]	= (proc.redirect_stderr) ? std::string("(redirected to stdout)") : proc.stderr_logfile;

			return (json);
		}

	#pragma endregion

#pragma endregion

#pragma region "API"

	#pragma region "Version"

		void HttpServer::api_version(Client& client, bool keep_alive) {
			Json body = Json::object();
			body["version"]		= TASKMASTER_VERSION;
			body["identifier"]	= tskm.identifier;
			body["pid"]			= static_cast<int>(tskm.pid);
			respond_json(client, 200, body, keep_alive);
		}

	#pragma endregion

	#pragma region "Auth"

		void HttpServer::api_auth(Client& client, const Http::Request& request, bool keep_alive) {
			Json body = Json::object();
			body["required"]		= auth_required(client);
			body["authenticated"]	= !auth_required(client) || (sessions.count(session_token(request)) && sessions[session_token(request)] > Utils::monotonic_ms());
			respond_json(client, 200, body, keep_alive);
		}

	#pragma endregion

	#pragma region "Login"

		void HttpServer::api_login(Client& client, const Http::Request& request, bool keep_alive) {
			bool ok = true;
			Json body = Json::parse(request.body, &ok);
			if (!ok || !body.is_object()) { respond_error(client, 400, "invalid JSON body", keep_alive); return; }

			if (auth_required(client) && !check_credentials(client, body["username"].as_string(), body["password"].as_string())) {
				add_failure(client);
				respond_error(client, (blocked(client)) ? 429 : 401, "invalid username or password", keep_alive);
				return;
			}

			std::string token = Crypto::to_hex(Crypto::random_bytes(32));
			sessions[token] = Utils::monotonic_ms() + SESSION_MS;

			Json result = Json::object();
			result["ok"] = true;
			Log.info("Http: web session started from " + client.peer);
			respond_json(client, 200, result, keep_alive, { { "Set-Cookie", "tm_session=" + token + "; Path=/; HttpOnly; SameSite=Strict; Max-Age=" + std::to_string(SESSION_MS / 1000) } });
		}

	#pragma endregion

	#pragma region "Logout"

		void HttpServer::api_logout(Client& client, const Http::Request& request, bool keep_alive) {
			sessions.erase(session_token(request));

			Json result = Json::object();
			result["ok"] = true;
			respond_json(client, 200, result, keep_alive, { { "Set-Cookie", "tm_session=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0" } });
		}

	#pragma endregion

	#pragma region "Status"

		// GET /api/status[?target=x&target=y]
		void HttpServer::api_status(Client& client, const Http::Request& request, bool keep_alive) {
			std::vector<std::string>	targets = request.params("target");
			std::vector<Process*>		procs;
			Json						body = Json::object();
			Json						errors = Json::array();

			if (targets.empty()) procs = tskm.all_processes();
			for (const auto& target : targets) {
				std::string error;
				for (Process *proc : tskm.find_processes(target, error))
					if (std::find(procs.begin(), procs.end(), proc) == procs.end()) procs.push_back(proc);
				if (!error.empty()) {
					Json item = Json::object();
					item["name"] = target;
					item["error"] = error;
					errors.push(item);
				}
			}

			Json list = Json::array();
			for (Process *proc : procs) if (!proc->removing) list.push(process_json(*proc));

			body["processes"]		= list;
			body["errors"]			= errors;
			body["shutting_down"]	= tskm.shutting_down;
			respond_json(client, 200, body, keep_alive);
		}

	#pragma endregion

	#pragma region "Programs"

		// GET /api/programs (like 'avail' in supervisor)
		void HttpServer::api_programs(Client& client, bool keep_alive) {
			Json list = Json::array();

			for (const auto& program : tskm.programs) {
				if (program.removing) continue;

				Json item = Json::object();
				Json groups = Json::array();
				for (const auto& group : program.groups) groups.push(group);

				std::string command;
				if (!program.processes.empty())
					for (const auto& arg : program.processes.front().arguments) command += ((command.empty()) ? "" : " ") + arg;

				item["name"]		= program.name;
				item["groups"]		= groups;
				item["numprocs"]	= program.numprocs;
				item["disabled"]	= program.disabled;
				item["command"]		= command;
				item["autostart"]	= (!program.processes.empty() && program.processes.front().autostart);
				item["priority"]	= (program.processes.empty()) ? 999 : program.processes.front().priority;
				list.push(item);
			}

			Json group_list = Json::array();
			for (const auto& group : tskm.groups) {
				Json item = Json::object();
				Json members = Json::array();
				for (const auto& name : group.programs) members.push(Utils::trim(name));
				item["name"] = group.name;
				item["programs"] = members;
				item["priority"] = group.priority;
				group_list.push(item);
			}

			Json body = Json::object();
			body["programs"] = list;
			body["groups"] = group_list;
			respond_json(client, 200, body, keep_alive);
		}

	#pragma endregion

	#pragma region "Command"

		// POST /api/start, /api/stop, /api/restart  {"targets": [...], "wait": true}
		// With wait, the answer is sent when every process has finished starting or stopping (like supervisor)
		void HttpServer::api_command(Client& client, const Http::Request& request, const std::string& action, bool keep_alive) {
			Json						body;
			std::vector<std::string>	targets;
			std::string					error;

			if (!parse_targets(request, body, targets, error)) { respond_error(client, 400, error, keep_alive); return; }
			if (tskm.shutting_down) { respond_error(client, 503, "taskmasterd is shutting down", keep_alive); return; }

			bool wait = body["wait"].as_bool(true);

			std::vector<PendingProcess>	results;
			std::vector<Process*>		procs;

			for (const auto& target : targets) {
				std::string target_error;
				std::vector<Process*> found = tskm.find_processes(target, target_error);
				if (!target_error.empty()) { results.push_back({ nullptr, target, true, false, target_error, 0 }); continue; }
				for (Process *proc : found)
					if (std::find(procs.begin(), procs.end(), proc) == procs.end()) procs.push_back(proc);
			}

			// Stops go in reverse priority order, starts in priority order
			std::stable_sort(procs.begin(), procs.end(), [](const Process *a, const Process *b) { return (a->priority < b->priority); });
			if (action == "stop") std::reverse(procs.begin(), procs.end());

			for (Process *proc : procs) {
				std::string	message;
				uint32_t	run_count = proc->run_count;
				int			result;

				if		(action == "start")	result = proc->start(message);
				else if	(action == "stop")	result = proc->stop(message);
				else						result = proc->restart(message);

				if (result)		results.push_back({ proc, proc->name, true, false, message, run_count });
				else if (!wait)	results.push_back({ proc, proc->name, true, true, message, run_count });
				else			results.push_back({ proc, proc->name, false, false, message, run_count });
			}

			client.pending				= true;
			client.pending_keep_alive	= keep_alive;
			client.pending_action		= action;
			client.pending_procs		= results;
			client.pending_deadline		= Utils::monotonic_ms() + 3600 * 1000;

			check_pending(client);
		}

	#pragma endregion

	#pragma region "Signal"

		// POST /api/signal  {"targets": [...], "signal": "HUP"}
		void HttpServer::api_signal(Client& client, const Http::Request& request, bool keep_alive) {
			Json						body;
			std::vector<std::string>	targets;
			std::string					error;

			if (!parse_targets(request, body, targets, error)) { respond_error(client, 400, error, keep_alive); return; }

			std::string name = Utils::toUpper(body["signal"].as_string());
			if (body["signal"].is_number()) name = std::to_string(body["signal"].as_int());
			if (name.compare(0, 3, "SIG") != 0 && !Utils::isDigit(name)) name = "SIG" + name;

			int signum = 0;
			if (Utils::isDigit(name) && !name.empty())	signum = std::atoi(name.c_str());
			else for (size_t i = 1; i < Signal::signals.size(); ++i) if (Signal::signals[i] == name) { signum = static_cast<int>(i); break; }
			if (signum <= 0 || signum >= static_cast<int>(Signal::signals.size())) { respond_error(client, 400, "invalid signal", keep_alive); return; }

			Json list = Json::array();
			for (const auto& target : targets) {
				std::string target_error;
				std::vector<Process*> procs = tskm.find_processes(target, target_error);
				if (!target_error.empty()) {
					Json item = Json::object(); item["name"] = target; item["ok"] = false; item["message"] = target_error;
					list.push(item);
					continue;
				}
				for (Process *proc : procs) {
					std::string message;
					int result = proc->send_signal(signum, message);
					Json item = Json::object(); item["name"] = proc->name; item["ok"] = (result == 0); item["message"] = message;
					list.push(item);
				}
			}

			Json result = Json::object();
			result["results"] = list;
			respond_json(client, 200, result, keep_alive);
		}

	#pragma endregion

	#pragma region "Clear"

		// POST /api/clear  {"targets": [...]}  Empties the log files and the buffers of the processes
		void HttpServer::api_clear(Client& client, const Http::Request& request, bool keep_alive) {
			Json						body;
			std::vector<std::string>	targets;
			std::string					error;

			if (!parse_targets(request, body, targets, error)) { respond_error(client, 400, error, keep_alive); return; }

			Json list = Json::array();
			for (const auto& target : targets) {
				std::string target_error;
				std::vector<Process*> procs = tskm.find_processes(target, target_error);
				if (!target_error.empty()) {
					Json item = Json::object(); item["name"] = target; item["ok"] = false; item["message"] = target_error;
					list.push(item);
					continue;
				}
				for (Process *proc : procs) {
					proc->out.clear();
					proc->err.clear();
					Json item = Json::object(); item["name"] = proc->name; item["ok"] = true; item["message"] = "cleared";
					list.push(item);
				}
			}

			Json result = Json::object();
			result["results"] = list;
			respond_json(client, 200, result, keep_alive);
		}

	#pragma endregion

	#pragma region "Reload"

		// POST /api/reload  Same as SIGHUP. Answers with what changed and the configuration errors
		void HttpServer::api_reload(Client& client, bool keep_alive) {
			if (tskm.shutting_down) { respond_error(client, 503, "taskmasterd is shutting down", keep_alive); return; }

			Log.info("Http: configuration reload requested by " + client.peer);
			int result = Config.reload();

			static const char *levels[] = { "debug", "info", "warning", "error", "critical" };
			Json errors = Json::array();
			for (const auto& error : Utils::errors) {
				Json item = Json::object();
				item["level"]	= levels[(error.level < 5) ? error.level : 4];
				item["file"]	= error.filename;
				item["line"]	= error.line;
				item["message"]	= error.msg;
				errors.push(item);
			}

			auto to_json = [](const std::vector<std::string>& names) { Json list = Json::array(); for (const auto& name : names) list.push(name); return (list); };

			Json body = Json::object();
			body["ok"]		= (result != 1);
			body["added"]	= to_json(tskm.last_reload.added);
			body["changed"]	= to_json(tskm.last_reload.changed);
			body["removed"]	= to_json(tskm.last_reload.removed);
			body["errors"]	= errors;
			if (result == 1) body["error"] = "no configuration file could be loaded";

			auto it = clients.find(client.fd);
			if (it != clients.end()) respond_json(client, 200, body, keep_alive);
		}

	#pragma endregion

	#pragma region "Shutdown"

		void HttpServer::api_shutdown(Client& client, bool keep_alive) {
			(void) keep_alive;
			Log.info("Http: shutdown requested by " + client.peer);

			Json body = Json::object();
			body["ok"] = true;
			respond_json(client, 200, body, false);

			tskm.shutdown();
		}

	#pragma endregion

	#pragma region "Pid"

		void HttpServer::api_pid(Client& client, bool keep_alive) {
			Json body = Json::object();
			body["pid"] = static_cast<int>(tskm.pid);
			respond_json(client, 200, body, keep_alive);
		}

	#pragma endregion

	#pragma region "History"

		// GET /api/history?name=x&lines=N
		void HttpServer::api_history(Client& client, const Http::Request& request, bool keep_alive) {
			std::string error;
			Process *proc = find_one(request.param("name"), error);
			if (!proc) { respond_error(client, 404, error, keep_alive); return; }

			long lines = Utils::parse_number(request.param("lines"), 1, 500, 50);
			size_t start = (proc->history.size() > static_cast<size_t>(lines)) ? proc->history.size() - static_cast<size_t>(lines) : 0;

			Json list = Json::array();
			for (size_t i = start; i < proc->history.size(); ++i) {
				const StatusEvent& event = proc->history[i];
				Json item = Json::object();
				item["time"]		= static_cast<long long>(event.event_time);
				item["state"]		= tskm.status_names[static_cast<int>(event.status)];
				item["exit_code"]	= event.exit_code;
				list.push(item);
			}

			Json body = Json::object();
			body["name"] = proc->name;
			body["events"] = list;
			respond_json(client, 200, body, keep_alive);
		}

	#pragma endregion

	#pragma region "Tail"

		// GET /api/tail?name=x&stream=stdout|stderr&bytes=N&follow=1
		void HttpServer::api_tail(Client& client, const Http::Request& request, bool keep_alive) {
			std::string error;
			Process *proc = find_one(request.param("name"), error);
			if (!proc) { respond_error(client, 404, error, keep_alive); return; }

			std::string stream = request.param("stream");
			if (stream.empty()) stream = "stdout";
			if (stream != "stdout" && stream != "stderr") { respond_error(client, 400, "stream must be stdout or stderr", keep_alive); return; }

			bool				use_err = (stream == "stderr");
			const ProcessOutput& output = (use_err) ? proc->err : proc->out;
			size_t				bytes = static_cast<size_t>(Utils::parse_number(request.param("bytes"), 0, 64 * 1024, 1600));
			std::string			follow = request.param("follow");
			uint64_t			offset = 0;
			std::string			data = output.tail(bytes, &offset);

			if (follow != "1" && follow != "true") {
				respond(client, 200, data, "text/plain; charset=utf-8", keep_alive, { { "X-Taskmaster-Offset", std::to_string(offset) } });
				return;
			}

			client.mode = Mode::TAIL;
			client.proc = proc;
			client.stream_stderr = use_err;
			client.offset = offset;

			send(client, Http::build_response(200, {
				{ "Server", "taskmasterd" },
				{ "Content-Type", "text/plain; charset=utf-8" },
				{ "Cache-Control", "no-store" },
				{ "X-Content-Type-Options", "nosniff" },
				{ "Transfer-Encoding", "chunked" }
			}, "") + Http::chunk(data));
		}

	#pragma endregion

	#pragma region "Maintail"

		// GET /api/maintail?bytes=N&follow=1  The log of taskmasterd
		void HttpServer::api_maintail(Client& client, const Http::Request& request, bool keep_alive) {
			size_t		bytes = static_cast<size_t>(Utils::parse_number(request.param("bytes"), 0, 64 * 1024, 1600));
			std::string	follow = request.param("follow");
			uint64_t	total = Log.get_log_total();

			std::string data;
			for (const auto& line : Log.get_log(Log.get_buffer_max_size())) data += line;
			if (data.size() > bytes) data = data.substr(data.size() - bytes);

			if (follow != "1" && follow != "true") {
				respond(client, 200, data, "text/plain; charset=utf-8", keep_alive);
				return;
			}

			client.mode = Mode::MAINTAIL;
			client.offset = total;

			send(client, Http::build_response(200, {
				{ "Server", "taskmasterd" },
				{ "Content-Type", "text/plain; charset=utf-8" },
				{ "Cache-Control", "no-store" },
				{ "X-Content-Type-Options", "nosniff" },
				{ "Transfer-Encoding", "chunked" }
			}, "") + Http::chunk(data));
		}

	#pragma endregion

	#pragma region "Attach"

		// GET /api/attach?name=x  WebSocket: binary frames are the terminal, text frames are JSON messages
		//   server -> client: {"type":"state","state":"RUNNING","pid":123}  {"type":"removed"}
		//   client -> server: {"type":"resize","rows":24,"cols":80}
		void HttpServer::api_attach(Client& client, const Http::Request& request) {
			if (Http::lower(request.header("upgrade")) != "websocket" || Http::lower(request.header("connection")).find("upgrade") == std::string::npos) {
				respond_error(client, 400, "attach needs a WebSocket connection", false);
				return;
			}

			std::string key = request.header("sec-websocket-key");
			if (key.empty() || request.header("sec-websocket-version") != "13") {
				respond(client, 400, "", "text/plain", false, { { "Sec-WebSocket-Version", "13" } });
				return;
			}

			// Browsers do not apply CORS to WebSockets: a page from another site must not use this session
			std::string origin = request.header("origin");
			if (!origin.empty()) {
				size_t scheme = origin.find("://");
				std::string origin_host = (scheme == std::string::npos) ? origin : origin.substr(scheme + 3);
				if (Http::lower(origin_host) != Http::lower(request.header("host"))) {
					Log.warning("Http: attach from " + client.peer + " rejected, origin " + origin + " is not this server");
					respond_error(client, 403, "origin not allowed", false);
					return;
				}
			}

			std::string error;
			Process *proc = find_one(request.param("name"), error);
			if (!proc) { respond_error(client, 404, error, false); return; }

			client.mode = Mode::ATTACH;
			client.proc = proc;

			send(client, Http::build_response(101, {
				{ "Upgrade", "websocket" },
				{ "Connection", "Upgrade" },
				{ "Sec-WebSocket-Accept", WebSocket::accept_key(key) }
			}, ""));

			// What the terminal had (so the screen is not empty)
			std::string recent = proc->out.raw_tail(16 * 1024, &client.offset);
			proc->err.raw_tail(0, &client.offset_err);
			if (!recent.empty() && clients.count(client.fd)) send(client, WebSocket::encode(WebSocket::BINARY, recent, false));

			Log.info("Http: " + client.peer + " attached to " + proc->name);
		}

	#pragma endregion

	#pragma region "Web"

		void HttpServer::web_index(Client& client, bool keep_alive) {
			static const std::string page(Web::index_html, Web::index_size);
			static const std::string policy =
				"default-src 'self'; "
				"script-src 'self' 'unsafe-inline' https://cdn.jsdelivr.net; "
				"style-src 'self' 'unsafe-inline' https://cdn.jsdelivr.net; "
				"img-src 'self' data:; connect-src 'self' ws: wss:; "
				"frame-ancestors 'none'; base-uri 'none'; form-action 'self'";

			respond(client, 200, page, "text/html; charset=utf-8", keep_alive, {
				{ "X-Frame-Options", "DENY" },
				{ "Referrer-Policy", "no-referrer" },
				{ "Content-Security-Policy", policy }
			});
		}

	#pragma endregion

#pragma endregion

#pragma region "Pending Commands"

	// Answers a start/stop/restart when every process has reached its result
	void HttpServer::check_pending(Client& client) {
		uint64_t	now = Utils::monotonic_ms();
		bool		all_done = true;

		for (auto& pending : client.pending_procs) {
			if (pending.done) continue;

			Process *proc = pending.proc;
			if (!proc) { pending.done = true; pending.ok = false; pending.message = "removed"; continue; }

			if (client.pending_action == "stop") {
				if (!proc->is_alive() && proc->status != ProcessState::STOPPING) { pending.done = true; pending.ok = true; pending.message = "stopped"; }
			} else if (!proc->restart_pending) {
				if (proc->run_count > pending.run_count) {
					pending.done = true; pending.ok = true; pending.message = (client.pending_action == "restart") ? "restarted" : "started";
				} else if (proc->status == ProcessState::FATAL) {
					pending.done = true; pending.ok = false; pending.message = (proc->spawn_error.empty()) ? "spawn error (exited too quickly)" : proc->spawn_error;
				} else if (proc->status == ProcessState::STOPPED || proc->status == ProcessState::EXITED) {
					pending.done = true; pending.ok = false; pending.message = "exited before it was running";
				}
			}

			if (!pending.done && now > client.pending_deadline) { pending.done = true; pending.ok = false; pending.message = "timed out"; }
			if (!pending.done) all_done = false;
		}

		if (!all_done) return;

		Json list = Json::array();
		for (const auto& pending : client.pending_procs) {
			Json item = Json::object();
			item["name"]	= pending.name;
			item["ok"]		= pending.ok;
			item["message"]	= pending.message;
			list.push(item);
		}

		client.pending = false;
		client.pending_procs.clear();

		Json body = Json::object();
		body["results"] = list;

		int fd = client.fd;
		respond_json(client, 200, body, client.pending_keep_alive);

		// Requests that arrived while waiting
		auto it = clients.find(fd);
		if (it != clients.end() && !it->second.in.empty()) process_input(it->second);
	}

#pragma endregion

#pragma region "Streams"

	#pragma region "Push"

		// Sends what the followed process or log has written since the last time
		void HttpServer::push_streams(Client& client) {
			int fd = client.fd;

			if (client.mode == Mode::TAIL) {
				if (!client.proc) return;
				const ProcessOutput& output = (client.stream_stderr) ? client.proc->err : client.proc->out;
				std::string data = output.since(client.offset, &client.offset);
				if (!data.empty()) send(client, Http::chunk(data));
				return;
			}

			if (client.mode == Mode::MAINTAIL) {
				uint64_t next;
				std::string data;
				for (const auto& line : Log.get_log_since(client.offset, next)) data += line;
				client.offset = next;
				if (!data.empty()) send(client, Http::chunk(data));
				return;
			}

			if (client.mode != Mode::ATTACH || !client.proc) return;
			Process *proc = client.proc;

			// Output
			std::string data = proc->out.raw_since(client.offset, &client.offset);
			if (!data.empty()) { send(client, WebSocket::encode(WebSocket::BINARY, data, false)); if (!clients.count(fd)) return; }
			data = proc->err.raw_since(client.offset_err, &client.offset_err);
			if (!data.empty()) { send(client, WebSocket::encode(WebSocket::BINARY, data, false)); if (!clients.count(fd)) return; }

			// State
			std::string state = proc->state_name() + ":" + std::to_string(proc->pid);
			if (state != client.last_state) {
				client.last_state = state;
				Json message = Json::object();
				message["type"] = "state";
				message["state"] = proc->state_name();
				message["pid"] = static_cast<int>(proc->pid);
				send(client, WebSocket::encode(WebSocket::TEXT, message.dump(), false));
				if (!clients.count(fd)) return;
			}

			// Input that could not be written before
			if (!client.attach_input.empty()) {
				int target = (proc->tty_mode) ? proc->std_master : proc->std_in;
				if (target == -1) { client.attach_input.clear(); return; }

				ssize_t n = ::write(target, client.attach_input.data(), client.attach_input.size());
				if (n > 0) client.attach_input.erase(0, static_cast<size_t>(n));
				else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) client.attach_input.clear();
			}
		}

	#pragma endregion

	#pragma region "WebSocket"

		void HttpServer::handle_websocket(Client& client) {
			int fd = client.fd;

			while (clients.count(fd)) {
				WebSocket::Frame	frame;
				int					result = WebSocket::decode(client.in, frame, true);

				if (result == WebSocket::INCOMPLETE) break;
				if (result == WebSocket::FAILED) { close_client(fd); return; }

				switch (frame.opcode) {
					case WebSocket::PING:	send(client, WebSocket::encode(WebSocket::PONG, frame.payload, false));	continue;
					case WebSocket::PONG:	continue;
					case WebSocket::CLOSE:
						Log.info("Http: " + client.peer + " detached");
						client.out += WebSocket::encode(WebSocket::CLOSE, "", false);
						client.close_after_write = true;
						flush(client);
						return;
					case WebSocket::CONTINUATION:
						client.ws_message += frame.payload;
						if (!frame.fin) continue;
						frame.payload = client.ws_message;
						frame.opcode = client.ws_opcode;
						client.ws_message.clear();
						break;
					default:
						if (!frame.fin) { client.ws_message = frame.payload; client.ws_opcode = frame.opcode; continue; }
						break;
				}

				Process *proc = client.proc;
				if (!proc) continue;

				if (frame.opcode == WebSocket::BINARY) {
					// Keyboard: to the terminal or to stdin
					client.attach_input += frame.payload;
					if (client.attach_input.size() > 64 * 1024) client.attach_input.erase(0, client.attach_input.size() - 64 * 1024);
				} else if (frame.opcode == WebSocket::TEXT) {
					bool ok = true;
					Json message = Json::parse(frame.payload, &ok);
					if (!ok || message["type"].as_string() != "resize") continue;

					int rows = static_cast<int>(message["rows"].as_int(0));
					int cols = static_cast<int>(message["cols"].as_int(0));
					if (rows <= 0 || cols <= 0 || rows > 1000 || cols > 1000) continue;

					proc->std_rows = static_cast<uint16_t>(rows);
					proc->std_cols = static_cast<uint16_t>(cols);
					if (proc->std_master != -1) {
						struct winsize ws = {};
						ws.ws_row = static_cast<unsigned short>(rows);
						ws.ws_col = static_cast<unsigned short>(cols);
						ioctl(proc->std_master, TIOCSWINSZ, &ws);
					}
				}
			}

			if (clients.count(fd)) push_streams(clients[fd]);
		}

	#pragma endregion

#pragma endregion
