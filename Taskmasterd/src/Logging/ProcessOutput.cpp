#pragma region "Includes"

	#include "Logging/ProcessOutput.hpp"
	#include "Logging/TaskmasterLog.hpp"
	#include "Utils/Utils.hpp"

	#include <cstring>															// strerror()
	#include <cstdio>															// std::rename(), std::remove()
	#include <unistd.h>															// read(), write(), close()
	#include <fcntl.h>															// open()
	#include <sys/stat.h>														// fstat()
	#include <syslog.h>															// syslog()

#pragma endregion

#pragma region "Configure"

	void ProcessOutput::configure(const std::string& _process_name, const std::string& _stream_name, const std::string& _logfile, size_t _maxbytes, uint16_t _backups, bool _syslog, bool _strip_ansi) {
		if (logfile != _logfile) close_log();

		process_name	= _process_name;
		stream_name		= _stream_name;
		logfile			= _logfile;
		maxbytes		= _maxbytes;
		backups			= _backups;
		syslog			= _syslog;
		strip_ansi		= _strip_ansi;
		_log_failed		= false;
	}

#pragma endregion

#pragma region "Log File"

	#pragma region "Open"

		int ProcessOutput::open_log() {
			if (_log_fd != -1)										return (0);
			if (_log_failed)										return (1);
			if (logfile.empty() || Utils::toUpper(logfile) == "NONE")	return (1);

			// O_NONBLOCK: a FIFO without a reader fails at once instead of blocking taskmasterd
			_log_fd = open(logfile.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NONBLOCK, 0644);
			if (_log_fd == -1) {
				_log_failed = true;
				Log.error("Process: " + process_name + " cannot open " + stream_name + " log file " + logfile + " - " + std::string(strerror(errno)));
				return (1);
			}

			struct stat st;
			_log_size = (!fstat(_log_fd, &st)) ? static_cast<size_t>(st.st_size) : 0;

			return (0);
		}

	#pragma endregion

	#pragma region "Close"

		void ProcessOutput::close_log() {
			if (_log_fd != -1) ::close(_log_fd);
			_log_fd = -1;
			_log_size = 0;
		}

	#pragma endregion

	#pragma region "Rotate"

		void ProcessOutput::rotate_log() {
			close_log();

			if (!backups) {
				int fd_trunc = open(logfile.c_str(), O_WRONLY | O_TRUNC | O_CLOEXEC);
				if (fd_trunc != -1) ::close(fd_trunc);
			} else {
				std::remove((logfile + "." + std::to_string(backups)).c_str());
				for (int i = backups - 1; i >= 1; --i)
					std::rename((logfile + "." + std::to_string(i)).c_str(), (logfile + "." + std::to_string(i + 1)).c_str());
				std::rename(logfile.c_str(), (logfile + ".1").c_str());
			}

			open_log();
		}

	#pragma endregion

#pragma endregion

#pragma region "ANSI"

	// Removes escape sequences: CSI (ESC [ ... final), OSC (ESC ] ... BEL or ESC \) and two-byte sequences (ESC x)
	// The state is kept between calls, so a sequence split between two reads is also removed
	std::string ProcessOutput::filter_ansi(const char *data, size_t size) {
		enum { NORMAL, ESCAPE, CSI, OSC, OSC_ESCAPE };
		std::string result;
		result.reserve(size);

		for (size_t i = 0; i < size; ++i) {
			unsigned char c = static_cast<unsigned char>(data[i]);

			switch (_ansi_state) {
				case NORMAL:
					if (c == 0x1B)	_ansi_state = ESCAPE;
					else			result += static_cast<char>(c);
					break;
				case ESCAPE:
					if		(c == '[')	_ansi_state = CSI;
					else if	(c == ']')	_ansi_state = OSC;
					else				_ansi_state = NORMAL;
					break;
				case CSI:
					if (c >= 0x40 && c <= 0x7E) _ansi_state = NORMAL;
					break;
				case OSC:
					if		(c == 0x07)	_ansi_state = NORMAL;
					else if	(c == 0x1B)	_ansi_state = OSC_ESCAPE;
					break;
				case OSC_ESCAPE:
					_ansi_state = (c == '\\') ? NORMAL : OSC;
					break;
			}
		}

		return (result);
	}

#pragma endregion

#pragma region "Syslog"

	void ProcessOutput::send_syslog(const std::string& data) {
		_syslog_line += data;

		size_t pos;
		while ((pos = _syslog_line.find('\n')) != std::string::npos) {
			std::string line = _syslog_line.substr(0, pos);
			_syslog_line.erase(0, pos + 1);
			if (!line.empty() && line.back() == '\r') line.pop_back();
			::syslog(LOG_INFO, "%s %s: %s", process_name.c_str(), stream_name.c_str(), line.c_str());
		}

		if (_syslog_line.size() > 4096) {
			::syslog(LOG_INFO, "%s %s: %s", process_name.c_str(), stream_name.c_str(), _syslog_line.c_str());
			_syslog_line.clear();
		}
	}

#pragma endregion

#pragma region "Read"

	// Returns 0 if data was read or the fd has nothing more for now, 1 on EOF or error (the caller closes the fd)
	int ProcessOutput::read_from(int from_fd) {
		static char buffer[65536];													// A whole pipe at once (static: not on the stack)

		for (int i = 0; i < 16; ++i) {
			ssize_t n = ::read(from_fd, buffer, sizeof(buffer));
			if (n > 0)	{ write(buffer, static_cast<size_t>(n)); continue; }
			if (n == 0)	return (1);
			if (errno == EINTR)							continue;
			if (errno == EAGAIN || errno == EWOULDBLOCK)	return (0);
			return (1);																// EIO in a pty when the child is gone
		}

		return (0);
	}

#pragma endregion

#pragma region "Write"

	void ProcessOutput::write(const char *data, size_t size) {
		if (!size) return;

		// Raw buffer (for attach). The buffers are trimmed when they double: moving them on every read costs a lot
		_raw.append(data, size);
		_raw_total += size;
		if (_raw.size() > 2 * BUFFER_MAX) _raw.erase(0, _raw.size() - BUFFER_MAX);

		// Without strip_ansi the data is used as it is (no copy)
		std::string filtered;
		if (strip_ansi) {
			filtered = filter_ansi(data, size);
			data = filtered.data();
			size = filtered.size();
		}
		if (!size) return;

		// Memory buffer (for tail)
		_buffer.append(data, size);
		_total += size;
		if (_buffer.size() > 2 * BUFFER_MAX) _buffer.erase(0, _buffer.size() - BUFFER_MAX);

		// Log file
		if (!open_log()) {
			const char	*ptr = data;
			size_t		left = size;

			while (left) {
				size_t chunk = left;
				if (maxbytes && _log_size + chunk > maxbytes) {
					chunk = (maxbytes > _log_size) ? maxbytes - _log_size : 0;
					if (!chunk) { rotate_log(); if (_log_fd == -1) break; continue; }
				}

				ssize_t written = ::write(_log_fd, ptr, chunk);
				if (written < 0) {
					if (errno == EINTR) continue;
					Log.error("Process: " + process_name + " cannot write " + stream_name + " log file " + logfile + " - " + std::string(strerror(errno)));
					close_log(); _log_failed = true;
					break;
				}

				_log_size += static_cast<size_t>(written);
				ptr += written; left -= static_cast<size_t>(written);
			}
		}

		// Syslog
		if (syslog) send_syslog(std::string(data, size));
	}

#pragma endregion

#pragma region "Tail"

	// Last 'bytes' bytes of the buffer. 'offset' receives the total position after them (for tail -f)
	std::string ProcessOutput::tail(size_t bytes, uint64_t *offset) const {
		if (offset) *offset = _total;
		if (bytes >= _buffer.size()) return (_buffer);

		return (_buffer.substr(_buffer.size() - bytes));
	}

	// Everything written after 'offset' that is still in the buffer
	std::string ProcessOutput::since(uint64_t offset, uint64_t *next_offset) const {
		if (next_offset) *next_offset = _total;
		if (offset >= _total) return {};

		uint64_t pending = _total - offset;
		if (pending >= _buffer.size()) return (_buffer);

		return (_buffer.substr(_buffer.size() - static_cast<size_t>(pending)));
	}

	uint64_t ProcessOutput::total() const {
		return (_total);
	}

	std::string ProcessOutput::raw_tail(size_t bytes, uint64_t *offset) const {
		if (offset) *offset = _raw_total;
		if (bytes >= _raw.size()) return (_raw);

		return (_raw.substr(_raw.size() - bytes));
	}

	std::string ProcessOutput::raw_since(uint64_t offset, uint64_t *next_offset) const {
		if (next_offset) *next_offset = _raw_total;
		if (offset >= _raw_total) return {};

		uint64_t pending = _raw_total - offset;
		if (pending >= _raw.size()) return (_raw);

		return (_raw.substr(_raw.size() - static_cast<size_t>(pending)));
	}

#pragma endregion

#pragma region "Clear"

	void ProcessOutput::clear() {
		_buffer.clear();
		_syslog_line.clear();

		close_log();
		_log_failed = false;
		if (!logfile.empty() && Utils::toUpper(logfile) != "NONE") {
			int fd_trunc = open(logfile.c_str(), O_WRONLY | O_TRUNC | O_CLOEXEC);
			if (fd_trunc != -1) ::close(fd_trunc);
		}
	}

#pragma endregion
