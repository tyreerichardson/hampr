#include "executor.hpp"
#include "ipc.hpp"
#include "control.hpp"
#include "daemon_socket.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {
class DaemonSocket {
public:
	explicit DaemonSocket(const std::string& path) : path(path) {}

	~DaemonSocket() {
		stopAccepting();
		if (bound) unlink(path.c_str());
		if (lockFd != -1) close(lockFd);
	}

	bool openListener(const sockaddr_un& address) {
		const std::string lockPath = path + ".lock";
		lockFd = openDaemonFile(lockPath, O_RDONLY);
		if (lockFd == -1) {
			perror("Failed to open daemon lock");
			return false;
		}

		// Keep the same lock file across restarts so every daemon locks the same inode.
		if (flock(lockFd, LOCK_EX | LOCK_NB) == -1) {
			if (errno == EWOULDBLOCK) {
				std::cerr << "A Hampr daemon already owns this socket\n";
			} else {
				perror("Failed to lock daemon socket");
			}
			return false;
		}

		struct stat info{};
		if (lstat(path.c_str(), &info) == 0) {
			if (!S_ISSOCK(info.st_mode) || info.st_uid != getuid()) {
				std::cerr << "Refusing to replace socket path: " << path << '\n';
				return false;
			}
			const int probe = socket(AF_UNIX, SOCK_STREAM, 0);
			if (probe == -1) {
				perror("Failed to probe existing daemon socket");
				return false;
			}
			const bool configured = fcntl(probe, F_SETFL, O_NONBLOCK) != -1;
			const int connected = configured
				? connect(probe, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) : -1;
			const int error = errno;
			close(probe);
			if (!configured || connected == 0 || (error != ECONNREFUSED && error != ENOENT)) {
				std::cerr << "Refusing to replace a possibly active daemon socket: " << path << '\n';
				return false;
			}
			if (unlink(path.c_str()) == -1) {
				perror("Failed to remove stale daemon socket");
				return false;
			}
		} else if (errno != ENOENT) {
			perror("Failed to inspect daemon socket");
			return false;
		}

		fd = socket(AF_UNIX, SOCK_STREAM, 0);
		if (fd == -1 || fcntl(fd, F_SETFD, FD_CLOEXEC) == -1 ||
			bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == -1) {
			perror("Failed to set up daemon socket");
			return false;
		}
		bound = true;
		if (listen(fd, SOMAXCONN) == -1) {
			perror("listen");
			return false;
		}
		return true;
	}

	void stopAccepting() {
		if (fd != -1) {
			close(fd);
			fd = -1;
		}
	}

	int fd = -1;

private:
	const std::string& path;
	int lockFd = -1;
	bool bound = false;
};
}

int main(
#ifdef HAMPR_TEST_SOCKET
	int argc, char* argv[]
#endif
) {
#ifdef HAMPR_TEST_SOCKET
	if (argc != 2) return 1;
	const std::string socketPath = argv[1];
#else
	if (!prepareDaemonSocketDirectory()) {
		perror("Failed to prepare private daemon socket directory");
		return 1;
	}
	const std::string socketPath = daemonSocketPath();
#endif

	sockaddr_un addr{};
	addr.sun_family = AF_UNIX;
	if (socketPath.size() >= sizeof(addr.sun_path)) {
		std::cerr << "Socket path is too long\n";
		return 1;
	}
	std::strcpy(addr.sun_path, socketPath.c_str());

	DaemonSocket server(socketPath);
	if (!server.openListener(addr)) return 1;

	DaemonState state;
	std::thread worker([&] {
		std::unique_lock<std::mutex> lock(state.queueMutex);
		while (true) {
			state.queueCV.wait(lock, [&] {
				return state.stopping || !state.taskQueue.empty();
			});
			if (state.taskQueue.empty()) {
				return;
			}
			Task task = std::move(state.taskQueue.front());
			state.taskQueue.pop();
			state.workerBusy = true;
			lock.unlock();
			executeTask(task);
			lock.lock();
			state.workerBusy = false;
		}
	});

	std::cout << std::unitbuf << "Server listening at " << socketPath << '\n';
	int exitCode = 0;
	while (true) {
		const int clientFd = accept(server.fd, nullptr, nullptr);
		if (clientFd == -1) {
			if (errno == EINTR || errno == ECONNABORTED) continue;
			perror("accept");
			exitCode = 1;
			break;
		}

		const timeval timeout{5, 0};
		if (fcntl(clientFd, F_SETFD, FD_CLOEXEC) == -1 ||
			setsockopt(clientFd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == -1 ||
			setsockopt(clientFd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == -1) {
			close(clientFd);
			continue;
		}

		ControlResult result = ControlResult::Continue;
		std::string message;
		if (receiveMessage(clientFd, message)) {
			try {
				result = handleControl(TaskRequest::deserialize(message), clientFd, state);
			} catch (const std::invalid_argument&) {
				sendMessage(clientFd, "Error: invalid task request");
			}
		}
		close(clientFd);
		if (result == ControlResult::Shutdown) break;
	}

	{
		std::lock_guard<std::mutex> lock(state.queueMutex);
		state.stopping = true;
	}
	server.stopAccepting();
	state.queueCV.notify_one();
	worker.join();
	return exitCode;
}
