#include "database_helper/helper_flags.h"

std::string HelperFlagsError(const HelperFlags& flags) {
    if (flags.checkRegistry) {
        const bool alone = !flags.recreateDatabase && !flags.installSchema && !flags.migrate
            && !flags.populateSampleData && !flags.force && !flags.loadRegistry;
        return alone ? "" : "--check_registry runs alone.\n";
    }
    if (flags.loadRegistry && flags.populateSampleData) {
        return "--load_registry can't go with --populate_sample_data: the registry is never "
               "loaded into a database that holds the sample data.\n";
    }
    const int modeCount = (flags.recreateDatabase ? 1 : 0) + (flags.installSchema ? 1 : 0)
        + (flags.migrate ? 1 : 0);
    if (modeCount > 1 || (modeCount == 0 && !flags.populateSampleData && !flags.loadRegistry)) {
        return "Specify one of --recreate_database, --install_schema or --migrate, and/or "
               "--populate_sample_data.\n"
               "  --recreate_database     Drop + recreate the primary database from scratch.\n"
               "                          Requires HONUWARE_ALLOW_DESTRUCTIVE=1.\n"
               "  --install_schema        Install the schema and seed into the existing, empty\n"
               "                          database HONUWARE_DB_NAME names. Never drops or\n"
               "                          creates a database, and refuses one with tables.\n"
               "                          --force installs over them, dropping each table the\n"
               "                          schema defines; requires HONUWARE_ALLOW_DESTRUCTIVE=1.\n"
               "  --migrate               Apply pending schema migrations (non-destructive) to a\n"
               "                          database that already has the schema.\n"
               "  --populate_sample_data  Add made-up sample data: a small guide and four weeks\n"
               "                          of events from today. Safe to re-run. After the other\n"
               "                          when combined. Requires HONUWARE_ALLOW_DESTRUCTIVE=1.\n"
               "  --check_registry=<folder>\n"
               "                          Check the guide's content files (data/README.md) and\n"
               "                          print every problem. Runs alone, without a database.\n"
               "                          --check_registry= checks the copy beside this program.\n"
               "  --load_registry=<folder>\n"
               "                          Check them, then add the listings that aren't there yet,\n"
               "                          and the guide pages as drafts. Never changes a row that is\n"
               "                          there. Alone, or after one of the first three. Refuses a\n"
               "                          database that holds the sample data.\n"
               "  (--create_tenant is wired in Phase 14 — multi-community control plane.)\n";
    }
    if (flags.force && !flags.installSchema) {
        return "--force only goes with --install_schema.\n";
    }
    return "";
}
