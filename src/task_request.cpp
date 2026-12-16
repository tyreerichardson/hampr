#include "task_request.hpp"

#include <sstream>
#include <stdexcept>

namespace {
const char* typeToString(RequestType type) {
	switch (type) {
		case RequestType::Task: return "TASK";
		case RequestType::DaemonControl: return "DAEMON";
		case RequestType::QueueControl: return "QUEUE";
	}
	throw std::invalid_argument("Unknown request type");
}

RequestType parseType(const std::string& type) {
	if (type == "TASK") return RequestType::Task;
	if (type == "DAEMON") return RequestType::DaemonControl;
	if (type == "QUEUE") return RequestType::QueueControl;
	throw std::invalid_argument("Unknown request type");
}
}

std::string TaskRequest::serialize() const {
	return std::string(typeToString(type)) + "\n" + name + "\n" + projectPath.string();
}

TaskRequest TaskRequest::deserialize(const std::string& data) {
	std::istringstream stream(data);
	std::string type, name, path;
	if (!std::getline(stream, type) || !std::getline(stream, name) ||
		!std::getline(stream, path) || !stream.eof() || name.empty() || path.empty() ||
		data.find('\0') != std::string::npos) {
		throw std::invalid_argument("Malformed task request");
	}
	return {parseType(type), name, path};
}
