#pragma once

#include <string>

// What the command line asked database_helper to do, and whether the flags go
// together. Apart from main.cpp so a test can check each combination.
struct HelperFlags {
    bool recreateDatabase = false;
    bool installSchema = false;
    bool migrate = false;
    bool populateSampleData = false;
    bool force = false;
    bool checkRegistry = false;
    bool loadRegistry = false;
};

// What's wrong with the flags, ready to print, or "" when they go together: at
// most one of --recreate_database, --install_schema and --migrate, then
// --populate_sample_data alone or after it. --force belongs to --install_schema.
// --load_registry goes where --populate_sample_data does, but never with it: the
// two hold different rows under the same slugs. --check_registry runs alone.
std::string HelperFlagsError(const HelperFlags& flags);
