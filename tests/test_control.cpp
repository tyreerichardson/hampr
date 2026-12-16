#include "control.hpp"
#include "ipc.hpp"
#include "support.hpp"

int main(int argc, char* argv[]) {
	return runTest([&] {
		check(argc == 2, "expected test name");
		const std::string test = argv[1];
		DaemonState state;

		auto run = [&](RequestType type, const std::string& command,
					   ControlResult expectedResult, const std::string& expectedReply) {
			int sockets[2];
			check(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0, "socketpair failed");
			const Fd peer(sockets[0]), handler(sockets[1]);
			setDeadline(peer.get());
			check(handleControl({type, command, "/project"}, handler.get(), state) == expectedResult,
				  "unexpected control result");
			check(shutdown(handler.get(), SHUT_WR) == 0, "handler closed its borrowed socket");
			std::string reply;
			check(receiveMessage(peer.get(), reply) && reply == expectedReply,
				  "unexpected control response");
			check(!receiveMessage(peer.get(), reply), "unexpected extra response");
		};

		const auto keepRunning = ControlResult::Continue;
		if (test == "daemon_shutdown") {
			run(RequestType::DaemonControl, "stop", ControlResult::Shutdown, "Daemon shutting down");
		} else if (test == "daemon_status") {
			run(RequestType::DaemonControl, "status", keepRunning, "Worker is idle");
			state.workerBusy = true;
			run(RequestType::DaemonControl, "status", keepRunning, "Worker is executing the last task");
			state.taskQueue.push({"first", "true", "/project"});
			state.taskQueue.push({"second", "true", "/project"});
			run(RequestType::DaemonControl, "status", keepRunning,
				"Worker is executing, with 2 tasks waiting");
			state.workerBusy = false;
			run(RequestType::DaemonControl, "status", keepRunning,
				"Worker is between tasks or about to begin execution");
		} else if (test == "queue_status") {
			run(RequestType::QueueControl, "status", keepRunning, "Queue Status\n-----------\nIdle\n0");
			state.workerBusy = true;
			state.taskQueue.push({"task", "true", "/project"});
			run(RequestType::QueueControl, "status", keepRunning, "Queue Status\n-----------\nBusy\n1");
		} else if (test == "queue_invalid") {
			run(RequestType::QueueControl, "shutdown", keepRunning, "Error: unsupported queue command");
		} else {
			throw std::runtime_error("unknown control test");
		}
	});
}
