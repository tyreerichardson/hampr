#pragma once

#include <string>
#include <sys/un.h>

int connectToDaemon(const sockaddr_un& address);
bool daemonUnavailable(int error);
bool daemonHasOwner(const std::string& socketPath);
int startDaemon(const std::string& socketPath, const sockaddr_un& address);
