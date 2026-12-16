#include "ipc.hpp"
#include "task_request.hpp"
#include "support.hpp"

#include <cerrno>
#include <csignal>
#include <fstream>
#include <memory>
#include <spawn.h>
#include <system_error>
#include <vector>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>

extern char** environ;

namespace {
class ChildProcess {
public:
	ChildProcess(const char* executable, const std::filesystem::path& socket,
				 std::vector<std::string> command = {}, bool closeStreams = false) {
		std::string program = executable;
		std::string path = socket.string();
		const bool cli = !command.empty();
		std::vector<char*> args{program.data()};
		if (cli) {
			for (auto& word : command) args.push_back(word.data());
		} else {
			args.push_back(path.data());
		}
		args.push_back(nullptr);

		constexpr char prefix[] = "HAMPR_TEST_SOCKET=";
		std::string socketVariable = prefix + path;
		std::vector<char*> environment;
		if (cli) {
			for (auto entry = environ; *entry; ++entry) {
				if (std::strncmp(*entry, prefix, sizeof(prefix) - 1) != 0) {
					environment.push_back(*entry);
				}
			}
			environment.push_back(socketVariable.data());
			environment.push_back(nullptr);
		}

		posix_spawnattr_t attributes;
		int error = posix_spawnattr_init(&attributes);
		if (error) throw std::system_error(error, std::generic_category(), "posix_spawnattr_init");
		error = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
		if (!error) error = posix_spawnattr_setpgroup(&attributes, 0);
		posix_spawn_file_actions_t actions;
		bool actionsReady = false;
		if (!error && closeStreams) {
			error = posix_spawn_file_actions_init(&actions);
			actionsReady = error == 0;
			if (!error) error = posix_spawn_file_actions_addclose(&actions, STDIN_FILENO);
			if (!error) error = posix_spawn_file_actions_addclose(&actions, STDOUT_FILENO);
		}
		if (!error) {
			error = posix_spawn(&pid_, executable, actionsReady ? &actions : nullptr, &attributes,
								args.data(), cli ? environment.data() : environ);
		}
		if (actionsReady) posix_spawn_file_actions_destroy(&actions);
		posix_spawnattr_destroy(&attributes);
		if (error) throw std::system_error(error, std::generic_category(), "starting " + program);
	}

	~ChildProcess() {
		if (pid_ > 0) {
			kill(-pid_, SIGKILL);
			while (waitpid(pid_, nullptr, 0) == -1 && errno == EINTR) {}
		}
	}

	void checkRunning(const char* context) {
		int status = 0;
		if (pollExit(status)) {
			throw std::runtime_error(std::string(context) + ": " + describeStatus(status));
		}
	}

	void expectExit(int expected, std::chrono::seconds timeout = std::chrono::seconds(3)) {
		int status = 0;
		eventually([&] { return pollExit(status); }, "child did not exit", timeout);
		if (!WIFEXITED(status) || WEXITSTATUS(status) != expected) {
			throw std::runtime_error("expected child exit " + std::to_string(expected) +
									 ", got " + describeStatus(status));
		}
	}

private:
	static std::string describeStatus(int status) {
		if (WIFSIGNALED(status)) return "signal " + std::to_string(WTERMSIG(status));
		return "exit status " + std::to_string(WEXITSTATUS(status));
	}

	bool pollExit(int& status) {
		const auto result = waitpid(pid_, &status, WNOHANG);
		if (result == -1 && errno == EINTR) return false;
		check(result >= 0, "waitpid failed");
		if (result == 0) return false;
		pid_ = -1;
		return true;
	}

	pid_t pid_ = -1;
};

int connectTo(const std::filesystem::path& socket) {
	auto address = socketAddress(socket);
	const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
	check(fd >= 0, "socket failed");
	if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0) return fd;

	const int error = errno;
	close(fd);
	check(error == ENOENT || error == ECONNREFUSED, "unexpected connection failure");
	return -1;
}

std::string requestReply(const std::filesystem::path& socket, const std::string& data) {
	const Fd fd(connectTo(socket));
	check(fd.get() >= 0, "daemon unavailable");
	setDeadline(fd.get());
	check(sendMessage(fd.get(), data), "could not send request");
	std::string reply;
	check(receiveMessage(fd.get(), reply), "could not receive daemon response");
	return reply;
}
class DetachedDaemonCleanup {
public:
	explicit DetachedDaemonCleanup(const std::filesystem::path& socket) : socket(socket) {}

	~DetachedDaemonCleanup() {
		try {
			if (std::filesystem::is_socket(socket)) {
				requestReply(socket, TaskRequest{RequestType::DaemonControl, "stop", socket.parent_path()}.serialize());
				eventually([&] { return !std::filesystem::exists(socket); }, "daemon did not stop");
			}
		} catch (const std::exception& error) {
			std::cerr << "Daemon cleanup: " << error.what() << '\n';
		}
	}

private:
	const std::filesystem::path& socket;
};

void testStartup(const std::string& test, const char* cli, const std::filesystem::path& socket) {
	const auto project = socket.parent_path();
	std::filesystem::current_path(project);
	DetachedDaemonCleanup cleanup(socket);
	auto run = [&](std::vector<std::string> command, int expected) {
		ChildProcess process(cli, socket, std::move(command));
		process.expectExit(expected, std::chrono::seconds(7));
	};

	if (test == "startup_failure") {
		const auto isolatedCli = project / "hampr_test";
		std::filesystem::copy_file(cli, isolatedCli);
		ChildProcess missing(isolatedCli.c_str(), socket, {"daemon", "start"});
		missing.expectExit(1);
		check(!std::filesystem::exists(socket), "failed launch created an endpoint");
		return;
	}

	run({"daemon", "status"}, 1);
	run({"queue", "status"}, 1);
	run({"daemon", "stop"}, 1);
	run({"missing"}, 1);
	check(!std::filesystem::exists(socket), "non-starting command launched the daemon");
	check(!std::filesystem::exists(socket.string() + ".log"), "non-starting command attempted a launch");

	if (test == "explicit_start") {
		{
			auto address = socketAddress(socket);
			const Fd stale(::socket(AF_UNIX, SOCK_STREAM, 0));
			check(stale.get() != -1, "could not create stale socket");
			check(bind(stale.get(), reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0,
				  "could not bind stale socket");
		}
		ChildProcess closed(cli, socket, {"daemon", "start"}, true);
		closed.expectExit(0);
	} else {
		std::ofstream(project / "config.hampr") << "build=printf 'build\\n' >> calls\n";
		std::vector<std::unique_ptr<ChildProcess>> submissions;
		for (int i = 0; i < 8; ++i) {
			submissions.push_back(std::make_unique<ChildProcess>(cli, socket,
								  std::vector<std::string>{"build"}));
		}
		for (const auto& child : submissions) child->expectExit(0);
	}

	run({"daemon", "start"}, 0);
	run({"daemon", "status"}, 0);
	run({"queue", "status"}, 0);
	run({"daemon", "stop"}, 0);
	eventually([&] { return !std::filesystem::exists(socket); }, "detached daemon did not shut down");
	run({"daemon", "status"}, 1);

	if (test == "autostart") {
		std::ifstream calls(project / "calls");
		std::string line;
		for (int i = 0; i < 8; ++i) {
			check(static_cast<bool>(std::getline(calls, line)) && line == "build", "a task was lost");
		}
		check(!std::getline(calls, line), "a task was executed more than once");
	}
	std::ifstream log(socket.string() + ".log");
	std::string line;
	int listeners = 0;
	while (std::getline(log, line)) {
		if (line.find("Server listening") == 0) ++listeners;
		check(line.find("already owns") == std::string::npos, "CLI launched a competing daemon");
	}
	check(listeners == 1, "expected one detached daemon launch");
}

}

int main(int argc, char* argv[]) {
	return runTest([&] {
		check(argc >= 3, "expected daemon executable and case");
		const std::string test = argv[2];
		TempDirectory temp;
		const auto socket = temp.path / "daemon.sock";
		if (test == "autostart" || test == "explicit_start" || test == "startup_failure") {
			check(argc == 4, "expected CLI executable");
			testStartup(test, argv[3], socket);
			return;
		}
		if (test == "stale") {
			// Bind and close a socket without unlinking it, as after an abrupt daemon exit.
			auto address = socketAddress(socket);
			{
				const Fd old(::socket(AF_UNIX, SOCK_STREAM, 0));
				check(old.get() >= 0, "could not create stale socket");
				check(bind(old.get(), reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0,
					  "could not bind stale socket");
			}
		}
		ChildProcess daemon(argv[1], socket);
		eventually([&] {
			daemon.checkRunning("daemon exited before readiness");
			const Fd probe(connectTo(socket));
			return probe.get() >= 0;
		}, "daemon did not become ready");

		auto request = [&](RequestType type, const std::string& name) {
			return requestReply(socket, TaskRequest{type, name, temp.path}.serialize());
		};
		const auto daemonControl = RequestType::DaemonControl;
		const auto queueControl = RequestType::QueueControl;
		if (test == "recovery") {
			// Closing the readiness probe without a frame must leave the daemon available.
			ChildProcess duplicate(argv[1], socket);
			duplicate.expectExit(1);
			check(requestReply(socket, "UNKNOWN\nstop\n/tmp") == "Error: invalid task request",
				  "invalid request did not receive an error");
			check(request(daemonControl, "invalid") == "Error: unsupported daemon command",
				  "invalid daemon command did not return an error");
			check(request(queueControl, "shutdown") == "Error: unsupported queue command",
				  "invalid queue command did not return an error");
			check(request(RequestType::Task, "missing").find("Error: task 'missing'") == 0,
				  "missing task reported success");
			check(request(daemonControl, "status") == "Worker is idle", "daemon did not recover");
			check(request(daemonControl, "stop") == "Daemon shutting down", "stop was not acknowledged");
		} else if (test == "invalid_cli") {
			check(argc == 4, "expected CLI executable");
			ChildProcess cli(argv[3], socket, {"daemon", "invalid"});
			cli.expectExit(1);
			check(request(daemonControl, "status") == "Worker is idle", "invalid command stopped the daemon");
			check(request(daemonControl, "stop") == "Daemon shutting down", "stop was not acknowledged");
		} else if (test == "fifo" || test == "draining") {
			const auto gate = temp.path / "gate";
			check(mkfifo(gate.c_str(), 0600) == 0, "mkfifo failed");
			std::ofstream(temp.path / "config.hampr")
				<< "first=read token < gate && printf 'first\\n' >> order\n"
				<< "second=printf 'second\\n' >> order\n"
				<< "third=printf 'third\\n' >> order\n";
			check(request(RequestType::Task, "first") == "Task Received", "first task rejected");
			int writer = -1;
			eventually([&] {
				writer = open(gate.c_str(), O_WRONLY | O_NONBLOCK);
				if (writer >= 0) return true;
				check(errno == ENXIO, "could not open task gate");
				return false;
			}, "first task did not reach the gate");
			const Fd release(writer);
			check(request(RequestType::Task, "second") == "Task Received", "second task rejected");
			check(request(RequestType::Task, "third") == "Task Received", "third task rejected");
			check(request(queueControl, "status") == "Queue Status\n-----------\nBusy\n2",
				  "queue did not report one active and two waiting tasks");
			check(request(daemonControl, "stop") == "Daemon shutting down", "stop was not acknowledged");
			eventually([&] {
				const Fd probe(connectTo(socket));
				return probe.get() == -1;
			}, "daemon kept accepting connections after stop");
			daemon.checkRunning("daemon exited before draining its queue");
			ChildProcess duplicate(argv[1], socket);
			duplicate.expectExit(1);
			if (test == "draining") {
				check(argc == 4, "expected CLI executable");
				std::filesystem::current_path(temp.path);
				ChildProcess cli(argv[3], socket, {"daemon", "start"});
				ChildProcess task(argv[3], socket, {"third"});
				cli.expectExit(1, std::chrono::seconds(7));
				task.expectExit(1, std::chrono::seconds(7));
				check(!std::filesystem::exists(socket.string() + ".log"), "CLI attempted a replacement daemon");
			}
			check(write(release.get(), "go\n", 3) == 3, "could not release first task");
		} else if (test == "stale") {
			check(request(daemonControl, "status") == "Worker is idle", "stale socket was not recovered");
			check(request(daemonControl, "stop") == "Daemon shutting down", "stop was not acknowledged");
		} else {
			throw std::runtime_error("unknown daemon test");
		}

		daemon.expectExit(0);
		check(!std::filesystem::exists(socket), "daemon socket was not cleaned up");
		if (test == "fifo" || test == "draining") {
			std::ifstream order(temp.path / "order");
			std::string first, second, third, extra;
			check(std::getline(order, first) && std::getline(order, second) &&
				  std::getline(order, third) && !std::getline(order, extra) &&
				  first == "first" && second == "second" && third == "third",
				  "shutdown did not drain tasks exactly once in FIFO order");
		}
	});
}
