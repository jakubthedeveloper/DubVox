#pragma once

namespace fx::device {
// Registers the keep-awake idle callback on both cores; false if either registration fails.
bool keepCoresAwake();
}  // namespace fx::device
