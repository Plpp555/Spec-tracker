// Outbreak Bench - command line options (Windows, Linux; on Android the same string can be passed as an intent extra).
#pragma once

#include <string>
#include <vector>

#include "app/app.h"

namespace ob {

// Returns false (with a message in *message) for unknown options or --help; *message is then the text to show.
bool parseCommandLine(const std::vector<std::string>& args, AppOptions* opt, std::string* message);
// Splits a single string into arguments (spaces, simple double quotes)
std::vector<std::string> splitArguments(const std::string& line);
const char* commandLineHelp();

}  // namespace ob
