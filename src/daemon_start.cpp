#include "daemon_start.hpp"
#include "daemon_socket.hpp"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <poll.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <thread>
#include <vector>

#ifdef __APPLE__
#include <Availability.h>
#include <mach-o/dyld.h>
#endif

extern char** environ;

namespace {
class Descriptor {
public:
	explicit Descriptor(int fd) : fd(fd) {}
	~Descriptor() { if (fd != -1) close(fd); }

	Descriptor(const Descriptor&) = delete;
	Descriptor& operator=(const Descriptor&) = delete;

	const int fd;
};

using Clock = std::chrono::steady_clock;
constexpr auto startupTimeout = std::chrono::seconds(5);
constexpr auto retryDelay = std::chrono::milliseconds(25);

std::filesystem::path daemonExecutable() {
	std::error_code error;
#ifdef __APPLE__
	uint32_t size = 0;
	_NSGetExecutablePath(nullptr, &size);
	std::vector<char> path(size);
	if (_NSGetExecutablePath(path.data(), &size) != 0) return {};
	auto executable = std::filesystem::canonical(path.data(), error);
#else
	auto executable = std::filesystem::canonical("/proc/self/exe", error);
#endif
	if (error) return {};
#ifdef HAMPR_TEST_SOCKET
	return executable.parent_path() / "hamprd_test";
#else
	return executable.parent_path() / "hamprd";
#endif
}

int launchDaemon(pid_t& child, const std::string& socketPath) {
#if defined(POSIX_SPAWN_SETSID)
	const auto executable = daemonExecutable();
	if (executable.empty()) {
		std::cerr << "Error: could not locate hamprd next to the running hampr executable\n";
		return ENOENT;
	}

	const auto logPath = socketPath + ".log";
	const Descriptor log(openDaemonFile(logPath, O_WRONLY | O_APPEND));
	if (log.fd == -1) {
		const int error = errno;
		perror("Error: could not open daemon log");
		return error;
	}
	const Descriptor input(open("/dev/null", O_RDONLY | O_CLOEXEC));
	if (input.fd == -1) return errno;

	// Reserve sources above stdin/stdout/stderr so one dup2 cannot overwrite another.
	const Descriptor logSource(fcntl(log.fd, F_DUPFD_CLOEXEC, STDERR_FILENO + 1));
	if (logSource.fd == -1) return errno;
	const Descriptor inputSource(fcntl(input.fd, F_DUPFD_CLOEXEC, STDERR_FILENO + 1));
	if (inputSource.fd == -1) return errno;

	posix_spawnattr_t attributes;
	int error = posix_spawnattr_init(&attributes);
	if (error != 0) return error;

	posix_spawn_file_actions_t actions;
	error = posix_spawn_file_actions_init(&actions);
	if (error != 0) {
		posix_spawnattr_destroy(&attributes);
		return error;
	}

	short flags = POSIX_SPAWN_SETSID;
#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
	flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
#endif
	error = posix_spawnattr_setflags(&attributes, flags);
	if (error == 0) error = posix_spawn_file_actions_adddup2(&actions, inputSource.fd, STDIN_FILENO);
	if (error == 0) error = posix_spawn_file_actions_adddup2(&actions, logSource.fd, STDOUT_FILENO);
	if (error == 0) error = posix_spawn_file_actions_adddup2(&actions, logSource.fd, STDERR_FILENO);
#ifdef __APPLE__
#if __MAC_OS_X_VERSION_MIN_REQUIRED >= 260000
	if (error == 0) error = posix_spawn_file_actions_addchdir(&actions, "/");
#else
	if (error == 0) error = posix_spawn_file_actions_addchdir_np(&actions, "/");
#endif
#endif

	std::string program = executable.string();
#ifdef HAMPR_TEST_SOCKET
	std::string endpoint = socketPath;
	char* args[] = {program.data(), endpoint.data(), nullptr};
#else
	char* args[] = {program.data(), nullptr};
#endif
	if (error == 0) {
		error = posix_spawn(&child, program.c_str(), &actions, &attributes, args, environ);
		if (error != 0) {
			std::cerr << "Error: could not launch " << program << ": " << std::strerror(error) << '\n';
		}
	}
	posix_spawn_file_actions_destroy(&actions);
	posix_spawnattr_destroy(&attributes);
	return error;
#else
	std::cerr << "Error: detached daemon startup is unavailable on this platform\n";
	return ENOTSUP;
#endif
}

int waitForDaemon(const sockaddr_un& address, const std::string& socketPath,
				  Clock::time_point deadline, pid_t child) {
	do {
		const int fd = connectToDaemon(address);
		if (fd != -1) return fd;
		if (!daemonUnavailable(errno)) {
			perror("Error: could not connect to daemon");
			return -1;
		}

		if (child > 0) {
			int status;
			if (waitpid(child, &status, WNOHANG) == child) {
				if (!daemonHasOwner(socketPath)) {
					std::cerr << "Error: hamprd exited before becoming ready. See "
							  << socketPath << ".log\n";
					return -1;
				}
				// A manually launched daemon can win ownership while we spawn.
				child = -1;
			}
		}
		std::this_thread::sleep_for(retryDelay);
	} while (Clock::now() < deadline);

	if (child > 0) {
		std::cerr << "Error: hamprd did not become ready within 5 seconds. See "
				  << socketPath << ".log\n";
	} else {
		std::cerr << "Error: daemon is starting or shutting down and did not accept connections within 5 seconds\n";
	}
	return -1;
}
}

bool daemonUnavailable(int error) {
	return error == ENOENT || error == ECONNREFUSED;
}

bool daemonHasOwner(const std::string& socketPath) {
	const Descriptor ownership(openDaemonFile(socketPath + ".lock", O_RDONLY, false));
	return ownership.fd != -1 && flock(ownership.fd, LOCK_EX | LOCK_NB) == -1 && errno == EWOULDBLOCK;
}

int connectToDaemon(const sockaddr_un& address) {
	const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd == -1) return -1;

	int error = 0;
	if (fcntl(fd, F_SETFD, FD_CLOEXEC) == -1 || fcntl(fd, F_SETFL, O_NONBLOCK) == -1) {
		error = errno;
	} else if (connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == -1) {
		error = errno;
		if (error == EINPROGRESS) {
			pollfd pending{fd, POLLOUT, 0};
			const int ready = poll(&pending, 1, 100);
			if (ready > 0) {
				socklen_t size = sizeof(error);
				if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) == -1) error = errno;
			} else {
				error = ready == 0 ? ETIMEDOUT : errno;
			}
		}
	}

	if (error == 0 && fcntl(fd, F_SETFL, 0) == 0) return fd;
	if (error == 0) error = errno;
	close(fd);
	errno = error;
	return -1;
}

int startDaemon(const std::string& socketPath, const sockaddr_un& address) {
	const auto deadline = Clock::now() + startupTimeout;
	if (socketPath == daemonSocketPath() && !prepareDaemonSocketDirectory()) {
		perror("Error: could not prepare private daemon socket directory");
		return -1;
	}

	const Descriptor startup(openDaemonFile(socketPath + ".start.lock", O_RDONLY));
	if (startup.fd == -1) {
		perror("Error: could not open daemon startup lock");
		return -1;
	}

	// Only the launcher holding this lock may decide to start a new daemon.
	if (flock(startup.fd, LOCK_EX | LOCK_NB) == -1) {
		if (errno == EWOULDBLOCK) return waitForDaemon(address, socketPath, deadline, -1);
		perror("Error: could not lock daemon startup");
		return -1;
	}

	const int existing = connectToDaemon(address);
	if (existing != -1) return existing;
	if (!daemonUnavailable(errno)) {
		perror("Error: could not connect to daemon");
		return -1;
	}

	{
		const Descriptor ownership(openDaemonFile(socketPath + ".lock", O_RDONLY));
		if (ownership.fd == -1) {
			perror("Error: could not open daemon ownership lock");
			return -1;
		}
		if (flock(ownership.fd, LOCK_EX | LOCK_NB) == -1) {
			if (errno == EWOULDBLOCK) return waitForDaemon(address, socketPath, deadline, -1);
			perror("Error: could not check daemon ownership");
			return -1;
		}
	}

	pid_t child = -1;
	const int error = launchDaemon(child, socketPath);
	if (error != 0) {
		std::cerr << "Error: daemon startup failed: " << std::strerror(error) << '\n';
		return -1;
	}
	return waitForDaemon(address, socketPath, deadline, child);
}
