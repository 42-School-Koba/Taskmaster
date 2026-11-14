#pragma once

#pragma region "Includes"

	#include <string>															// std::string

#pragma endregion

#pragma region "Pidlock"

	class Pidlock {

		private:

			// Variables
			int			_pidfd;
			bool		_locked;
			std::string	_pidfile;

		public:

			// Constructors
			Pidlock();
			Pidlock(const Pidlock&) = delete;
			Pidlock(Pidlock&&) = delete;
			~Pidlock();

			// Overloads
			Pidlock& operator=(const Pidlock&) = delete;
			Pidlock& operator=(Pidlock&&) = delete;

			// Methods
			void	close();
			bool	is_locked(const std::string& pidfile) const;
			void	unlock();
			int		lock(const std::string& pidfile);

	};

#pragma endregion
