#include "ipc.hpp"
#include "task_request.hpp"
#include "support.hpp"

#include <array>
#include <future>

namespace {
template <typename Test>
void withSocketPair(Test test) {
	int sockets[2];
	check(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0, "socketpair failed");
	const Fd first(sockets[0]), second(sockets[1]);
	setDeadline(first.get());
	setDeadline(second.get());
	test(first.get(), second.get());
}
}

int main(int argc, char* argv[]) {
	return runTest([&] {
		check(argc == 2, "expected test name");
		const std::string test = argv[1];
		if (test == "framing") {
			withSocketPair([](int writer, int reader) {
				check(sendMessage(writer, "abc"), "sendMessage failed");
				std::array<unsigned char, 7> wire{};
				check(recv(reader, wire.data(), wire.size(), MSG_WAITALL) ==
					  static_cast<ssize_t>(wire.size()), "could not read wire frame");
				check(wire == std::array<unsigned char, 7>{0, 0, 0, 3, 'a', 'b', 'c'},
					  "frame did not use a network-order length prefix");
				check(sendMessage(writer, "") && sendMessage(writer, std::string("a\0b", 3)),
					  "could not send consecutive frames");
				std::string message;
				check(receiveMessage(reader, message) && message.empty(), "empty frame failed");
				check(receiveMessage(reader, message) && message == std::string("a\0b", 3),
					  "binary frame failed");
			});
			withSocketPair([](int writer, int reader) {
				const int bufferSize = 4096;
				check(setsockopt(writer, SOL_SOCKET, SO_SNDBUF, &bufferSize, sizeof(bufferSize)) == 0,
					  "could not constrain send buffer");
				const std::string payload(1024 * 1024, 'x');
				auto sender = std::async(std::launch::async, [&] { return sendMessage(writer, payload); });
				std::string received;
				check(receiveMessage(reader, received) && received == payload, "maximum frame corrupted");
				check(sender.get(), "maximum frame send failed");
				check(!sendMessage(writer, payload + 'x'), "oversized payload accepted by sender");
			});
		} else if (test == "errors") {
			for (const auto& wire : {std::string("\0\0", 2), std::string("\0\0\0\3a", 5),
									 std::string("\0\20\0\1", 4)}) {
				withSocketPair([&](int writer, int reader) {
					check(write(writer, wire.data(), wire.size()) == static_cast<ssize_t>(wire.size()),
						  "could not send malformed frame");
					check(shutdown(writer, SHUT_WR) == 0, "could not finish malformed frame");
					std::string message;
					check(!receiveMessage(reader, message), "invalid frame accepted");
				});
			}
			int sockets[2];
			check(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0, "socketpair failed");
			const Fd writer(sockets[0]);
			check(close(sockets[1]) == 0, "could not close peer");
			check(!sendMessage(writer.get(), "abc"), "send to closed peer reported success");
		} else if (test == "requests") {
			for (const auto& [type, prefix] : {
				 std::pair{RequestType::Task, "TASK"},
				 std::pair{RequestType::QueueControl, "QUEUE"},
				 std::pair{RequestType::DaemonControl, "DAEMON"}}) {
				const TaskRequest request{type, "with space", "/project with space"};
				const auto data = request.serialize();
				check(data == std::string(prefix) + "\nwith space\n/project with space", "wrong wire request");
				const auto decoded = TaskRequest::deserialize(data);
				check(decoded.type == type && decoded.name == request.name &&
					  decoded.projectPath == request.projectPath, "request round trip failed");
			}
			for (const auto* malformed : {"", "BOGUS\nname\n/path", "TASK\nname", "TASK\n\n/path",
										   "TASK\nname\n/path\nextra"}) {
				bool rejected = false;
				try {
					TaskRequest::deserialize(malformed);
				} catch (const std::invalid_argument&) {
					rejected = true;
				}
				check(rejected, "malformed request accepted");
			}
		} else {
			throw std::runtime_error("unknown protocol test");
		}
	});
}
