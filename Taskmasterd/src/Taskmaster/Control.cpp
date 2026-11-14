#pragma region "Includes"

	#include "Taskmaster/Taskmaster.hpp"

	#include <algorithm>														// std::stable_sort(), std::find(), std::max()
	#include <csignal>															// SIGKILL

#pragma endregion

#pragma region "Processes"

	#pragma region "All"

		// Every process, ordered by priority (and by configuration order when they have the same priority)
		std::vector<Process*> Taskmaster::all_processes() {
			std::vector<Process*> result;

			for (auto& program : programs) {
				if (program.disabled) continue;
				for (auto& proc : program.processes) result.push_back(&proc);
			}

			std::stable_sort(result.begin(), result.end(), [](const Process *a, const Process *b) { return (a->priority < b->priority); });

			return (result);
		}

	#pragma endregion

	#pragma region "Find"

		// Resolves a target to processes:
		//   all | *				every process
		//   name				a program, a group or a process (in that order)
		//   name:*				every process of a program or a group
		//   group:program		every process of a program in a group
		//   name:process		one process of a program or a group
		std::vector<Process*> Taskmaster::find_processes(const std::string& target, std::string& error) {
			std::vector<Process*> result;
			error.clear();

			auto add_program = [&result](Program& program) { for (auto& proc : program.processes) if (!proc.removing) result.push_back(&proc); };
			auto find_program = [this](const std::string& name) -> Program* {
				for (auto& program : programs) if (program.name == name && !program.disabled && !program.removing) return (&program);
				return (nullptr);
			};
			auto find_group = [this](const std::string& name) -> Group* {
				for (auto& group : groups) if (group.name == name) return (&group);
				return (nullptr);
			};
			auto add_group = [&](Group& group) {
				for (const auto& program_name : group.programs) {
					Program *program = find_program(Utils::trim(program_name));
					if (program) add_program(*program);
				}
			};

			if (target.empty()) { error = "no target"; return (result); }

			if (target == "all" || target == "*") {
				for (auto& program : programs) if (!program.disabled && !program.removing) add_program(program);
			} else {
				size_t colon = target.find(':');
				std::string first = target.substr(0, colon);
				std::string second = (colon == std::string::npos) ? "" : target.substr(colon + 1);

				Program	*program = find_program(first);
				Group	*group = (program) ? nullptr : find_group(first);

				if (colon == std::string::npos) {
					if		(program)	add_program(*program);
					else if	(group)		add_group(*group);
					else {
						for (auto& prog : programs)
							for (auto& proc : prog.processes) if (proc.name == target && !proc.removing && !prog.disabled && !prog.removing) result.push_back(&proc);
					}
				} else if (second == "*") {
					if		(program)	add_program(*program);
					else if	(group)		add_group(*group);
				} else if (program) {
					for (auto& proc : program->processes) if (proc.name == second && !proc.removing) result.push_back(&proc);
				} else if (group) {
					for (const auto& program_name : group->programs) {
						Program *member = find_program(Utils::trim(program_name));
						if (!member) continue;
						if (member->name == second) add_program(*member);
						else for (auto& proc : member->processes) if (proc.name == second && !proc.removing) result.push_back(&proc);
					}
				}
			}

			if (result.empty()) { error = "no such process"; return (result); }

			std::stable_sort(result.begin(), result.end(), [](const Process *a, const Process *b) { return (a->priority < b->priority); });
			result.erase(std::unique(result.begin(), result.end()), result.end());

			return (result);
		}

	#pragma endregion

#pragma endregion

#pragma region "Commands"

	// Applies start, stop or restart to a target. Stops go in reverse priority order
	std::vector<CommandResult> Taskmaster::command(const std::string& action, const std::string& target) {
		std::vector<CommandResult>	results;
		std::string					error;

		std::vector<Process*> procs = find_processes(target, error);
		if (!error.empty()) { results.push_back({ target, false, error }); return (results); }

		if (action == "stop") std::reverse(procs.begin(), procs.end());

		for (Process *proc : procs) {
			std::string	message;
			int			result = 1;

			if		(action == "start")		result = proc->start(message);
			else if	(action == "stop")		result = proc->stop(message);
			else if	(action == "restart")	result = proc->restart(message);
			else							message = "unknown action";

			results.push_back({ proc->name, result == 0, message });
		}

		return (results);
	}

#pragma endregion

#pragma region "Autostart"

	void Taskmaster::autostart() {
		for (Process *proc : all_processes()) {
			if (!proc->autostart || proc->is_running()) continue;

			std::string message;
			proc->start(message);
		}
	}

#pragma endregion

#pragma region "State Machine"

	// Advances every process. Returns the milliseconds until the next timed transition, or -1
	int Taskmaster::state_machine() {
		cleanup_removed();

		if (shutting_down) {
			int highest = -1;

			for (Process *proc : all_processes()) {
				std::string message;
				if (proc->status == ProcessState::BACKOFF) proc->stop(message);
				if (proc->is_alive() && proc->status != ProcessState::UNKNOWN) highest = std::max(highest, static_cast<int>(proc->priority));
			}

			// Stop the processes with the highest priority first, and the next ones when they are gone
			if (highest >= 0) {
				for (Process *proc : all_processes()) {
					if (proc->priority != highest) continue;
					if (proc->status != ProcessState::STARTING && proc->status != ProcessState::RUNNING) continue;

					std::string message;
					proc->stop(message);
				}
			}
		}

		uint64_t now = Utils::monotonic_ms();
		int next_check = -1;
		for (auto& program : programs) {
			int wait = program.state_machine(now);
			if (wait >= 0 && (next_check < 0 || wait < next_check)) next_check = wait;
		}

		return (next_check);
	}

#pragma endregion

#pragma region "Shutdown"

	#pragma region "Shutdown"

		void Taskmaster::shutdown() {
			if (shutting_down) {
				Log.warning("Taskmasterd: shutdown requested again, killing all processes");
				for (Process *proc : all_processes()) {
					if (!proc->is_alive()) continue;
					if (!proc->killasgroup && !proc->stopasgroup)	kill(proc->pid, SIGKILL);
					else if (killpg(proc->pid, SIGKILL) == -1)		kill(proc->pid, SIGKILL);
				}
				return;
			}

			shutting_down = true;
			Log.info("Taskmasterd: shutting down, stopping all processes");
		}

	#pragma endregion

	#pragma region "Done"

		// No child is left (a process that survived SIGKILL is not waited for)
		bool Taskmaster::shutdown_done() const {
			for (const auto& program : programs)
				for (const auto& proc : program.processes)
					if (proc.is_alive() && proc.status != ProcessState::UNKNOWN) return (false);

			return (true);
		}

	#pragma endregion

#pragma endregion
