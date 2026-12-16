#include "client.hpp"
#include "ipc.hpp"
#include "task_request.hpp"
#include "support.hpp"

#include <future>
#include <poll.h>
#include <sstream>

int main(int argc, char* argv[]) {
	return runTest([&] {
		check(argc == 2, "expected test name");
		const std::string test = argv[1];
		TempDirectory temp;
		const auto socketPath = temp.path / "client.sock";
		if (test == "invalid") {
			check(sendCommand("build", RequestType::Task, socketPath), "missing daemon reported success");
			check(sendCommand("status", RequestType::DaemonControl, socketPath),
				  "absent daemon status exit code changed");
			return;
		}

		check(test == "valid" || test == "disconnect", "unknown client test");
		const Fd listener(socket(AF_UNIX, SOCK_STREAM, 0));
		check(listener.get() >= 0, "socket failed");
		auto address = socketAddress(socketPath);
		check(bind(listener.get(), reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0,
			  "bind failed");
		check(listen(listener.get(), 1) == 0, "listen failed");

		auto server = std::async(std::launch::async, [&] {
			pollfd ready{listener.get(), POLLIN, 0};
			check(poll(&ready, 1, 3000) == 1 && (ready.revents & POLLIN),
				  "client did not connect");
			const Fd peer(accept(listener.get(), nullptr, nullptr));
			check(peer.get() >= 0, "accept failed");
			setDeadline(peer.get());
			std::string request;
			check(receiveMessage(peer.get(), request), "could not receive client request");
			check(request == "TASK\nTest Message\n" + std::filesystem::current_path().string(),
				  "client sent the wrong request");
			if (test == "valid") {
				check(sendMessage(peer.get(), "Daemon response message"), "could not reply");
			}
		});

		std::ostringstream output;
		auto* previous = std::cout.rdbuf(output.rdbuf());
		const bool failed = sendCommand("Test Message", RequestType::Task, socketPath);
		std::cout.rdbuf(previous);
		server.get();
		check(failed == (test == "disconnect"), "wrong client exit code");
		if (test == "valid") {
			check(output.str().find("Daemon response message\n") != std::string::npos,
				  "client did not print the response");
		}
	});
}
