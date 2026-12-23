#pragma once

#include "command_registry.h"

namespace TestHelper {

// The one-shot command's arguments: every command flag that was given. The
// flags are defined beside this rather than in main.cpp so tests can set them.
Args ArgsFromFlags();

}  // namespace TestHelper
