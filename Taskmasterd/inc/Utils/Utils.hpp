#pragma once

#pragma region "Includes"

	#include <string>															// std::string
	#include <cstdint>															// uint8_t, uint16_t
	#include <climits>															// LONG_MIN, LONG_MAX
	#include <map>																// std::map
	#include <vector>															// std::vector
	#include <sys/types.h>														// uid_t

#pragma endregion

#pragma region "Enumarators"

	enum e_level { DEBUG, INFO, WARNING, ERROR, CRITICAL, GENERIC };

#pragma endregion

#pragma region "Utils"

	class Utils {

		private:

			// Environment
			static std::string					environment_apply_format(const std::string& value, const std::string& format);
			static std::string					environment_apply_substring(const std::string& value, const std::string& substr_spec);
			static std::string					environment_expand_expr(std::map<std::string, std::string>& env, const std::string& var_expr);

		public:

			// Constructors
			Utils() = delete;
			Utils(const Utils&) = delete;
			Utils(Utils&&) = delete;
			~Utils() = delete;

			// Overloads
			Utils& operator=(const Utils&) = delete;
			Utils& operator=(Utils&&) = delete;

			// Structures
			struct ErrorInfo {
				std::string	filename;
				std::string	msg;
				uint8_t		level;
				uint16_t	line;
				uint16_t	order;
			};

			// Variables
			static std::vector<ErrorInfo>				errors;
			static uint16_t								errors_maxLevel;

			// String
			static std::string					trim(const std::string& str);
			static std::string					ltrim(const std::string& str);
			static std::string					rtrim(const std::string& str);
			static std::string					toLower(const std::string& str);
			static std::string					toUpper(const std::string& str);
			static bool							isDigit(const std::string& str);
			static std::vector<std::string>		toVector(const std::string& src, const std::string& split = " \f\v\t\r\n");
			static std::string					get_timestamp();
			static uint64_t						monotonic_ms();

			// Path
			static std::string					expand_path(const std::string& path, const std::string current_path = "", bool expand_symbolic = true, bool weakly = true);
			static std::string					temp_path();

			// Globbing
			static bool							globbing_has_glob(const std::string& path);
			static bool							globbing_match_glob(const std::string& pattern, const std::string& text);
			static std::string					globbing_glob_to_regex(const std::string& glob);
			static std::string					globbing_expand_tilde(const std::string& path);
			static std::vector<std::string>		globbing_expand_glob(const std::string& pattern);
			static std::vector<std::string>		globbing_expand(const std::vector<std::string>& patterns);

			// Environment
			static std::string					environment_expand(std::map<std::string, std::string>& env, const std::string& str);
			static bool							environment_validate(const std::string& env_string);
			static void							environment_del(std::map<std::string, std::string>& env, const std::string& key);
			static void							environment_add(std::map<std::string, std::string>& env, const std::string& key, const std::string& value, bool append = false);
			static void							environment_add(std::map<std::string, std::string>& env, const std::map<std::string, std::string>& src, bool overwrite = false);
			static void							environment_add_batch(std::map<std::string, std::string>& env, const std::string& batch);
			static std::string					environment_get(const std::map<std::string, std::string>& env, const std::string& key);
			static void							environment_clone(std::map<std::string, std::string>& env, const std::map<std::string, std::string>& src);
			static void							environment_initialize(std::map<std::string, std::string>& env);
			static void							environment_print(const std::map<std::string, std::string>& env);

			// Parser
			static std::string					remove_quotes(const std::string& str);
			static std::string					remove_comments(const std::string& line);
			static int							parse_boolean(const std::string &value, bool unexpected = false);
			static long							parse_number(const std::string& value, long min = LONG_MIN, long max = LONG_MAX, long default_value = 0);
			static long							parse_size(const std::string &value);
			static uint8_t						parse_loglevel(const std::string &value);
			static uint8_t						parse_signal(const std::string& value);
			static int							parse_fd_limit(uint16_t minfds);
			static int							parse_process_limit(uint16_t minprocs);
			static std::vector<std::string>		parse_arguments(const std::string& value);
			static std::string 					parse_executable(const std::string& value);

			// Validation
			static bool							valid_boolean(const std::string& value);
			static bool							valid_number(const std::string& value, long min = 0, long max = LONG_MAX);
			static bool							valid_path(const std::string& value, const std::string current_path = "", bool is_directory = false, bool allow_auto = false, bool allow_none = false, bool allow_special = false);
			static bool							valid_exitcodes(const std::string& value);
			static bool							valid_signal(const std::string& value);
			static bool							valid_loglevel(const std::string& value);
			static bool							valid_autorestart(const std::string& value);
			static bool							valid_umask(const std::string& value);
			static bool							valid_user(const std::string& value);
			static bool							find_user(const std::string& value, uid_t& uid);
			static bool							valid_chown(const std::string& value);
			static bool							valid_chmod(const std::string& value);
			static bool							valid_password(const std::string& value);
			static bool							valid_port(const std::string& value);
			static bool							valid_serverurl(const std::string &value);

			// Error
			static void							error_add(std::string& filename, std::string msg, uint8_t level, uint16_t line, uint16_t order);
			static void							error_print();

			// Array
			static char**						toArray(const std::string& src);
			static char**						toArray(const std::initializer_list<std::string>& src);
			static char**						toArray(const std::map<std::string, std::string>& src);
			static char**						toArray(const std::vector<std::string>& src);
			static void							array_free(char **array);

	};

#pragma endregion
