#pragma once

#pragma region "Includes"

	#include <string>															// std::string
	#include <vector>															// std::vector
	#include <utility>															// std::pair
	#include <cstdint>															// int64_t

#pragma endregion

#pragma region "Json"

	class Json {

		public:

			// Enumerators
			enum class Type { NUL, BOOL, NUMBER, STRING, ARRAY, OBJECT };

			// Constructors
			Json();
			Json(std::nullptr_t);
			Json(bool value);
			Json(int value);
			Json(unsigned int value);
			Json(long value);
			Json(unsigned long value);
			Json(long long value);
			Json(unsigned long long value);
			Json(double value);
			Json(const char *value);
			Json(const std::string& value);
			Json(const Json&) = default;
			Json(Json&&) = default;
			~Json() = default;

			// Overloads
			Json& operator=(const Json&) = default;
			Json& operator=(Json&&) = default;
			Json& operator[](const std::string& key);
			const Json& operator[](const std::string& key) const;
			const Json& at(size_t index) const;

			// Factories
			static Json	array();
			static Json	object();
			static Json	parse(const std::string& text, bool *ok = nullptr);

			// Type
			Type		type() const;
			bool		is_null() const;
			bool		is_bool() const;
			bool		is_number() const;
			bool		is_string() const;
			bool		is_array() const;
			bool		is_object() const;

			// Values
			bool						as_bool(bool fallback = false) const;
			int64_t						as_int(int64_t fallback = 0) const;
			double						as_double(double fallback = 0) const;
			std::string					as_string(const std::string& fallback = "") const;
			const std::vector<Json>&	items() const;
			const std::vector<std::pair<std::string, Json>>& members() const;
			bool						has(const std::string& key) const;
			size_t						size() const;

			// Modify
			Json&		push(const Json& value);
			Json&		set(const std::string& key, const Json& value);

			// Serialize
			std::string	dump() const;

		private:

			// Variables
			Type										_type;
			bool										_bool;
			bool										_integer;
			int64_t										_int;
			double										_double;
			std::string									_string;
			std::vector<Json>							_array;
			std::vector<std::pair<std::string, Json>>	_object;

			// Methods
			void		dump_to(std::string& out) const;
			static void	escape_to(std::string& out, const std::string& value);

	};

#pragma endregion
