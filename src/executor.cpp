#include "executor.hpp"

#include <cerrno>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <sys/wait.h>

#ifdef __APPLE__
#include <fcntl.h>
#include <spawn.h>
#include <unistd.h>

extern char** environ;
#endif

namespace {
int runShell(std::string command) {
#ifdef __APPLE__
	posix_spawnattr_t attributes;
	int error = posix_spawnattr_init(&attributes);
	if (error != 0) {
		errno = error;
		return -1;
	}

	posix_spawn_file_actions_t actions;
	error = posix_spawn_file_actions_init(&actions);
	if (error != 0) {
		posix_spawnattr_destroy(&attributes);
		errno = error;
		return -1;
	}

	// An accept on the daemon thread can overlap spawning the task shell.
	error = posix_spawnattr_setflags(&attributes, POSIX_SPAWN_CLOEXEC_DEFAULT);
	for (int fd = STDIN_FILENO; error == 0 && fd <= STDERR_FILENO; ++fd) {
		if (fcntl(fd, F_GETFD) != -1) {
			error = posix_spawn_file_actions_addinherit_np(&actions, fd);
		}
	}

	pid_t pid;
	char shell[] = "sh";
	char option[] = "-c";
	char* args[] = {shell, option, command.data(), nullptr};
	if (error == 0) {
		error = posix_spawn(&pid, "/bin/sh", &actions, &attributes, args, environ);
	}
	posix_spawn_file_actions_destroy(&actions);
	posix_spawnattr_destroy(&attributes);
	if (error != 0) {
		errno = error;
		return -1;
	}

	int status;
	pid_t waited;
	do {
		waited = waitpid(pid, &status, 0);
	} while (waited == -1 && errno == EINTR);
	return waited == -1 ? -1 : status;
#else
	return std::system(command.c_str());
#endif
}
}

int executeTask(const Task& task) {
	std::string directory = "'";
	for (char character : task.projectPath.string()) {
		if (character == '\'') {
			directory += "'\\''";
		} else {
			directory += character;
		}
	}
	directory += "'";

	const int result = runShell("cd " + directory + " && " + task.cmd);

	if (result == -1) {
		std::cerr << "Could not run task '" << task.name << "': " << std::strerror(errno) << '\n';
		return 1;
	}
	if (WIFSIGNALED(result)) {
		const int signal = WTERMSIG(result);
		std::cout << "Task '" << task.name << "' terminated by signal " << signal << '\n';
		return 128 + signal;
	}
	if (!WIFEXITED(result)) {
		return 1;
	}
	const int exitCode = WEXITSTATUS(result);
	if (exitCode == 0) {
		std::cout << "Task '" << task.name << "' succeeded.\n";
	} else {
		std::cout << "Task '" << task.name << "' failed with exit code " << exitCode << ".\n";
	}
	return exitCode;
}
