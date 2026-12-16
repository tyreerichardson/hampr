#include "config.hpp"
#include "task.hpp"

#include <fstream>
#include <iostream>
#include <unordered_map>

using namespace std;

const string CONFIG_FILE = "config.hampr";

std::optional<Task> findTask(
    const std::filesystem::path& projectPath,
    const std::string& taskName
) {
	std::unordered_map<std::string, Task> tasks;

    std::filesystem::path configPath =
        projectPath / CONFIG_FILE;
    
	std::ifstream config(configPath);

    if (!config.is_open()) {
        std::cerr << "Failed to open: " << configPath << '\n';
        return std::nullopt;
    }

	string line;
	while(getline(config, line)) {
		if(!line.empty() && line.back() == '\r') line.pop_back();
		if(line.find_first_not_of(" \t") == string::npos) continue;

		const auto pos = line.find('=');
		if(pos == string::npos) {
			std::cerr << "Error: Invalid config.hampr entry, missing '='\n";
			return nullopt;
		}

		string action = line.substr(0, pos);
		string cmd = line.substr(pos + 1);
		if(action.find_first_not_of(" \t") == string::npos ||
			cmd.find_first_not_of(" \t") == string::npos) {
			std::cerr << "Error: Empty task name or command in config.hampr\n";
			return nullopt;
		}

		if(!tasks.emplace(action, Task{action, cmd, projectPath}).second) {
			std::cerr << "Error: Duplicate task '" << action << "'\n";
			return nullopt;
		}
	}

	if(config.bad()) return nullopt;
	auto it = tasks.find(taskName);
	if(it == tasks.end()) return nullopt;
	return it->second;
}
