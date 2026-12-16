#include "client.hpp"
#include "request_type.hpp"

#include <cstdlib>
#include <iostream>
#include <string>

using namespace std;

bool validateCLI(int argc){
	if(argc < 2) {
		cerr << "Error: no task specified" << endl;
		return false;
	}
	return true;
}

int main(int argc, char* argv[]) {
	if(!validateCLI(argc)) return 1;

	RequestType type = RequestType::Task;

	string command = argv[1];

	if(command == "--version" && argc == 2) {
		cout << "hampr " << HAMPR_VERSION << '\n';
		return EXIT_SUCCESS;
	}

	if(command == "daemon") {
		type = RequestType::DaemonControl;
		if(argc == 3) {
			command = argv[2];
		} else if(argc > 3) {
			cerr << "Error: too many arguments" << endl;
			return 1;
		} else {
			cerr << "Error: missing action" << endl;
			return 1;
		}
	} else if(command == "queue") {
		type = RequestType::QueueControl;
		if(argc == 3) command = argv[2];
		else if(argc > 3) {
			cerr << "Error: too many arguments" << endl;
			return 1;
		} else {
			cerr << "Error: missing action" << endl;
			return 1;
		}
	} else if(argc != 2) {
		cerr << "Error: too many arguments" << endl;
		return EXIT_FAILURE;
	}

#ifdef HAMPR_TEST_SOCKET
	const char* socketPath = std::getenv("HAMPR_TEST_SOCKET");
	if (!socketPath) return EXIT_FAILURE;
	return sendCommand(command, type, socketPath, true) ? EXIT_FAILURE : EXIT_SUCCESS;
#else
	return sendCommand(command, type, daemonSocketPath(), true) ? EXIT_FAILURE : EXIT_SUCCESS;
#endif
}
