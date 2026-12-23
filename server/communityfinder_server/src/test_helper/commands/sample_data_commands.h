#pragma once

#include <string_view>

#include "command_registry.h"

namespace TestHelper {

// PL5 1.2 — populate_sample_data: database_helper --populate_sample_data's
// events and guide, for a slot, which runs the database helper only to install
// its schema.
void RegisterSampleDataCommands(CommandRegistry& registry);

// Whether sample data may go into this database: a slot's scratch database
// (its name starts with stream_), or any other with
// HONUWARE_ALLOW_DESTRUCTIVE=1, as the database helper asks.
bool IsSampleDataAllowed(std::string_view databaseName);

}  // namespace TestHelper
