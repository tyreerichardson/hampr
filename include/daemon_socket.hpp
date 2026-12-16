#pragma once

#include <cerrno>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

inline std::string daemonSocketDirectory() {
	return "/tmp/hampr-" + std::to_string(getuid());
}

inline std::string daemonSocketPath() {
	return daemonSocketDirectory() + "/daemon.sock";
}

inline bool isPrivateSocketDirectory(const struct stat& info) {
	return S_ISDIR(info.st_mode) && info.st_uid == getuid() && (info.st_mode & 0777) == 0700;
}

inline bool prepareDaemonSocketDirectory() {
	const auto directory = daemonSocketDirectory();
	if (mkdir(directory.c_str(), 0700) == -1 && errno != EEXIST) return false;

	struct stat info{};
	if (lstat(directory.c_str(), &info) == -1) return false;
	if (isPrivateSocketDirectory(info)) return true;

	errno = EACCES;
	return false;
}

inline int openDaemonFile(const std::string& path, int accessFlags, bool create = true) {
	const int flags = accessFlags | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK;
	const int fd = open(path.c_str(), flags | (create ? O_CREAT : 0), 0600);
	if (fd == -1) return -1;

	struct stat info{};
	int error = 0;
	if (fstat(fd, &info) == -1) error = errno;
	else if (!S_ISREG(info.st_mode) || info.st_uid != getuid()) error = EACCES;
	if (error == 0) return fd;

	close(fd);
	errno = error;
	return -1;
}
