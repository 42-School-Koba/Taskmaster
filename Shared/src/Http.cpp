#pragma region "Includes"

	#include "Http.hpp"

	#include <cctype>															// tolower(), isxdigit(), isspace()
	#include <cstdlib>															// strtoul(), atoi()
	#include <cstdio>															// snprintf()

#pragma endregion

#pragma region "Helpers"

	std::string Http::lower(const std::string& value) {
		std::string result = value;
		for (auto& c : result) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
		return (result);
	}

	std::string Http::trim(const std::string& value) {
		size_t start = value.find_first_not_of(" \t\r\n");
		if (start == std::string::npos) return {};
		size_t end = value.find_last_not_of(" \t\r\n");
		return (value.substr(start, end - start + 1));
	}

	std::string Http::url_encode(const std::string& value) {
		static const char hex[] = "0123456789ABCDEF";
		std::string result;

		for (unsigned char c : value) {
			if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') result += static_cast<char>(c);
			else { result += '%'; result += hex[c >> 4]; result += hex[c & 0xF]; }
		}

		return (result);
	}

	std::string Http::url_decode(const std::string& value, bool plus_is_space) {
		std::string result;

		for (size_t i = 0; i < value.size(); ++i) {
			char c = value[i];
			if (c == '+' && plus_is_space) { result += ' '; continue; }
			if (c == '%' && i + 2 < value.size() && isxdigit(static_cast<unsigned char>(value[i + 1])) && isxdigit(static_cast<unsigned char>(value[i + 2]))) {
				result += static_cast<char>(std::strtoul(value.substr(i + 1, 2).c_str(), nullptr, 16));
				i += 2;
				continue;
			}
			result += c;
		}

		return (result);
	}

	namespace {

		std::string find_header(const Http::Headers& headers, const std::string& name) {
			std::string key = Http::lower(name);
			for (const auto& [header, value] : headers) if (header == key) return (value);
			return {};
		}

		// Splits the head ("line\r\nName: value\r\n...") into the first line and the headers
		bool parse_head(const std::string& head, std::string& first_line, Http::Headers& headers) {
			size_t pos = head.find("\r\n");
			first_line = head.substr(0, pos);

			while (pos != std::string::npos) {
				size_t start = pos + 2;
				pos = head.find("\r\n", start);
				std::string line = head.substr(start, (pos == std::string::npos) ? std::string::npos : pos - start);
				if (line.empty()) continue;

				size_t colon = line.find(':');
				if (colon == std::string::npos || colon == 0) return (false);
				headers.emplace_back(Http::lower(Http::trim(line.substr(0, colon))), Http::trim(line.substr(colon + 1)));
			}

			return (true);
		}

	}

#pragma endregion

#pragma region "Request"

	std::string Http::Request::header(const std::string& name) const {
		return (find_header(headers, name));
	}

	std::string Http::Request::param(const std::string& name) const {
		for (const auto& [key, value] : query) if (key == name) return (value);
		return {};
	}

	std::vector<std::string> Http::Request::params(const std::string& name) const {
		std::vector<std::string> result;
		for (const auto& [key, value] : query) if (key == name) result.push_back(value);
		return (result);
	}

	bool Http::Request::keep_alive() const {
		std::string connection = lower(header("connection"));
		if (version == "HTTP/1.0") return (connection.find("keep-alive") != std::string::npos);
		return (connection.find("close") == std::string::npos);
	}

	int Http::parse_request(std::string& buffer, Request& request, int& error_status) {
		error_status = 400;

		size_t end = buffer.find("\r\n\r\n");
		if (end == std::string::npos) {
			if (buffer.size() > MAX_HEAD) { error_status = 431; return (FAILED); }
			return (INCOMPLETE);
		}
		if (end > MAX_HEAD) { error_status = 431; return (FAILED); }

		request = Request();
		std::string first_line;
		if (!parse_head(buffer.substr(0, end), first_line, request.headers)) return (FAILED);

		// Request line: METHOD target VERSION
		size_t sp1 = first_line.find(' ');
		size_t sp2 = (sp1 == std::string::npos) ? std::string::npos : first_line.find(' ', sp1 + 1);
		if (sp1 == std::string::npos || sp2 == std::string::npos) return (FAILED);

		request.method	= first_line.substr(0, sp1);
		request.target	= first_line.substr(sp1 + 1, sp2 - sp1 - 1);
		request.version	= first_line.substr(sp2 + 1);
		if (request.version != "HTTP/1.1" && request.version != "HTTP/1.0") { error_status = 505; return (FAILED); }
		if (request.target.empty() || request.target[0] != '/') return (FAILED);

		size_t question = request.target.find('?');
		request.path = url_decode(request.target.substr(0, question), false);
		if (question != std::string::npos) {
			std::string query = request.target.substr(question + 1);
			size_t start = 0;
			while (start <= query.size()) {
				size_t amp = query.find('&', start);
				std::string pair = query.substr(start, (amp == std::string::npos) ? std::string::npos : amp - start);
				if (!pair.empty()) {
					size_t equal = pair.find('=');
					if (equal == std::string::npos)	request.query.emplace_back(url_decode(pair), "");
					else							request.query.emplace_back(url_decode(pair.substr(0, equal)), url_decode(pair.substr(equal + 1)));
				}
				if (amp == std::string::npos) break;
				start = amp + 1;
			}
		}

		// Body (only Content-Length: requests with chunked bodies are not accepted)
		if (!request.header("transfer-encoding").empty()) { error_status = 411; return (FAILED); }

		size_t length = 0;
		std::string content_length = request.header("content-length");
		if (!content_length.empty()) {
			for (char c : content_length) if (!isdigit(static_cast<unsigned char>(c))) return (FAILED);
			if (content_length.size() > 9) { error_status = 413; return (FAILED); }
			length = std::strtoul(content_length.c_str(), nullptr, 10);
			if (length > MAX_BODY) { error_status = 413; return (FAILED); }
		}

		if (buffer.size() < end + 4 + length) return (INCOMPLETE);

		request.body = buffer.substr(end + 4, length);
		buffer.erase(0, end + 4 + length);

		return (COMPLETE);
	}

#pragma endregion

#pragma region "Response"

	std::string Http::Response::header(const std::string& name) const {
		return (find_header(headers, name));
	}

	bool Http::Response::chunked() const {
		return (lower(header("transfer-encoding")).find("chunked") != std::string::npos);
	}

	int Http::parse_response_head(std::string& buffer, Response& response) {
		size_t end = buffer.find("\r\n\r\n");
		if (end == std::string::npos) return ((buffer.size() > MAX_HEAD) ? FAILED : INCOMPLETE);

		response = Response();
		std::string first_line;
		if (!parse_head(buffer.substr(0, end), first_line, response.headers)) return (FAILED);

		// Status line: VERSION code reason
		size_t sp1 = first_line.find(' ');
		if (sp1 == std::string::npos) return (FAILED);
		size_t sp2 = first_line.find(' ', sp1 + 1);

		response.version	= first_line.substr(0, sp1);
		response.status		= std::atoi(first_line.substr(sp1 + 1, (sp2 == std::string::npos) ? std::string::npos : sp2 - sp1 - 1).c_str());
		response.reason		= (sp2 == std::string::npos) ? "" : first_line.substr(sp2 + 1);
		if (response.status < 100 || response.status > 599) return (FAILED);

		buffer.erase(0, end + 4);
		return (COMPLETE);
	}

	// Reads a body with Content-Length. Without it, the caller keeps reading until the connection closes
	int Http::read_body(std::string& buffer, Response& response) {
		std::string content_length = response.header("content-length");
		if (content_length.empty()) return (INCOMPLETE);

		size_t length = std::strtoul(content_length.c_str(), nullptr, 10);
		if (buffer.size() < length) return (INCOMPLETE);

		response.body = buffer.substr(0, length);
		buffer.erase(0, length);
		return (COMPLETE);
	}

	int Http::read_chunks(std::string& buffer, std::string& out, bool& finished) {
		finished = false;

		while (true) {
			size_t line_end = buffer.find("\r\n");
			if (line_end == std::string::npos) return ((buffer.size() > 64) ? FAILED : INCOMPLETE);

			std::string size_line = buffer.substr(0, line_end);
			size_t semicolon = size_line.find(';');
			if (semicolon != std::string::npos) size_line = size_line.substr(0, semicolon);
			size_line = trim(size_line);
			if (size_line.empty()) return (FAILED);
			for (char c : size_line) if (!isxdigit(static_cast<unsigned char>(c))) return (FAILED);

			size_t size = std::strtoul(size_line.c_str(), nullptr, 16);
			if (size == 0) {																// Last chunk: "0\r\n" and an empty line (trailers are ignored)
				size_t trailer_end = buffer.find("\r\n\r\n", line_end);
				if (trailer_end == std::string::npos) return (INCOMPLETE);
				finished = true;
				buffer.erase(0, trailer_end + 4);
				return (COMPLETE);
			}

			if (buffer.size() < line_end + 2 + size + 2) return (INCOMPLETE);

			out += buffer.substr(line_end + 2, size);
			buffer.erase(0, line_end + 2 + size + 2);
		}
	}

#pragma endregion

#pragma region "Build"

	std::string Http::status_text(int status) {
		switch (status) {
			case 101: return ("Switching Protocols");
			case 200: return ("OK");
			case 204: return ("No Content");
			case 400: return ("Bad Request");
			case 401: return ("Unauthorized");
			case 403: return ("Forbidden");
			case 404: return ("Not Found");
			case 405: return ("Method Not Allowed");
			case 409: return ("Conflict");
			case 411: return ("Length Required");
			case 413: return ("Payload Too Large");
			case 429: return ("Too Many Requests");
			case 431: return ("Request Header Fields Too Large");
			case 500: return ("Internal Server Error");
			case 503: return ("Service Unavailable");
			case 505: return ("HTTP Version Not Supported");
			default:  return ("Unknown");
		}
	}

	std::string Http::build_response(int status, const Headers& headers, const std::string& body) {
		std::string response = "HTTP/1.1 " + std::to_string(status) + " " + status_text(status) + "\r\n";

		bool has_length = false, has_encoding = false;
		for (const auto& [name, value] : headers) {
			std::string key = lower(name);
			if (key == "content-length")	has_length = true;
			if (key == "transfer-encoding")	has_encoding = true;
			response += name + ": " + value + "\r\n";
		}
		if (!has_length && !has_encoding && status != 101 && status != 204) response += "Content-Length: " + std::to_string(body.size()) + "\r\n";

		response += "\r\n" + body;
		return (response);
	}

	std::string Http::build_request(const std::string& method, const std::string& target, const Headers& headers, const std::string& body) {
		std::string request = method + " " + target + " HTTP/1.1\r\n";

		for (const auto& [name, value] : headers) request += name + ": " + value + "\r\n";
		if (!body.empty() || method == "POST") request += "Content-Length: " + std::to_string(body.size()) + "\r\n";

		request += "\r\n" + body;
		return (request);
	}

	std::string Http::chunk(const std::string& data) {
		if (data.empty()) return {};

		char size[20];
		snprintf(size, sizeof(size), "%zx", data.size());
		return (std::string(size) + "\r\n" + data + "\r\n");
	}

#pragma endregion
