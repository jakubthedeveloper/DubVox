#include "test_artifacts.h"

#include <filesystem>

namespace fx::test {
std::string artifactsDirectory() {
    const std::string path = "test/artifacts";
    std::filesystem::create_directories(path);
    return path;
}
}  // namespace fx::test
