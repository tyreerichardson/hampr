#pragma once

#include "request_type.hpp"
#include "daemon_socket.hpp"

#include <string>

bool sendCommand(const std::string& command, RequestType type, const std::string& socketPath = daemonSocketPath(),
				 bool allowStartup = false);
