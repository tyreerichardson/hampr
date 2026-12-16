#pragma once

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

inline void check(bool condition, const char* message) {
	if (!condition) throw std::runtime_error(message);
}

class TempDirectory {
public:
	TempDirectory() {
		char pattern[] = "/tmp/hampr-test.XXXXXX";
		const char* created = mkdtemp(pattern);
		check(created != nullptr, "mkdtemp failed");
		path = created;
	}

	~TempDirectory() {
		std::error_code error;
		std::filesystem::remove_all(path, error);
	}

	TempDirectory(const TempDirectory&) = delete;
	TempDirectory& operator=(const TempDirectory&) = delete;
	std::filesystem::path path;
};

class Fd {
public:
	explicit Fd(int fd) : fd_(fd) {}
	~Fd() { if (fd_ != -1) close(fd_); }
	Fd(const Fd&) = delete;
	Fd& operator=(const Fd&) = delete;
	int get() const { return fd_; }

private:
	int fd_;
};

inline sockaddr_un socketAddress(const std::filesystem::path& path) {
	sockaddr_un address{};
	address.sun_family = AF_UNIX;
	const auto name = path.string();
	check(name.size() < sizeof(address.sun_path), "test socket path too long");
	std::memcpy(address.sun_path, name.c_str(), name.size() + 1);
	return address;
}

inline void setDeadline(int fd) {
	const timeval timeout{3, 0};
	check(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0,
		  "setting receive timeout failed");
	check(setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout)) == 0,
		  "setting send timeout failed");
}

template <typename Action>
void eventually(Action action, const char* message,
				std::chrono::seconds timeout = std::chrono::seconds(3)) {
	const auto deadline = std::chrono::steady_clock::now() + timeout;
	do {
		if (action()) return;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	} while (std::chrono::steady_clock::now() < deadline);
	throw std::runtime_error(message);
}

template <typename Test>
int runTest(Test test) {
	try {
		test();
		return 0;
	} catch (const std::exception& error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
}
