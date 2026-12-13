#pragma once
#include <string>

namespace fx::test {
// The folder where tests write files for a person to look at or listen to.
// Creates it when it is missing and returns its path, "test/artifacts".
std::string artifactsDirectory();
}  // namespace fx::test
