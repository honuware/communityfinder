#pragma once

#include "command_registry.h"

namespace TestHelper {

// GD4 1.9 — check_registry and load_registry: the database helper's flags of the
// same names, for a slot, which runs the database helper only to install its
// schema. Both take --folder; without it they use the copy of
// server/communityfinder_server/data beside this program. `registry_fixture/good`
// and `registry_fixture/bad` are there too.
void RegisterRegistryCommands(CommandRegistry& registry);

}  // namespace TestHelper
