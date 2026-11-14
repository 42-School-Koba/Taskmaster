#pragma once

#pragma region "Includes"

	#include <string>															// std::string
	#include <cstdint>															// uint8_t, uint16_t, uint64_t
	#include <cstddef>															// size_t

#pragma endregion

#pragma region "Process Output"

	class ProcessOutput {

		public:

			// Constructors
			ProcessOutput() = default;
			ProcessOutput(const ProcessOutput&) = default;
			ProcessOutput(ProcessOutput&&) = default;
			~ProcessOutput() = default;

			// Overloads
			ProcessOutput& operator=(const ProcessOutput&) = default;
			ProcessOutput& operator=(ProcessOutput&&) = default;

			// Variables
			std::string		process_name;
			std::string		stream_name;
			std::string		logfile;
			size_t			maxbytes = 0;
			uint16_t		backups = 0;
			bool			syslog = false;
			bool			strip_ansi = false;
			int				fd = -1;

			// Methods
			void			configure(const std::string& _process_name, const std::string& _stream_name, const std::string& _logfile, size_t _maxbytes, uint16_t _backups, bool _syslog, bool _strip_ansi);
			int				read_from(int from_fd);
			void			write(const char *data, size_t size);
			std::string		tail(size_t bytes, uint64_t *offset = nullptr) const;
			std::string		since(uint64_t offset, uint64_t *next_offset) const;
			uint64_t		total() const;
			std::string		raw_tail(size_t bytes, uint64_t *offset = nullptr) const;	// Without strip_ansi (for attach)
			std::string		raw_since(uint64_t offset, uint64_t *next_offset) const;
			void			clear();
			void			close_log();

		private:

			// Constants
			static constexpr size_t	BUFFER_MAX = 64 * 1024;

			// Variables
			int				_log_fd = -1;
			bool			_log_failed = false;
			size_t			_log_size = 0;
			std::string		_buffer;
			uint64_t		_total = 0;
			std::string		_raw;
			uint64_t		_raw_total = 0;
			uint8_t			_ansi_state = 0;
			std::string		_syslog_line;

			// Methods
			int				open_log();
			void			rotate_log();
			std::string		filter_ansi(const char *data, size_t size);
			void			send_syslog(const std::string& data);

	};

#pragma endregion
