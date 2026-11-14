#pragma once

#pragma region "Includes"

	#include <string>															// std::string
	#include <cstdint>															// uint8_t

#pragma endregion

#pragma region "WebSocket"

	namespace WebSocket {

		// Opcodes
		enum e_opcode { CONTINUATION = 0x0, TEXT = 0x1, BINARY = 0x2, CLOSE = 0x8, PING = 0x9, PONG = 0xA };

		// Parse results (same values as Http)
		enum e_result { INCOMPLETE = 0, COMPLETE = 1, FAILED = -1 };

		constexpr size_t MAX_PAYLOAD = 1024 * 1024;

		struct Frame {
			bool		fin = true;
			uint8_t		opcode = 0;
			std::string	payload;
		};

		std::string	accept_key(const std::string& client_key);
		std::string	encode(uint8_t opcode, const std::string& payload, bool mask);		// The client masks its frames, the server does not
		int			decode(std::string& buffer, Frame& frame, bool require_mask);

	}

#pragma endregion
