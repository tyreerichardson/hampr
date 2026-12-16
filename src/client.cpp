#include "client.hpp"
#include "config.hpp"
#include "daemon_start.hpp"
#include "task_request.hpp"
#include "request_type.hpp"
#include "ipc.hpp"

#include <iostream>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <cstdio>
#include <cerrno>
#include <cstring>

using namespace std;

bool sendCommand(const std::string& command, RequestType type, const std::string& socketPath,
				 bool allowStartup) {
	const bool explicitStart = type == RequestType::DaemonControl && command == "start";
	std::filesystem::path projectPath;
	if (!explicitStart) {
		std::error_code directoryError;
		projectPath = std::filesystem::current_path(directoryError);
		if (directoryError) {
			std::cerr << "Error: could not get current directory: " << directoryError.message() << '\n';
			return true;
		}
	}

	if (socketPath == daemonSocketPath()) {
		struct stat info{};
		if (lstat(daemonSocketDirectory().c_str(), &info) == 0 && !isPrivateSocketDirectory(info)) {
			std::cerr << "Error: unsafe daemon socket directory\n";
			return true;
		}
	}

	sockaddr_un addr{};
	if (socketPath.size() >= sizeof(addr.sun_path)) {
		std::cerr << "Error: socket path is too long\n";
		return true;
	}
	addr.sun_family = AF_UNIX;
	std::memcpy(addr.sun_path, socketPath.c_str(), socketPath.size() + 1);

	int sockFd = connectToDaemon(addr);
	if (sockFd == -1) {
		const int error = errno;
		if (allowStartup && daemonUnavailable(error) && (explicitStart || type == RequestType::Task)) {
			if (!explicitStart && !findTask(projectPath, command)) {
				std::cerr << "Error: task '" << command << "' is missing or config.hampr is invalid\n";
				return true;
			}
			sockFd = startDaemon(socketPath, addr);
			if (sockFd == -1) return true;
		} else {
			if (daemonUnavailable(error)) {
				if (daemonHasOwner(socketPath)) {
					std::cout << "Daemon is starting or shutting down and is not accepting requests\n";
				} else {
					std::cout << "Daemon is not running\n";
				}
			} else {
				std::cerr << "Error: could not connect to daemon: " << std::strerror(error) << '\n';
			}
			return true;
		}
	}

	if (explicitStart) {
		close(sockFd);
		std::cout << "Daemon is running\n";
		return false;
	}

	TaskRequest request{type, command, projectPath};
	const timeval timeout{5, 0};
	if (setsockopt(sockFd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == -1 ||
		setsockopt(sockFd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == -1) {
		perror("Failed to configure daemon connection");
		close(sockFd);
		return true;
	}

	string message = request.serialize();
	
	if(!sendMessage(sockFd, message)) {
		perror("Failed to send task request");
		close(sockFd);
		return 1;
	}

	string response;

	if(!receiveMessage(sockFd, response)) {
		std::cerr << (type == RequestType::Task
			? "Error: no daemon response; task acceptance could not be confirmed\n"
			: "Error: no daemon response\n");
		close(sockFd);
		return 1;
	}

	close(sockFd);
	if (response.compare(0, 6, "Error:") == 0) {
		std::cerr << response << '\n';
		return true;
	}
	cout << response << endl;
	return false;
}

