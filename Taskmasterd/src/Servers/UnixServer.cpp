#pragma region "Includes"

	#include "Taskmaster/Taskmaster.hpp"

	#include <cstring>															// strerror()
	#include <unistd.h>															// gethostname(), close()
	#include <sys/stat.h>														// chmod()
	#include <pwd.h>															// struct passwd, getpwuid(), getpwnam()
	#include <grp.h>															// getgrgid()
	#include <filesystem>														// std::filesistem::path()
	#include <sstream>															// std::stringstream
	#include <sys/socket.h>														// socket()
	#include <sys/un.h>															// struct sockaddr_un
	#include <iostream>

#pragma endregion

#pragma region "Constructors"

	UnixServer::~UnixServer() {
		close();
	}

#pragma endregion

#pragma region "Configuration"

	#pragma region "Validate"

		std::string UnixServer::validate(const std::string& key, ConfigParser::ConfigEntry *entry) {
			if (key.empty() || !entry) return {};

			if (key == "chmod" && !Utils::valid_chmod(entry->value)) {
				Utils::error_add(entry->filename, "[" + section + "] " + key + ": must be in octal format", ERROR, entry->line, entry->order + 2);
				Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 3);
				entry->value = Config.defaultValues[section][key];
			}

			if (key == "chown" && !Utils::valid_chown(entry->value)) {
				Utils::error_add(entry->filename, "[" + section + "] " + key + ": invalid user or group", ERROR, entry->line, entry->order + 2);
				entry->value = "";
			}

			if (key == "password" && !entry->value.empty() && !Utils::valid_password(entry->value)) {
				Utils::error_add(entry->filename, "[" + section + "] " + key + ": invalid SHA format", ERROR, entry->line, entry->order + 2);
				entry->value = "";
			}

			return (entry->value);
		}

	#pragma endregion

	#pragma region "Expand Vars"

		std::string UnixServer::expand_vars(std::map<std::string, std::string>& env, const std::string& key) {
			if (key.empty()) return {};

			ConfigParser::ConfigEntry *entry = Config.get_value_entry(section, key);
			if (!entry) return {};

			try {
				entry->value = Utils::environment_expand(env, entry->value);
				entry->value = Utils::remove_quotes(entry->value);
				if (entry->value.empty() && key != "username" && key != "password") {
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": empty value", ERROR, entry->line, entry->order);
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 1);
					entry->value = Config.defaultValues[section][key];
				}
			}
			catch(const std::exception& e) {
				Utils::error_add(entry->filename, "[" + section + "] " + key + ": unclosed quote or unfinished escape sequence", ERROR, entry->line, entry->order);
				if (key != "username" && key != "password") {
					Utils::error_add(entry->filename, "[" + section + "] " + key + ": reset to default value: " + Config.defaultValues[section][key], WARNING, entry->line, entry->order + 1);
					entry->value = Config.defaultValues[section][key];
				}
			}

			return (validate(key, entry));
		}

	#pragma endregion

	#pragma region "Initialize"

		void UnixServer::initialize() {
			std::string configFile;
			uint32_t	order = 0;
			disabled = false;
			sockfd = -1;
			chown_uid = -1;
			chown_gid = -1;

			section = "unix_http_server";
			if (!Config.has_section("unix_http_server")) { disabled = true; return; }

			ConfigParser::ConfigEntry *entry = Config.get_value_entry(section, "username");
			if (entry) { configFile = entry->filename; order = entry->order; }

			std::map<std::string, std::string> env;
			Utils::environment_clone(env, tskm.environment);

			char hostname[255];
			Utils::environment_add(env, "HOST_NAME", (!gethostname(hostname, sizeof(hostname))) ? std::string(hostname) : "unknown");
			if (!configFile.empty()) Utils::environment_add(env, "HERE", std::filesystem::path(configFile).parent_path());

			std::string chmod_str = expand_vars(env, "chmod");
			chmod = static_cast<uint16_t>(std::stoi(chmod_str, nullptr, 8));

			std::string chown_str = expand_vars(env, "chown");
			if (chown_str.empty())				disabled = true;
			else if (!resolve_user(chown_str))	disabled = true;

			username = expand_vars(env, "username");
			password = expand_vars(env, "password");

			entry = Config.get_value_entry(section, "file");
			if (entry) {
				try {
					entry->value = Utils::environment_expand(env, entry->value);
					entry->value = Utils::remove_quotes(entry->value);
				}
				catch (const std::exception& e) { Utils::error_add(entry->filename, "[" + section + "] file: unclosed quote or unfinished escape sequence", ERROR, entry->line, entry->order); }

				std::string dir = tskm.directory;
				if (!Utils::valid_path(entry->value, dir)) {
					if (entry->value != Config.defaultValues[section]["file"]) {
						Utils::error_add(entry->filename, "[" + section + "] file: invalid path - " + std::string(strerror(errno)), ERROR, entry->line, entry->order);
						Utils::error_add(entry->filename, "[" + section + "] file: reset to default value: " + Config.defaultValues[section]["file"], WARNING, 0, entry->order + 1);
						entry->value = Config.defaultValues[section]["file"];
						if (!Utils::valid_path(entry->value, dir)) {
							Utils::error_add(entry->filename, "[" + section + "] file: failed to use default value - " + std::string(strerror(errno)), ERROR, entry->line, entry->order);
							entry->value = "NONE"; disabled = true;
						}
					} else {
						Utils::error_add(entry->filename, "[" + section + "] file: invalid path - " + std::string(strerror(errno)), ERROR, entry->line, entry->order);
						entry->value = "NONE"; disabled = true;
					}
				}
				if (Utils::toUpper(entry->value) != "NONE") entry->value = Utils::expand_path(entry->value, dir);

				if (entry->value.empty()) {
					Utils::error_add(entry->filename, "[" + section + "] file: empty value", ERROR, entry->line, entry->order);
					disabled = true;
				}
				if (!disabled) file = entry->value;
			} else {
				if (!username.empty() && !password.empty())
					Utils::error_add(configFile, "[" + section + "] file: required", ERROR, 0, order);
				disabled = true;
			}
		}

	#pragma endregion

#pragma endregion

#pragma region "Resolve User"

	bool UnixServer::resolve_user(const std::string& value) {
		if (value.empty()) {
			chown_uid = -1;
			chown_gid = -1;
			return (false);
		}

		if (Utils::toLower(value) == "do not switch") {
			chown_uid = getuid();
			chown_gid = getgid();
			return (true);
		}

		std::string	user_part, group_part;
		size_t		colon_pos = value.find(':');

		if (colon_pos != std::string::npos) {
			user_part  = value.substr(0, colon_pos);
			group_part = value.substr(colon_pos + 1);
		} else
			user_part = value;

		struct passwd *pw = nullptr; char *endptr = nullptr; errno = 0;
		long uid = std::strtol(user_part.c_str(), &endptr, 10);
		if (!*endptr && errno == 0 && uid >= 0 && uid <= INT_MAX)	pw = getpwuid(static_cast<uid_t>(uid));
		else														pw = getpwnam(user_part.c_str());
		chown_uid = pw->pw_uid;

		if (group_part.empty())
			chown_gid = pw->pw_gid;
		else {
			struct group *gr = nullptr; errno = 0;
			long gid = std::strtol(group_part.c_str(), &endptr, 10);
			if (!*endptr && errno == 0 && gid >= 0 && gid <= INT_MAX)	gr = getgrgid(static_cast<gid_t>(gid));
			else														gr = getgrnam(group_part.c_str());

			if (!gr) { chown_gid = -1; return (false); }
			chown_gid = gr->gr_gid;
		}

		return (true);
	}

#pragma endregion

#pragma region "Apply Ownership"

	bool UnixServer::apply_ownership(uid_t uid, gid_t gid) {
		if (uid == getuid() && gid == getgid()) return (true);

		if (uid != static_cast<uid_t>(-1) || gid != static_cast<gid_t>(-1)) {
			if (chown(file.c_str(), uid, gid) == -1) {
				Log.warning("Unix Server: unable to change socket ownership - " + std::string(strerror(errno)));
				chown_uid = chown_gid = -2; return (false);
			}

			struct passwd *pw = getpwuid(uid);
			struct group *gr = getgrgid(gid);

			std::string user_name = pw ? pw->pw_name : std::to_string(uid);
			std::string group_msg;
			if (gr) group_msg = "and group '" + std::string(gr->gr_name) + "' (GID:" + std::to_string(gid) + ")";
			else    group_msg = "and GID:" + std::to_string(gid);

			Log.debug("Unix Server: changed socket ownership to '" + user_name + "' (UID:" + std::to_string(uid) + ") " + group_msg);
		}

		return (true);
	}

#pragma endregion

#pragma region "Close"

	void UnixServer::close() {
		if (sockfd == -1) return;
		::close(sockfd); sockfd = -1;
		Log.debug("Unix Server: socket closed");
		if (std::remove(file.c_str()) && errno != ENOENT) Log.debug("Unix Server: failed to remove socket file - " + std::string(strerror(errno)));	
	}

#pragma endregion

#pragma region "Start"

	int UnixServer::start() {
		if (file.empty() || file.size() >= sizeof(sockaddr_un::sun_path)) {
			Log.error("Unix Server: invalid socket path (empty or longer than " + std::to_string(sizeof(sockaddr_un::sun_path) - 1) + " characters): " + file);
			disabled = true;
			return (1);
		}

		sockfd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
		if (sockfd == -1) {
			Log.error("Unix Server: failed to create socket - " + std::string(strerror(errno)));
			disabled = true;
			return (1);
		}
		Log.debug("Unix Server: socket created: " + std::to_string(sockfd));

		sockaddr_un addr;
		std::memset(&addr, 0, sizeof(addr));
		addr.sun_family = AF_UNIX;
		std::memcpy(addr.sun_path, file.c_str(), file.size() + 1);

		// On error the socket file is not ours: close() must not remove it
		auto fail = [this](const std::string& message) { Log.error("Unix Server: " + message); ::close(sockfd); sockfd = -1; disabled = true; return (1); };

		// Only a socket that nobody is listening on is replaced (like supervisor)
		struct stat st;
		if (lstat(file.c_str(), &st) == 0) {
			if (!S_ISSOCK(st.st_mode)) return (fail(file + " already exists and is not a socket"));

			int probe = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
			bool in_use = (probe != -1 && connect(probe, (sockaddr *)&addr, sizeof(addr)) == 0);
			if (probe != -1) ::close(probe);
			if (in_use) return (fail("another program is already listening on " + file));

			unlink(addr.sun_path);
		}

		if (bind(sockfd, (sockaddr *)&addr, sizeof(addr)) == -1) return (fail("failed to bind socket - " + std::string(strerror(errno))));
		Log.debug("Unix Server: socket bound to path " + file);

		if (::chmod(file.c_str(), chmod) == -1) {
			Log.warning("Unix Server: failed to set socket permissions: " + std::string(strerror(errno)));
		}

		apply_ownership(chown_uid, chown_gid);

		if (listen(sockfd, 50) == -1) {
			Log.error("Unix Server: failed to listen on socket - " + std::string(strerror(errno)));
			close();
			disabled = true;
			return (1);
		}

		tskm.event.add(sockfd, EventType::UNIX_SOCKET, nullptr);

		if (tskm.epoll.add(sockfd, true, false)) {
			Log.error("Unix Server: failed to start");
			return (1);
		}

		Log.info("Unix Server: started on " + file);

		return (0);
	}

#pragma endregion

#pragma region "Accept"

	int UnixServer::accept() {
		if (sockfd == -1) return (-1);

		int client_fd = ::accept4(sockfd, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
		if (client_fd == -1) {
			if (errno != EAGAIN && errno != EWOULDBLOCK)
				Log.error("Unix Server: failed to accept client - " + std::string(strerror(errno)));
			return (-1);
		}

		Log.debug("Unix Server: client connected — (fd: " + std::to_string(client_fd) + ")");

		tskm.event.add(client_fd, EventType::CLIENT, nullptr);

		if (tskm.epoll.add(client_fd, true, false) == -1) {
			Log.error("Unix Server: client disconnected — (fd: " + std::to_string(client_fd) + ")");
			::close(client_fd);
			tskm.event.remove(client_fd);
			return (-1);
		}

		tskm.http.add_client(client_fd, true, "unix:" + std::to_string(client_fd));

		return (client_fd);
	}

#pragma endregion