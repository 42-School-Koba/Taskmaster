#pragma once

#pragma region "Includes"

	#include <string>															// std::string
	#include <vector>															// std::vector
	#include <utility>															// std::pair
	#include <cstddef>															// size_t

#pragma endregion

#pragma region "Http"

	namespace Http {

		// Limits
		constexpr size_t MAX_HEAD = 16 * 1024;
		constexpr size_t MAX_BODY = 1024 * 1024;

		// Parse results
		enum e_result { INCOMPLETE = 0, COMPLETE = 1, FAILED = -1 };

		using Headers = std::vector<std::pair<std::string, std::string>>;

		#pragma region "Request"

			struct Request {
				std::string	method;
				std::string	target;													// As received: /api/tail?name=x
				std::string	path;													// Decoded, without the query
				std::string	version;
				Headers		query;
				Headers		headers;												// Names in lowercase
				std::string	body;

				std::string	header(const std::string& name) const;
				std::string	param(const std::string& name) const;
				std::vector<std::string> params(const std::string& name) const;
				bool		keep_alive() const;
			};

		#pragma endregion

		#pragma region "Response"

			struct Response {
				int			status = 0;
				std::string	reason;
				std::string	version;
				Headers		headers;												// Names in lowercase
				std::string	body;

				std::string	header(const std::string& name) const;
				bool		chunked() const;
			};

		#pragma endregion

		#pragma region "Functions"

			// Server side: takes a complete request from 'buffer'. On FAILED, 'error_status' is the status to answer with
			int			parse_request(std::string& buffer, Request& request, int& error_status);

			// Client side: takes the status line and the headers from 'buffer' (the body is read with read_body or read_chunks)
			int			parse_response_head(std::string& buffer, Response& response);
			int			read_body(std::string& buffer, Response& response);				// Content-Length or until close
			int			read_chunks(std::string& buffer, std::string& out, bool& finished);	// Decodes the complete chunks in 'buffer'

			std::string	build_response(int status, const Headers& headers, const std::string& body);
			std::string	build_request(const std::string& method, const std::string& target, const Headers& headers, const std::string& body);
			std::string	chunk(const std::string& data);
			std::string	status_text(int status);

			std::string	url_encode(const std::string& value);
			std::string	url_decode(const std::string& value, bool plus_is_space = true);
			std::string	lower(const std::string& value);
			std::string	trim(const std::string& value);

		#pragma endregion

	}

#pragma endregion
