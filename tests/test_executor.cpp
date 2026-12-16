#include "executor.hpp"
#include "support.hpp"

#include <csignal>
#include <fstream>
#include <fcntl.h>

int main() {
	return runTest([] {
		TempDirectory temp;
		const auto project = temp.path / "project with ' quote";
		check(std::filesystem::create_directory(project), "could not create project directory");
		const auto original = std::filesystem::current_path();
		check(executeTask({"write", "printf executed > result", project}) == 0, "task did not succeed");
		std::ifstream result(project / "result");
		std::string output;
		result >> output;
		check(output == "executed", "task did not run in its project directory");
		check(std::filesystem::current_path() == original, "executor changed caller directory");
		check(executeTask({"failure", "exit 7", project}) == 7, "task exit code was lost");
		check(executeTask({"signal", "kill -TERM $$", project}) == 128 + SIGTERM,
			  "signal termination was reported incorrectly");
#ifdef __APPLE__
		const Fd file(open((project / "result").c_str(), O_RDONLY));
		check(file.get() != -1, "could not open test descriptor");
		const Fd privateFd(fcntl(file.get(), F_DUPFD, 40));
		check(privateFd.get() >= 40, "could not allocate high test descriptor");
		check(executeTask({"isolation", "test ! -e /dev/fd/" + std::to_string(privateFd.get()), project}) == 0,
			  "task inherited an unrelated daemon descriptor");
#endif
	});
}
