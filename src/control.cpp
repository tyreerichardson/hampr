#include "control.hpp"
#include "config.hpp"
#include "ipc.hpp"

#include <utility>

namespace {
struct QueueStatus {
	bool busy;
	std::size_t waiting;
};

QueueStatus snapshot(DaemonState& state) {
	std::lock_guard<std::mutex> lock(state.queueMutex);
	return {state.workerBusy, state.taskQueue.size()};
}
}

ControlResult handleDaemonControl(
	const TaskRequest& request, int clientFd, DaemonState& state
) {
	if (request.name == "stop") {
		sendMessage(clientFd, "Daemon shutting down");
		return ControlResult::Shutdown;
	}
	if (request.name != "status") {
		sendMessage(clientFd, "Error: unsupported daemon command");
		return ControlResult::Continue;
	}

	const auto [busy, waiting] = snapshot(state);
	if (busy && waiting == 0) {
		sendMessage(clientFd, "Worker is executing the last task");
	} else if (busy) {
		sendMessage(clientFd, "Worker is executing, with " + std::to_string(waiting) + " tasks waiting");
	} else if (waiting != 0) {
		sendMessage(clientFd, "Worker is between tasks or about to begin execution");
	} else {
		sendMessage(clientFd, "Worker is idle");
	}
	return ControlResult::Continue;
}

ControlResult handleQueueControl(
	const TaskRequest& request, int clientFd, DaemonState& state
) {
	if (request.name != "status") {
		sendMessage(clientFd, "Error: unsupported queue command");
		return ControlResult::Continue;
	}
	const auto [busy, waiting] = snapshot(state);
	const std::string worker = busy ? "Busy\n" : "Idle\n";
	sendMessage(clientFd, "Queue Status\n-----------\n" + worker + std::to_string(waiting));
	return ControlResult::Continue;
}

ControlResult handleControl(const TaskRequest& request, int clientFd, DaemonState& state) {
	if (request.name.empty() || request.projectPath.empty()) {
		sendMessage(clientFd, "Error: task name or path is empty");
		return ControlResult::Continue;
	}
	if (request.type == RequestType::DaemonControl) {
		return handleDaemonControl(request, clientFd, state);
	}
	if (request.type == RequestType::QueueControl) {
		return handleQueueControl(request, clientFd, state);
	}

	auto task = findTask(request.projectPath, request.name);
	if (!task) {
		sendMessage(clientFd, "Error: task '" + request.name + "' is missing or config.hampr is invalid");
		return ControlResult::Continue;
	}
	{
		std::lock_guard<std::mutex> lock(state.queueMutex);
		state.taskQueue.push(std::move(*task));
	}
	state.queueCV.notify_one();
	sendMessage(clientFd, "Task Received");
	return ControlResult::Continue;
}
