#pragma once

namespace fx::effects {
// The memory the effects work in, owned by whoever creates the box (pointers and sizes only).
// No effect needs memory yet; the delay buffer arrives with the delay.
struct FxMemory {};
}  // namespace fx::effects
