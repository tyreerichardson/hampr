#include "config.hpp"
#include "support.hpp"

#include <fstream>

int main(int argc, char* argv[]) {
	return runTest([&] {
		check(argc == 3, "expected test name and fixture directory");
		const std::string test = argv[1];
		const auto fixture = std::filesystem::path(argv[2]) / "valid";
		TempDirectory temp;

		if (test == "valid") {
			const auto task = findTask(fixture, "build");
			check(task.has_value(), "build task missing");
			check(task->name == "build", "incorrect task name");
			check(task->cmd == "echo Building Hampr", "incorrect task command");
			check(task->projectPath == fixture, "incorrect project directory");

			std::ofstream(temp.path / "config.hampr") << "\nassign=echo a=b\n";
			const auto assignment = findTask(temp.path, "assign");
			check(assignment && assignment->cmd == "echo a=b", "parser split the command at '='");
		} else if (test == "invalid") {
			check(!findTask(fixture, "invalid"), "undefined task resolved");
			std::ofstream(temp.path / "config.hampr") << "build=echo ok\nmissing delimiter\n";
			check(!findTask(temp.path, "build"), "malformed config accepted");
			std::ofstream(temp.path / "config.hampr") << "build=first\nbuild=second\n";
			check(!findTask(temp.path, "build"), "duplicate task accepted");
			std::ofstream(temp.path / "config.hampr") << "build=valid\nempty= \n";
			check(!findTask(temp.path, "build"), "blank command accepted");
		} else if (test == "missing") {
			check(!findTask(temp.path, "build"), "missing config resolved a task");
		} else {
			throw std::runtime_error("unknown config test");
		}
	});
}
